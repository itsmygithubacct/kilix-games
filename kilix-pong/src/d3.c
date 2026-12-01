/* D3 client: asks a d3 decision model (Ollama's POST /v1/systemone) how to
 * play the next shot, off the game thread.
 *
 * One worker thread per D3 side. The game thread posts a request into a
 * one-slot mailbox (latest wins) and collects the newest answer; it never
 * waits on the network. The worker does all blocking work -- resolve,
 * connect, send, receive -- in poll() slices of at most D3_SLICE_MS, so a
 * stop request is seen within that slice and shutdown cannot hang. See
 * docs/d3-player.md.
 */
#include "kilix_pong.h"

#include <arpa/inet.h>
#include <errno.h>
#include <fcntl.h>
#include <math.h>
#include <netdb.h>
#include <netinet/in.h>
#include <poll.h>
#include <pthread.h>
#include <stdio.h>
#include <stdlib.h>
#include <string.h>
#include <sys/socket.h>
#include <time.h>
#include <unistd.h>

#define D3_SLICE_MS        100
#define D3_TIMEOUT_MS      30000   /* one request, including a cold model load */
#define D3_RETRY_MS        3000    /* pause between attempts while offline */
#define D3_GARBAGE_LIMIT   2       /* consecutive unusable answers -> offline */
#define D3_RESPONSE_MAX    65536
#define D3_STATE_MAX       D3_STATE_TEXT_MAX

static const char *const d3_models[D3_MODEL_COUNT] = {
    "d3:2b", "d3:4b", "d3:9b", "d3:27b"
};

/* Question keys, in the order D3Answer stores them. */
static const char *const arrive_keys[D3_ARRIVE_BINS] = {
    "top", "upper", "middle", "lower", "bottom"
};
static const char *const aim_keys[D3_AIM_CHOICES] = { "up", "straight", "down" };

static char d3_model_custom[64];
static char d3_host[256] = "127.0.0.1";
static char d3_port[8] = "11434";
static char d3_url_text[300] = D3_DEFAULT_URL;

typedef struct {
    pthread_t       thread;
    pthread_mutex_t lock;
    pthread_cond_t  wake;
    bool            started, stop, exited;
    /* mailbox: game -> worker */
    bool            pending;
    unsigned        pending_seq;
    char            pending_model[64];
    char            pending_text[D3_STATE_MAX];
    /* results: worker -> game */
    bool            fresh;
    D3Answer        answer;
    int             status;          /* D3_* */
    unsigned        requests, answers, failures, garbage;
    double          latency_sum_ms, latency_max_ms;
    char            last_error[96];
} D3Client;

static D3Client clients[SIDE_COUNT];
static pthread_once_t clients_once = PTHREAD_ONCE_INIT;

static void clients_init(void)
{
    for (int side = 0; side < SIDE_COUNT; side++) {
        pthread_mutex_init(&clients[side].lock, NULL);
        pthread_cond_init(&clients[side].wake, NULL);
        clients[side].status = D3_CONNECTING;
    }
}

static double now_ms(void)
{
    struct timespec ts;
    clock_gettime(CLOCK_MONOTONIC, &ts);
    return (double)ts.tv_sec * 1000.0 + (double)ts.tv_nsec / 1.0e6;
}

/* ---------- models and URL ---------- */

int d3_model_count(void) { return D3_MODEL_COUNT; }

const char *d3_model_name(int index)
{
    if (index == D3_MODEL_CUSTOM && d3_model_custom[0]) return d3_model_custom;
    return (index >= 0 && index < D3_MODEL_COUNT) ? d3_models[index] : d3_models[0];
}

int d3_model_parse(const char *name)
{
    if (!name || !*name) return -1;
    for (int index = 0; index < D3_MODEL_COUNT; index++)
        if (!strcmp(name, d3_models[index])) return index;
    /* Any other Ollama tag is allowed from the command line; it is sent as a
       JSON string, so only printable ASCII without quotes is accepted. */
    size_t length = strlen(name);
    if (length >= sizeof d3_model_custom) return -1;
    for (size_t i = 0; i < length; i++)
        if (name[i] <= ' ' || name[i] > '~' || name[i] == '"' || name[i] == '\\')
            return -1;
    memcpy(d3_model_custom, name, length + 1);
    return D3_MODEL_CUSTOM;
}

