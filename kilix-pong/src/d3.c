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
#include <dirent.h>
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
#include <signal.h>
#include <spawn.h>
#include <sys/socket.h>
#include <sys/wait.h>
#include <time.h>
#include <unistd.h>

#define D3_SLICE_MS        100
#define D3_TIMEOUT_MS      30000   /* one request, including a cold model load */
#define D3_RETRY_MS        3000    /* pause between attempts while offline */
#define D3_GARBAGE_LIMIT   2       /* consecutive unusable answers -> offline */
#define D3_RESPONSE_MAX    65536
#define D3_STATE_MAX       D3_STATE_TEXT_MAX
#define HELPER_START_MS    90000   /* helper ready, including a model load */
#define HELPER_RETRY_MS    10000   /* pause between helper starts while offline */
#define HELPER_LINE_MAX    512

extern char **environ;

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
    int             pending_ctrl;    /* CTRL_D3 or a CTRL_IS_HELPER model */
    char            pending_model[64];
    char            pending_text[D3_STATE_MAX];
    /* helper process (worker-owned; pid mirrored for shutdown) */
    pid_t           helper_pid;
    int             helper_fd;
    int             helper_ctrl;
    char            helper_buf[HELPER_LINE_MAX * 2];
    size_t          helper_len;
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
        clients[side].helper_fd = -1;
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

/* ---------- helper-process models ----------
 *
 * Needle 2, Needle 3 and LFM2 run in a long-lived helper process per side
 * (tools/models/kilix_pong_models.py), started lazily by the worker and
 * spoken to over a socketpair, one line each way:
 *
 *   helper -> game   READY <backend>        once loaded
 *                    FAIL <reason>          cannot load; it exits
 *   game -> helper   ASK <seq> <state text>
 *   helper -> game   ANS <seq> <percent 0-100> <up|straight|down>
 *                    BAD <seq> <reason>     the model's answer was unusable
 *
 * The worker owns the process; the game thread never touches it.
 */
static const char *const helper_backends[] = { "needle2", "needle3", "lfm2", "qwen" };
static char helper_path[1024];
static pthread_once_t helper_once = PTHREAD_ONCE_INIT;
static pthread_mutex_t helper_lock = PTHREAD_MUTEX_INITIALIZER;

const char *model_backend_name(int controller)
{
    return CTRL_IS_HELPER(controller) ? helper_backends[controller - CTRL_NEEDLE2] : "d3";
}

static void helper_default(void)
{
    const char *env = getenv("KILIX_PONG_MODEL_HELPER");
    pthread_mutex_lock(&helper_lock);
    if (helper_path[0]) { pthread_mutex_unlock(&helper_lock); return; }
    if (env && *env) {
        snprintf(helper_path, sizeof helper_path, "%s", env);
        pthread_mutex_unlock(&helper_lock);
        return;
    }
    char exe[512];
    ssize_t n = readlink("/proc/self/exe", exe, sizeof exe - 1);
    if (n > 0) {
        exe[n] = '\0';
        char *slash = strrchr(exe, '/');
        if (slash) {
            *slash = '\0';
            char candidate[1024];
            snprintf(candidate, sizeof candidate, "%s/tools/models/kilix_pong_models.py", exe);
            if (access(candidate, R_OK) != 0)
                snprintf(candidate, sizeof candidate,
                         "%s/../share/kilix-pong/models/kilix_pong_models.py", exe);
            snprintf(helper_path, sizeof helper_path, "%s", candidate);
        }
    }
    pthread_mutex_unlock(&helper_lock);
}

void model_set_helper(const char *path)
{
    pthread_mutex_lock(&helper_lock);
    snprintf(helper_path, sizeof helper_path, "%s", path ? path : "");
    pthread_mutex_unlock(&helper_lock);
}

const char *model_helper(void)
{
    pthread_once(&helper_once, helper_default);
    return helper_path;
}

/* Where the installed model files are; the helper uses the same rule. */
static void model_assets_root(char *out, size_t cap)
{
    const char *env = getenv("KILIX_PONG_MODEL_ASSETS");
    const char *home = getenv("HOME");
    if (env && *env) snprintf(out, cap, "%s", env);
    else snprintf(out, cap, "%s/.local/gpu_terminal/kilix/data/desktop-apps/assets",
                  home ? home : "");
}