static bool host_is_loopback(const char *host)
{
    if (!strcmp(host, "localhost")) return true;
    struct in_addr v4;
    if (inet_pton(AF_INET, host, &v4) == 1)
        return (ntohl(v4.s_addr) >> 24) == 127u;
    struct in6_addr v6;
    if (inet_pton(AF_INET6, host, &v6) == 1)
        return IN6_IS_ADDR_LOOPBACK(&v6);
    return false;
}

bool d3_set_url(const char *url, bool allow_remote, char *error, size_t error_len)
{
    const char *rest = url;
    if (!url || strncmp(url, "http://", 7) != 0) {
        snprintf(error, error_len, "D3 URL must start with http://");
        return false;
    }
    rest += 7;
    char host[256], port[8] = "80";
    size_t length;
    const char *end;
    if (*rest == '[') {                               /* [v6]:port */
        end = strchr(rest, ']');
        if (!end) { snprintf(error, error_len, "bad IPv6 literal in D3 URL"); return false; }
        length = (size_t)(end - rest - 1);
        if (length == 0 || length >= sizeof host) { snprintf(error, error_len, "bad D3 host"); return false; }
        memcpy(host, rest + 1, length);
        end++;
    } else {
        end = rest + strcspn(rest, ":/");
        length = (size_t)(end - rest);
        if (length == 0 || length >= sizeof host) { snprintf(error, error_len, "bad D3 host"); return false; }
        memcpy(host, rest, length);
    }
    host[length] = '\0';
    if (*end == ':') {
        end++;
        size_t digits = strspn(end, "0123456789");
        long value = digits ? strtol(end, NULL, 10) : 0;
        if (digits == 0 || digits > 5 || value <= 0 || value > 65535) {
            snprintf(error, error_len, "bad port in D3 URL");
            return false;
        }
        snprintf(port, sizeof port, "%ld", value);
        end += digits;
    }
    if (*end == '/') end++;
    if (*end != '\0') {
        snprintf(error, error_len, "D3 URL must be http://HOST[:PORT] with no path");
        return false;
    }
    for (const char *c = host; *c; c++)
        if (*c <= ' ' || *c > '~') { snprintf(error, error_len, "bad D3 host"); return false; }
    if (!allow_remote && !host_is_loopback(host)) {
        snprintf(error, error_len, "D3 URL is not a loopback address");
        return false;
    }
    snprintf(d3_host, sizeof d3_host, "%s", host);
    snprintf(d3_port, sizeof d3_port, "%s", port);
    snprintf(d3_url_text, sizeof d3_url_text, "%s", url);
    return true;
}

const char *d3_url(void) { return d3_url_text; }

/* ---------- request text ---------- */

/* Appends `text` JSON-escaped; false if it does not fit. */
static bool json_append(char *out, size_t cap, size_t *len, const char *text)
{
    for (const unsigned char *c = (const unsigned char *)text; *c; c++) {
        char buf[8];
        const char *piece = buf;
        if (*c == '"') piece = "\\\"";
        else if (*c == '\\') piece = "\\\\";
        else if (*c == '\n') piece = "\\n";
        else if (*c < 0x20) snprintf(buf, sizeof buf, "\\u%04x", *c);
        else { buf[0] = (char)*c; buf[1] = '\0'; }
        size_t n = strlen(piece);
        if (*len + n + 1 > cap) return false;
        memcpy(out + *len, piece, n);
        *len += n;
    }
    out[*len] = '\0';
    return true;
}

size_t d3_build_body(const char *model, const char *state, char *out, size_t cap)
{
    size_t len = 0;
    out[0] = '\0';
    static const char q[] =
        "\",\"questions\":{"
        "\"arrive\":{\"type\":\"choice\",\"instructions\":\"Where along your edge "
        "will the ball arrive? Take the wall bounces into account.\",\"criteria\":{"
        "\"top\":\"0-20% down\",\"upper\":\"20-40% down\",\"middle\":\"40-60% down\","
        "\"lower\":\"60-80% down\",\"bottom\":\"80-100% down\"}},"
        "\"aim\":{\"type\":\"choice\",\"instructions\":\"Which way should you send "
        "the return so the opponent paddle has furthest to travel?\",\"criteria\":{"
        "\"up\":\"send it toward the top wall\",\"straight\":\"send it straight back\","
        "\"down\":\"send it toward the bottom wall\"}}}}";
#define PUT(s) do { size_t n_ = strlen(s); if (len + n_ + 1 > cap) return 0; \
                    memcpy(out + len, s, n_ + 1); len += n_; } while (0)
    PUT("{\"model\":\"");
    if (!json_append(out, cap, &len, model)) return 0;
    PUT("\",\"state\":\"");
    if (!json_append(out, cap, &len, state)) return 0;
    PUT(q);
#undef PUT
    return len;
}

/* ---------- answer parsing ---------- */

/* Parses one question's "probabilities" object into out[], in keys[] order.
   Every key must be present once, finite and in [0, 1]; the sum must be
   plausible (0.5..1.5). The result is renormalized. */
static bool parse_probabilities(const char *answers, const char *question,
                                const char *const *keys, int count, float *out)
{
    char needle[48];
    snprintf(needle, sizeof needle, "\"%s\"", question);
    const char *at = strstr(answers, needle);
    if (!at) return false;
    at = strstr(at + strlen(needle), "\"probabilities\"");
    if (!at) return false;
    at = strchr(at + 15, '{');
    if (!at) return false;
    at++;
    bool seen[8] = { false };
    double sum = 0.0;
    for (;;) {
        while (*at == ' ' || *at == '\n' || *at == '\r' || *at == '\t' || *at == ',') at++;
        if (*at == '}') break;
        if (*at != '"') return false;
        const char *key = ++at;
        const char *close = strchr(key, '"');
        if (!close || close - key > 32) return false;
        at = close + 1;
        while (*at == ' ') at++;
        if (*at != ':') return false;
        at++;
        char *end;
        double value = strtod(at, &end);
        if (end == at || !isfinite(value) || value < 0.0 || value > 1.0) return false;
        at = end;
        for (int i = 0; i < count; i++) {
            if (strlen(keys[i]) == (size_t)(close - key) &&
                !strncmp(keys[i], key, (size_t)(close - key))) {
                if (seen[i]) return false;
                seen[i] = true;
                out[i] = (float)value;
                sum += value;
            }
        }
    }
    for (int i = 0; i < count; i++)
        if (!seen[i]) return false;
    if (sum < 0.5 || sum > 1.5) return false;
    for (int i = 0; i < count; i++) out[i] = (float)((double)out[i] / sum);
    return true;
}

bool d3_parse_response(const char *raw, D3Answer *answer)
{
    /* Raw HTTP: status line first, body after the blank line. A bare JSON
       body (no status line) is accepted too, for --d3-parse-test. */
    const char *body = raw;
    if (!strncmp(raw, "HTTP/", 5)) {
        const char *space = strchr(raw, ' ');
        if (!space || strncmp(space + 1, "200", 3) != 0) return false;
        body = strstr(raw, "\r\n\r\n");
        if (!body) return false;
        body += 4;
    }
    const char *answers = strstr(body, "\"answers\"");
    if (!answers) return false;
    D3Answer parsed;
    memset(&parsed, 0, sizeof parsed);
    if (!parse_probabilities(answers, "arrive", arrive_keys, D3_ARRIVE_BINS, parsed.arrive) ||
        !parse_probabilities(answers, "aim", aim_keys, D3_AIM_CHOICES, parsed.aim))
        return false;
    parsed.seq = answer->seq;
    parsed.latency_ms = answer->latency_ms;
    *answer = parsed;
    return true;
}

/* ---------- network ---------- */