static bool file_readable(const char *root, const char *relative)
{
    char path[1024];
    snprintf(path, sizeof path, "%s/%s", root, relative);
    return access(path, R_OK) == 0;
}

bool model_available(int controller, char *why, size_t why_len)
{
    if (!CTRL_IS_HELPER(controller)) { snprintf(why, why_len, "%s", ""); return true; }
    if (access(model_helper(), R_OK) != 0) {
        snprintf(why, why_len, "MODEL HELPER MISSING");
        return false;
    }
    char root[768];
    model_assets_root(root, sizeof root);
    bool ok;
    switch (controller) {
    case CTRL_NEEDLE2: {
        /* The cactus_needle wheel carries libneedle.so. */
        char dir[900];
        snprintf(dir, sizeof dir, "%s/needle2-runtime", root);
        ok = false;
        DIR *d = opendir(dir);
        for (struct dirent *e; d && !ok && (e = readdir(d)) != NULL;) {
            size_t n = strlen(e->d_name);
            ok = !strncmp(e->d_name, "cactus_needle-", 14) && n > 4 &&
                 !strcmp(e->d_name + n - 4, ".whl");
        }
        if (d) closedir(d);
        break;
    }
    case CTRL_NEEDLE3:
        ok = file_readable(root, "needle3-kilix-commands/libneedle3-cached.so") &&
             file_readable(root, "needle3-kilix-commands/weights.cact");
        break;
    case CTRL_QWEN: {
        /* The helper finds the GGUF (KILIX_PONG_QWEN_GGUF, else Ollama's
           qwen3.5:0.8b); here only a llama-server to run it is checked. */
        const char *gguf = getenv("KILIX_PONG_QWEN_GGUF");
        ok = (file_readable(root, "lfm2-kilix-commands/runtime/llama-server") ||
              access("/usr/local/lib/ollama/llama-server", X_OK) == 0) &&
             (!gguf || !*gguf || access(gguf, R_OK) == 0);
        break;
    }
    default:
        ok = file_readable(root, "lfm2-kilix-commands/model.gguf") &&
             file_readable(root, "lfm2-kilix-commands/runtime/llama-server");
        break;
    }
    snprintf(why, why_len, "%s", ok ? "" : "MODEL NOT INSTALLED");
    return ok;
}