typedef enum { NET_OK, NET_STOPPED, NET_FAILED } NetResult;

static bool should_stop(D3Client *c)
{
    pthread_mutex_lock(&c->lock);
    bool stop = c->stop;
    pthread_mutex_unlock(&c->lock);
    return stop;
}

/* Waits for `events` on fd in slices, honouring stop and the deadline. */
static NetResult wait_fd(D3Client *c, int fd, short events, double deadline)
{
    for (;;) {
        if (should_stop(c)) return NET_STOPPED;
        double left = deadline - now_ms();
        if (left <= 0.0) return NET_FAILED;
        struct pollfd p = { .fd = fd, .events = events, .revents = 0 };
        int slice = left < D3_SLICE_MS ? (int)left + 1 : D3_SLICE_MS;
        int r = poll(&p, 1, slice);
        if (r < 0 && errno != EINTR) return NET_FAILED;
        if (r > 0) return NET_OK;
    }
}

static NetResult http_post(D3Client *c, const char *body, size_t body_len,
                           char *response, size_t cap, size_t *got, char *error,
                           size_t error_len)
{
    double deadline = now_ms() + D3_TIMEOUT_MS;
    struct addrinfo hints, *list = NULL;
    memset(&hints, 0, sizeof hints);
    hints.ai_family = AF_UNSPEC;
    hints.ai_socktype = SOCK_STREAM;
    /* Literals never touch the resolver; "localhost" is pinned so the
       default path is resolver-free. */
    const char *host = !strcmp(d3_host, "localhost") ? "127.0.0.1" : d3_host;
    struct in6_addr probe;
    if (inet_pton(AF_INET, host, &probe) == 1 || inet_pton(AF_INET6, host, &probe) == 1)
        hints.ai_flags = AI_NUMERICHOST;
    if (getaddrinfo(host, d3_port, &hints, &list) != 0 || !list) {
        snprintf(error, error_len, "cannot resolve %.60s", host);
        return NET_FAILED;
    }
    int fd = socket(list->ai_family, SOCK_STREAM, 0);
    if (fd < 0) { freeaddrinfo(list); snprintf(error, error_len, "socket failed"); return NET_FAILED; }
    fcntl(fd, F_SETFL, fcntl(fd, F_GETFL, 0) | O_NONBLOCK);
    fcntl(fd, F_SETFD, FD_CLOEXEC);
    int r = connect(fd, list->ai_addr, list->ai_addrlen);
    freeaddrinfo(list);
    NetResult result = NET_FAILED;
    if (r < 0 && errno != EINPROGRESS) {
        snprintf(error, error_len, "connect: %s", strerror(errno));
        goto done;
    }
    if (r < 0) {
        if ((result = wait_fd(c, fd, POLLOUT, deadline)) != NET_OK) {
            if (result == NET_FAILED) snprintf(error, error_len, "connect timed out");
            goto done;
        }
        int soerr = 0;
        socklen_t sl = sizeof soerr;
        getsockopt(fd, SOL_SOCKET, SO_ERROR, &soerr, &sl);
        if (soerr) {
            snprintf(error, error_len, "connect: %s", strerror(soerr));
            result = NET_FAILED;
            goto done;
        }
    }
    char head[512];
    int head_len = snprintf(head, sizeof head,
                            "POST /v1/systemone HTTP/1.0\r\nHost: %s:%s\r\n"
                            "Content-Type: application/json\r\nContent-Length: %zu\r\n"
                            "Connection: close\r\n\r\n", d3_host, d3_port, body_len);
    const char *parts[2] = { head, body };
    size_t sizes[2] = { (size_t)head_len, body_len };
    for (int part = 0; part < 2; part++) {
        size_t sent = 0;
        while (sent < sizes[part]) {
            if ((result = wait_fd(c, fd, POLLOUT, deadline)) != NET_OK) {
                if (result == NET_FAILED) snprintf(error, error_len, "send timed out");
                goto done;
            }
            ssize_t n = send(fd, parts[part] + sent, sizes[part] - sent, MSG_NOSIGNAL);
            if (n < 0 && errno != EAGAIN && errno != EINTR) {
                snprintf(error, error_len, "send: %s", strerror(errno));
                result = NET_FAILED;
                goto done;
            }
            if (n > 0) sent += (size_t)n;
        }
    }
    *got = 0;
    for (;;) {
        if ((result = wait_fd(c, fd, POLLIN, deadline)) != NET_OK) {
            if (result == NET_FAILED) snprintf(error, error_len, "no answer in %d s", D3_TIMEOUT_MS / 1000);
            goto done;
        }
        if (*got + 1 >= cap) { snprintf(error, error_len, "answer too large"); result = NET_FAILED; goto done; }
        ssize_t n = recv(fd, response + *got, cap - 1 - *got, 0);
        if (n == 0) break;
        if (n < 0) {
            if (errno == EAGAIN || errno == EINTR) continue;
            snprintf(error, error_len, "recv: %s", strerror(errno));
            result = NET_FAILED;
            goto done;
        }
        *got += (size_t)n;
    }
    response[*got] = '\0';
    result = NET_OK;
done:
    close(fd);
    return result;
}

static void *worker_main(void *arg)
{
    D3Client *c = arg;
    static __thread char body[4096];
    static __thread char response[D3_RESPONSE_MAX];
    double next_attempt = 0.0;
    for (;;) {
        pthread_mutex_lock(&c->lock);
        while (!c->stop && (!c->pending || now_ms() < next_attempt)) {
            struct timespec ts;
            clock_gettime(CLOCK_REALTIME, &ts);
            ts.tv_nsec += D3_SLICE_MS * 1000000L;
            if (ts.tv_nsec >= 1000000000L) { ts.tv_sec++; ts.tv_nsec -= 1000000000L; }
            pthread_cond_timedwait(&c->wake, &c->lock, &ts);
        }
        if (c->stop) { c->exited = true; pthread_mutex_unlock(&c->lock); return NULL; }
        unsigned seq = c->pending_seq;
        char model[64], text[D3_STATE_MAX];
        memcpy(model, c->pending_model, sizeof model);
        memcpy(text, c->pending_text, sizeof text);
        c->pending = false;
        c->requests++;
        pthread_mutex_unlock(&c->lock);

        size_t body_len = d3_build_body(model, text, body, sizeof body);
        char error[96] = "";
        size_t got = 0;
        double start = now_ms();
        NetResult net = body_len ? http_post(c, body, body_len, response, sizeof response,
                                             &got, error, sizeof error)
                                 : NET_FAILED;
        double latency = now_ms() - start;
        if (!body_len) snprintf(error, sizeof error, "request too large");
        D3Answer answer;
        memset(&answer, 0, sizeof answer);
        answer.seq = seq;
        answer.latency_ms = latency;
        bool good = net == NET_OK && d3_parse_response(response, &answer);
        if (net == NET_OK && !good) {
            /* A non-200 status (model missing, server error) is not a bad
               answer: the server said no. Say which. */
            int code = 0;
            if (sscanf(response, "HTTP/%*s %d", &code) == 1 && code != 200) {
                snprintf(error, sizeof error, "HTTP %d", code);
                net = NET_FAILED;
            }
        }

        pthread_mutex_lock(&c->lock);
        if (net == NET_STOPPED || c->stop) {
            c->exited = true;
            pthread_mutex_unlock(&c->lock);
            return NULL;
        }
        if (good) {
            c->answer = answer;
            c->fresh = true;
            c->answers++;
            c->garbage = 0;
            c->status = D3_ONLINE;
            c->latency_sum_ms += latency;
            if (latency > c->latency_max_ms) c->latency_max_ms = latency;
            next_attempt = 0.0;
        } else {
            c->failures++;
            if (net == NET_OK) {
                snprintf(c->last_error, sizeof c->last_error, "unusable answer");
                if (++c->garbage >= D3_GARBAGE_LIMIT) c->status = D3_OFFLINE;
            } else {
                snprintf(c->last_error, sizeof c->last_error, "%s", error);
                c->status = D3_OFFLINE;
            }
            if (c->status == D3_OFFLINE) next_attempt = now_ms() + D3_RETRY_MS;
        }
        pthread_mutex_unlock(&c->lock);
    }
}