bool model_parse_line(const char *line, unsigned seq, D3Answer *answer)
{
    unsigned got_seq;
    int percent, used = 0;
    char aim[16];
    if (sscanf(line, "ANS %u %d %15s%n", &got_seq, &percent, aim, &used) != 3) return false;
    if (line[used] != '\0' || got_seq != seq || percent < 0 || percent > 100) return false;
    /* The digits must be plain: no sign, no leading zeros beyond "0". */
    const char *digits = line + 4;
    while (*digits != ' ') digits++;
    digits++;
    if (*digits == '+' || *digits == '-' || (digits[0] == '0' && digits[1] != ' ')) return false;
    int aim_index = -1;
    for (int i = 0; i < D3_AIM_CHOICES; i++)
        if (!strcmp(aim, aim_keys[i])) aim_index = i;
    if (aim_index < 0) return false;
    D3Answer parsed;
    memset(&parsed, 0, sizeof parsed);
    parsed.has_target = true;
    parsed.target = (float)percent / 100.0f;
    int bin = percent * D3_ARRIVE_BINS / 100;
    parsed.arrive[bin < D3_ARRIVE_BINS ? bin : D3_ARRIVE_BINS - 1] = 1.0f;
    parsed.aim[aim_index] = 1.0f;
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

/* ---------- helper process (worker thread only) ---------- */

static void helper_stop(D3Client *c)
{
    pid_t pid = c->helper_pid;
    if (c->helper_fd >= 0) { close(c->helper_fd); c->helper_fd = -1; }
    c->helper_len = 0;
    if (pid <= 0) return;
    /* Closing the socket is the helper's cue to exit; TERM in case it is
       busy inside a model call, KILL if it is still there 150 ms later. */
    kill(pid, SIGTERM);
    double deadline = now_ms() + 150.0;
    while (waitpid(pid, NULL, WNOHANG) == 0) {
        if (now_ms() >= deadline) {
            kill(pid, SIGKILL);
            waitpid(pid, NULL, 0);
            break;
        }
        struct timespec ts = { 0, 5 * 1000000L };
        nanosleep(&ts, NULL);
    }
    pthread_mutex_lock(&c->lock);
    c->helper_pid = 0;
    pthread_mutex_unlock(&c->lock);
}

static bool helper_spawn(D3Client *c, int ctrl, char *error, size_t error_len)
{
    const char *path = model_helper();
    if (access(path, R_OK) != 0) {
        snprintf(error, error_len, "model helper not found");
        return false;
    }
    const char *python = getenv("KILIX_PONG_PYTHON");
    if (!python || !*python) python = "python3";
    int sv[2];
    if (socketpair(AF_UNIX, SOCK_STREAM | SOCK_CLOEXEC, 0, sv) < 0) {
        snprintf(error, error_len, "socketpair failed");
        return false;
    }
    posix_spawn_file_actions_t actions;
    posix_spawnattr_t attr;
    posix_spawn_file_actions_init(&actions);
    posix_spawn_file_actions_adddup2(&actions, sv[1], 0);
    posix_spawn_file_actions_adddup2(&actions, sv[1], 1);
    posix_spawn_file_actions_addopen(&actions, 2, "/dev/null", O_WRONLY, 0);
    posix_spawnattr_init(&attr);
    sigset_t none, defaults;
    sigemptyset(&none);
    sigemptyset(&defaults);
    sigaddset(&defaults, SIGPIPE);
    sigaddset(&defaults, SIGINT);
    sigaddset(&defaults, SIGTERM);
    posix_spawnattr_setsigmask(&attr, &none);
    posix_spawnattr_setsigdefault(&attr, &defaults);
    /* Its own process group: a terminal's Ctrl+C is the game's to handle. */
    posix_spawnattr_setpgroup(&attr, 0);
    posix_spawnattr_setflags(&attr, POSIX_SPAWN_SETSIGMASK | POSIX_SPAWN_SETSIGDEF |
                                    POSIX_SPAWN_SETPGROUP);
    char *argv[] = { (char *)python, (char *)"-I", (char *)"-B", (char *)path,
                     (char *)"--backend", (char *)model_backend_name(ctrl), NULL };
    pid_t pid = 0;
    int r = posix_spawnp(&pid, python, &actions, &attr, argv, environ);
    posix_spawn_file_actions_destroy(&actions);
    posix_spawnattr_destroy(&attr);
    close(sv[1]);
    if (r != 0) {
        close(sv[0]);
        snprintf(error, error_len, "cannot start %s: %s", python, strerror(r));
        return false;
    }
    fcntl(sv[0], F_SETFL, fcntl(sv[0], F_GETFL, 0) | O_NONBLOCK);
    pthread_mutex_lock(&c->lock);
    c->helper_pid = pid;
    pthread_mutex_unlock(&c->lock);
    c->helper_fd = sv[0];
    c->helper_ctrl = ctrl;
    c->helper_len = 0;
    return true;
}

/* Next complete line from the helper into `line`, waiting until `deadline`. */
static NetResult helper_read_line(D3Client *c, char *line, size_t cap, double deadline,
                                  char *error, size_t error_len)
{
    for (;;) {
        char *newline = memchr(c->helper_buf, '\n', c->helper_len);
        if (newline) {
            size_t n = (size_t)(newline - c->helper_buf);
            if (n >= cap) n = cap - 1;
            memcpy(line, c->helper_buf, n);
            line[n] = '\0';
            size_t used = (size_t)(newline - c->helper_buf) + 1;
            memmove(c->helper_buf, c->helper_buf + used, c->helper_len - used);
            c->helper_len -= used;
            return NET_OK;
        }
        if (c->helper_len >= HELPER_LINE_MAX) {
            snprintf(error, error_len, "helper line too long");
            return NET_FAILED;
        }
        NetResult w = wait_fd(c, c->helper_fd, POLLIN, deadline);
        if (w != NET_OK) {
            if (w == NET_FAILED) snprintf(error, error_len, "helper did not answer in time");
            return w;
        }
        ssize_t n = recv(c->helper_fd, c->helper_buf + c->helper_len,
                         sizeof c->helper_buf - c->helper_len, 0);
        if (n == 0) { snprintf(error, error_len, "helper exited"); return NET_FAILED; }
        if (n < 0) {
            if (errno == EAGAIN || errno == EINTR) continue;
            snprintf(error, error_len, "helper read failed");
            return NET_FAILED;
        }
        c->helper_len += (size_t)n;
    }
}

/* Copies a helper-supplied reason into `out` with only safe characters. */
static void helper_reason(const char *text, char *out, size_t cap)
{
    size_t k = 0;
    for (; *text && k + 1 < cap; text++)
        out[k++] = (*text >= ' ' && *text <= '~' && *text != '"' && *text != '\\') ? *text : '?';
    out[k] = '\0';
}

/* One question to a helper model. NET_OK with *good false is an unusable
   answer; NET_FAILED is a helper that could not start, died or hung (it is
   stopped). */
static NetResult helper_exchange(D3Client *c, int ctrl, unsigned seq, const char *text,
                                 D3Answer *answer, bool *good, char *error, size_t error_len)
{
    *good = false;
    char line[HELPER_LINE_MAX];
    if (c->helper_fd >= 0 && c->helper_ctrl != ctrl) helper_stop(c);
    if (c->helper_fd < 0) {
        if (!helper_spawn(c, ctrl, error, error_len)) return NET_FAILED;
        NetResult r = helper_read_line(c, line, sizeof line, now_ms() + HELPER_START_MS,
                                       error, error_len);
        if (r != NET_OK) { helper_stop(c); return r; }
        if (strncmp(line, "READY ", 6) != 0) {
            char reason[64];
            helper_reason(strncmp(line, "FAIL ", 5) ? "helper did not start" : line + 5,
                          reason, sizeof reason);
            snprintf(error, error_len, "%s", reason);
            helper_stop(c);
            return NET_FAILED;
        }
    }
    char request[D3_STATE_MAX + 32];
    int n = snprintf(request, sizeof request, "ASK %u ", seq);
    size_t len = (size_t)n;
    for (const char *t = text; *t && len + 2 < sizeof request; t++)
        request[len++] = (*t >= ' ' && *t <= '~') ? *t : ' ';
    request[len++] = '\n';
    double deadline = now_ms() + D3_TIMEOUT_MS;
    size_t sent = 0;
    while (sent < len) {
        NetResult w = wait_fd(c, c->helper_fd, POLLOUT, deadline);
        if (w != NET_OK) { if (w == NET_FAILED) snprintf(error, error_len, "helper send timed out"); helper_stop(c); return w; }
        ssize_t k = send(c->helper_fd, request + sent, len - sent, MSG_NOSIGNAL);
        if (k < 0 && errno != EAGAIN && errno != EINTR) {
            snprintf(error, error_len, "helper exited");
            helper_stop(c);
            return NET_FAILED;
        }
        if (k > 0) sent += (size_t)k;
    }
    for (;;) {
        NetResult r = helper_read_line(c, line, sizeof line, deadline, error, error_len);
        if (r != NET_OK) { helper_stop(c); return r; }
        unsigned got;
        if (sscanf(line, "ANS %u", &got) == 1 || sscanf(line, "BAD %u", &got) == 1) {
            if (got != seq) continue;          /* not ours: never happens in order */
            *good = model_parse_line(line, seq, answer);
            if (!*good) {
                char reason[64];
                const char *why = "malformed answer line";
                if (!strncmp(line, "BAD ", 4)) {
                    why = strchr(line + 4, ' ');      /* skip the sequence number */
                    why = why ? why + 1 : "no reason";
                }
                helper_reason(why, reason, sizeof reason);
                snprintf(error, error_len, "%s", reason);
            }
            return NET_OK;
        }
        /* Anything else is an unusable answer to this question. */
        snprintf(error, error_len, "malformed answer line");
        return NET_OK;
    }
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
        if (c->stop) {
            pthread_mutex_unlock(&c->lock);
            helper_stop(c);
            pthread_mutex_lock(&c->lock);
            c->exited = true;
            pthread_mutex_unlock(&c->lock);
            return NULL;
        }
        unsigned seq = c->pending_seq;
        int ctrl = c->pending_ctrl;
        char model[64], text[D3_STATE_MAX];
        memcpy(model, c->pending_model, sizeof model);
        memcpy(text, c->pending_text, sizeof text);
        c->pending = false;
        c->requests++;
        pthread_mutex_unlock(&c->lock);

        char error[96] = "";
        D3Answer answer;
        memset(&answer, 0, sizeof answer);
        answer.seq = seq;
        double start = now_ms();
        NetResult net;
        bool good = false;
        if (CTRL_IS_HELPER(ctrl)) {
            net = helper_exchange(c, ctrl, seq, text, &answer, &good, error, sizeof error);
        } else {
            if (c->helper_fd >= 0) helper_stop(c);
            size_t body_len = d3_build_body(model, text, body, sizeof body);
            size_t got = 0;
            net = body_len ? http_post(c, body, body_len, response, sizeof response,
                                       &got, error, sizeof error)
                           : NET_FAILED;
            if (!body_len) snprintf(error, sizeof error, "request too large");
            good = net == NET_OK && d3_parse_response(response, &answer);
        }
        double latency = now_ms() - start;
        answer.latency_ms = latency;
        if (net == NET_OK && !good && !CTRL_IS_HELPER(ctrl)) {
            /* A non-200 status (model missing, server error) is not a bad
               answer: the server said no. Say which. */
            int code = 0;
            if (sscanf(response, "HTTP/%*s %d", &code) == 1 && code != 200) {
                snprintf(error, sizeof error, "HTTP %d", code);
                net = NET_FAILED;
            }
        }

        if (net == NET_STOPPED) helper_stop(c);
        pthread_mutex_lock(&c->lock);
        if (net == NET_STOPPED || c->stop) {
            if (c->helper_fd >= 0) {
                pthread_mutex_unlock(&c->lock);
                helper_stop(c);
                pthread_mutex_lock(&c->lock);
            }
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
                if (CTRL_IS_HELPER(ctrl) && error[0])
                    snprintf(c->last_error, sizeof c->last_error, "unusable answer: %.70s", error);
                else
                    snprintf(c->last_error, sizeof c->last_error, "unusable answer");
                if (++c->garbage >= D3_GARBAGE_LIMIT) c->status = D3_OFFLINE;
            } else {
                snprintf(c->last_error, sizeof c->last_error, "%s", error);
                c->status = D3_OFFLINE;
            }
            if (c->status == D3_OFFLINE)
                next_attempt = now_ms() + (CTRL_IS_HELPER(ctrl) && net != NET_OK
                                           ? HELPER_RETRY_MS : D3_RETRY_MS);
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

static void client_ask(int side, unsigned seq, int controller, const char *model,
                       const char *state_text)
{
    if (side < 0 || side >= SIDE_COUNT) return;
    (void)model_helper();      /* resolve the default path on this thread */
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
    if (c->pending_ctrl != controller) {
        /* A different player on this side: its status starts over. */
        c->status = D3_CONNECTING;
        c->garbage = 0;
    }
    c->pending_ctrl = controller;
    snprintf(c->pending_model, sizeof c->pending_model, "%s", model);
    snprintf(c->pending_text, sizeof c->pending_text, "%s", state_text);
    c->pending_seq = seq;
    c->pending = true;
    pthread_cond_signal(&c->wake);
    pthread_mutex_unlock(&c->lock);
}

void d3_ask(int side, unsigned seq, const char *model, const char *state_text)
{
    client_ask(side, seq, CTRL_D3, model, state_text);
}

void model_ask(int side, unsigned seq, int controller, const char *state_text)
{
    client_ask(side, seq, CTRL_IS_HELPER(controller) ? controller : CTRL_D3, "", state_text);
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

/* Stops every worker and its helper. Waits at most ~5 slices; a worker stuck somewhere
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
        /* A slice to notice, plus up to 150 ms to stop a helper process. */
        double deadline = now_ms() + 5.0 * D3_SLICE_MS;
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
        if (!exited && c->helper_pid > 0) kill(c->helper_pid, SIGKILL);
        c->started = false;
        pthread_mutex_unlock(&c->lock);
    }
}