/* ---------- game-thread API (never blocks on I/O) ---------- */

void d3_reset(int side)
{
    pthread_once(&clients_once, clients_init);
    D3Client *c = &clients[side];
    pthread_mutex_lock(&c->lock);
    c->pending = false;
    c->fresh = false;
    pthread_mutex_unlock(&c->lock);
}

void d3_ask(int side, unsigned seq, const char *model, const char *state_text)
{
    if (side < 0 || side >= SIDE_COUNT) return;
    pthread_once(&clients_once, clients_init);
    D3Client *c = &clients[side];
    pthread_mutex_lock(&c->lock);
    if (!c->started && !c->stop) {
        c->started = pthread_create(&c->thread, NULL, worker_main, c) == 0;
        if (!c->started) {
            c->status = D3_OFFLINE;
            snprintf(c->last_error, sizeof c->last_error, "no worker thread");
        }
    }
    snprintf(c->pending_model, sizeof c->pending_model, "%s", model);
    snprintf(c->pending_text, sizeof c->pending_text, "%s", state_text);
    c->pending_seq = seq;
    c->pending = true;
    pthread_cond_signal(&c->wake);
    pthread_mutex_unlock(&c->lock);
}

bool d3_take(int side, D3Answer *out)
{
    if (side < 0 || side >= SIDE_COUNT) return false;
    pthread_once(&clients_once, clients_init);
    D3Client *c = &clients[side];
    pthread_mutex_lock(&c->lock);
    bool fresh = c->fresh;
    if (fresh) { *out = c->answer; c->fresh = false; }
    pthread_mutex_unlock(&c->lock);
    return fresh;
}

int d3_status(int side)
{
    if (side < 0 || side >= SIDE_COUNT) return D3_OFFLINE;
    pthread_once(&clients_once, clients_init);
    pthread_mutex_lock(&clients[side].lock);
    int status = clients[side].status;
    pthread_mutex_unlock(&clients[side].lock);
    return status;
}

void d3_stats(int side, D3Stats *out)
{
    memset(out, 0, sizeof *out);
    if (side < 0 || side >= SIDE_COUNT) return;
    pthread_once(&clients_once, clients_init);
    D3Client *c = &clients[side];
    pthread_mutex_lock(&c->lock);
    out->status = c->status;
    out->requests = c->requests;
    out->answers = c->answers;
    out->failures = c->failures;
    out->mean_latency_ms = c->answers ? c->latency_sum_ms / c->answers : 0.0;
    out->max_latency_ms = c->latency_max_ms;
    snprintf(out->last_error, sizeof out->last_error, "%s", c->last_error);
    pthread_mutex_unlock(&c->lock);
}

/* Stops every worker. Waits at most ~2 slices; a worker stuck somewhere
   unexpected (a resolver call) is detached rather than waited for. */
void d3_shutdown(void)
{
    pthread_once(&clients_once, clients_init);
    for (int side = 0; side < SIDE_COUNT; side++) {
        D3Client *c = &clients[side];
        pthread_mutex_lock(&c->lock);
        bool started = c->started;
        c->stop = true;
        pthread_cond_broadcast(&c->wake);
        pthread_mutex_unlock(&c->lock);
        if (!started) continue;
        double deadline = now_ms() + 3.0 * D3_SLICE_MS;
        bool exited = false;
        while (!exited && now_ms() < deadline) {
            pthread_mutex_lock(&c->lock);
            exited = c->exited;
            pthread_mutex_unlock(&c->lock);
            if (!exited) {
                struct timespec ts = { 0, 5 * 1000000L };
                nanosleep(&ts, NULL);
            }
        }
        if (exited) pthread_join(c->thread, NULL);
        else pthread_detach(c->thread);
        pthread_mutex_lock(&c->lock);
        c->started = false;
        pthread_mutex_unlock(&c->lock);
    }
}
