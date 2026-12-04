#include "chess_bash.h"
#include "pcmmix_bank.h"

#include <limits.h>
#include <math.h>
#include <stdio.h>
#include <stdlib.h>

#define SR 44100
#define MAX_SFX_VARIANTS 6

typedef struct { int16_t *data; int len; } Sample;
static pcmmix_bank sound_bank;
static Sample music_tracks[MUSIC_COUNT];
static pcmmix mixer;
static bool mixer_started;
static uint32_t srng = 0x51a7c0deu;
/* cues asked for, heard or not: lets headless tests count them */
static unsigned sound_requests;
static unsigned cue_requests[SOUND_COUNT];
/* player volume settings, 0..1 */
static float music_gain = 0.7f, sfx_gain = 0.8f;
static float music_base = 0.4f;
static int music_id = -1;
static bool music_loop;

static float frand_audio(void)
{
    srng ^= srng << 13;
    srng ^= srng >> 17;
    srng ^= srng << 5;
    return (srng >> 8) * (1.0f / 16777216.0f);
}

static float noise_audio(void) { return frand_audio() * 2.0f - 1.0f; }

/* ITU-R BS.1770 K-weighting (pre-filter shelf + RLB high-pass) at 44.1 kHz,
 * used to bring synthesized cues to the same loudness as the WAV banks
 * (tools/audio_loudness.py holds the reference implementation). */
static void k_weight(const float *in, float *out, int n)
{
    static const double b1[3] = { 1.5308412300503478, -2.6509799951547297,
                                  1.1690790799215869 };
    static const double a1[3] = { 1.0, -1.6636551132560204, 0.7125954280732254 };
    static const double b2[3] = { 1.0, -2.0, 1.0 };
    static const double a2[3] = { 1.0, -1.9891696736297957, 0.9891990357870394 };
    double x1 = 0, x2 = 0, y1 = 0, y2 = 0, u1 = 0, u2 = 0, z1 = 0, z2 = 0;
    for (int i = 0; i < n; i++) {
        double x = in[i];
        double y = b1[0] * x + b1[1] * x1 + b1[2] * x2 - a1[1] * y1 - a1[2] * y2;
        x2 = x1; x1 = x; y2 = y1; y1 = y;
        double z = b2[0] * y + b2[1] * u1 + b2[2] * u2 - a2[1] * z1 - a2[2] * z2;
        u2 = u1; u1 = y; z2 = z1; z1 = z;
        out[i] = (float)z;
    }
}

/* Maximum momentary loudness (400 ms window, zero padded), in LUFS. */
float sound_momentary_lufs(const int16_t *pcm, const float *src, int n)
{
    int win = (int)(0.4f * SR), total = n + win;
    float *in = calloc((size_t)total, sizeof *in);
    float *kw = calloc((size_t)total, sizeof *kw);
    double best = 1e-20, sum = 0;
    if (!in || !kw) {
        free(in);
        free(kw);
        return -70.0f;
    }
    for (int i = 0; i < n; i++)
        in[i] = pcm ? pcm[i] / 32768.0f : src[i];
    k_weight(in, kw, total);
    for (int i = 0; i < total; i++) {
        sum += (double)kw[i] * kw[i];
        if (i >= win) sum -= (double)kw[i - win] * kw[i - win];
        if (i >= win - 1 && sum / win > best) best = sum / win;
    }
    free(in);
    free(kw);
    return (float)(-0.691 + 10.0 * log10(best));
}

/* Gated integrated loudness (BS.1770: 400 ms blocks, 75% overlap,
 * -70 LUFS absolute and -10 LU relative gates), for music tracks. */
static float integrated_lufs(const int16_t *pcm, int n)
{
    int win = (int)(0.4f * SR), hop = win / 4;
    if (n < win) return sound_momentary_lufs(pcm, NULL, n);
    float *in = malloc((size_t)n * sizeof *in);
    float *kw = malloc((size_t)n * sizeof *kw);
    int blocks = (n - win) / hop + 1;
    double *ms = malloc((size_t)blocks * sizeof *ms);
    float result = -70.0f;
    if (!in || !kw || !ms) goto out;
    for (int i = 0; i < n; i++) in[i] = pcm[i] / 32768.0f;
    k_weight(in, kw, n);
    for (int b = 0; b < blocks; b++) {
        double sum = 0;
        for (int i = b * hop; i < b * hop + win; i++) sum += (double)kw[i] * kw[i];
        ms[b] = sum / win;
    }
    for (int pass = 0; pass < 2; pass++) {
        double gate = pass == 0 ? pow(10.0, (-70.0 + 0.691) / 10.0)
                                : pow(10.0, (result - 10.0 + 0.691) / 10.0);
        double sum = 0;
        int count = 0;
        for (int b = 0; b < blocks; b++)
            if (ms[b] > gate) { sum += ms[b]; count++; }
        if (!count) break;
        result = (float)(-0.691 + 10.0 * log10(sum / count));
    }
out:
    free(in);
    free(kw);
    free(ms);
    return result;
}

/* Every cue is baked to SFX_LUFS (the level tools/audio_loudness.py gives
 * the WAV banks), never above a -1 dBFS peak; the play() volume then sets
 * its place in the mix. */
#define SFX_LUFS (-20.0f)
#define PEAK_CEILING 0.891f

static void bake(int id, const float *src, int n)
{
    float maxv = 1e-6f;
    for (int i = 0; i < n; i++)
        if (fabsf(src[i]) > maxv) maxv = fabsf(src[i]);
    int16_t *out = malloc((size_t)n * sizeof *out);
    if (!out) return;
    float lufs = sound_momentary_lufs(NULL, src, n);
    float gain = powf(10.0f, (SFX_LUFS - lufs) / 20.0f);
    if (gain * maxv > PEAK_CEILING) gain = PEAK_CEILING / maxv;
    for (int i = 0; i < n; i++) {
        float v = clampf(src[i] * gain, -1.0f, 1.0f);
        int fi = 64, fo = 360;
        if (i < fi) v *= (float)i / fi;
        if (n - i < fo) v *= (float)(n - i) / fo;
        out[i] = (int16_t)(v * 32767.0f);
    }
    pcmmix_bank_clear_cue(&sound_bank, (uint32_t)id);
    if (!pcmmix_bank_take(&sound_bank, (uint32_t)id, 0u, out,
                          (size_t)n, 1.0f, 1.0f))
        free(out);
}

static void gen_beep(int id, float f0, float f1, float dur)
{
    int n = (int)(dur * SR);
    float *s = calloc((size_t)n, sizeof *s);
    if (!s) return;
    float ph = 0;
    for (int i = 0; i < n; i++) {
        float t = (float)i / SR;
        float f = f0 + (f1 - f0) * (t / dur);
        ph += 6.2831853f * f / SR;
        float env = expf(-t / (dur * 0.42f));
        s[i] = sinf(ph) * env;
    }
    bake(id, s, n);
    free(s);
}

static void gen_move(void)
{
    int n = (int)(0.115f * SR);
    float *s = calloc((size_t)n, sizeof *s);
    if (!s) return;
    for (int i = 0; i < n; i++) {
        float t = (float)i / SR;
        float thump = expf(-t / 0.026f);
        float scrape = expf(-t / 0.052f);
        float ph = 6.2831853f * 92.0f * t;
        s[i] = sinf(ph) * 0.72f * thump + noise_audio() * 0.30f * scrape;
    }
    bake(SND_MOVE, s, n);
    free(s);
}

static void gen_capture(void)
{
    /* sword clash, not a bell: noise snap + fast inharmonic steel partials */
    static const float pf[6] = { 2210, 2967, 3743, 4638, 5512, 1493 };
    static const float ptau[6] = { 0.085f, 0.070f, 0.060f, 0.048f, 0.038f, 0.055f };
    static const float pa[6] = { 0.30f, 0.34f, 0.26f, 0.20f, 0.15f, 0.14f };
    static const float pph[6] = { 0.3f, 1.1f, 2.2f, 3.9f, 5.1f, 0.7f };
    int n = (int)(0.34f * SR);
    float *s = calloc((size_t)n, sizeof *s);
    if (!s) return;
    for (int i = 0; i < n; i++) {
        float t = (float)i / SR;
        float v = noise_audio() * (0.9f * expf(-t / 0.030f) +
                                   0.5f * expf(-t / 0.0045f));
        for (int k = 0; k < 6; k++)
            v += sinf(6.2831853f * pf[k] * t + pph[k]) * pa[k] * expf(-t / ptau[k]);
        v += sinf(6.2831853f * 168.0f * t) * 0.32f * expf(-t / 0.045f);
        s[i] = v;
    }
    bake(SND_CAPTURE, s, n);
    free(s);
}

static void gen_fall(void)
{
    int n = (int)(0.36f * SR);
    float *s = calloc((size_t)n, sizeof *s);
    if (!s) return;
    for (int i = 0; i < n; i++) {
        float t = (float)i / SR;
        float low = expf(-t / 0.105f);
        float dirt = expf(-t / 0.130f);
        s[i] = sinf(6.2831853f * 72.0f * t) * 0.82f * low +
               noise_audio() * 0.46f * dirt;
    }
    bake(SND_FALL, s, n);
    free(s);
}

static void add_trumpet_note(float *s, int n, float start, float dur, float freq, float amp)
{
    int a = (int)(start * SR);
    int b = (int)((start + dur) * SR);
    if (a < 0) a = 0;
    if (b > n) b = n;
    float ph = 0;
    for (int i = a; i < b; i++) {
        float t = (float)(i - a) / SR;
        float env = fminf(t / 0.035f, 1.0f) * expf(-t / (dur * 0.95f));
        ph += 6.2831853f * freq / SR;
        float brass = sinf(ph) + 0.48f * sinf(ph * 2.0f) + 0.22f * sinf(ph * 3.0f);
        float bite = brass > 0 ? 1.0f : -0.65f;
        s[i] += tanhf((brass + bite * 0.18f) * 1.7f) * env * amp;
    }
}

static void gen_trumpet(int id, bool victory)
{
    float dur = victory ? 1.40f : 0.82f;
    int n = (int)(dur * SR);
    float *s = calloc((size_t)n, sizeof *s);
    if (!s) return;
    if (victory) {
        add_trumpet_note(s, n, 0.00f, 0.28f, 392.00f, 0.75f);
        add_trumpet_note(s, n, 0.24f, 0.28f, 493.88f, 0.75f);
        add_trumpet_note(s, n, 0.48f, 0.36f, 587.33f, 0.82f);
        add_trumpet_note(s, n, 0.78f, 0.55f, 783.99f, 0.92f);
    } else {
        add_trumpet_note(s, n, 0.00f, 0.24f, 392.00f, 0.72f);
        add_trumpet_note(s, n, 0.21f, 0.24f, 523.25f, 0.78f);
        add_trumpet_note(s, n, 0.42f, 0.34f, 659.25f, 0.86f);
    }
    bake(id, s, n);
    free(s);
}

static void gen_check(void)
{
    /* short two-note danger sting: brass hit dropping a tritone */
    float dur = 0.34f;
    int n = (int)(dur * SR);
    float *s = calloc((size_t)n, sizeof *s);
    if (!s) return;
    add_trumpet_note(s, n, 0.00f, 0.14f, 830.61f, 0.85f);
    add_trumpet_note(s, n, 0.12f, 0.20f, 587.33f, 0.90f);
    bake(SND_CHECK, s, n);
    free(s);
}

/* bell partials (slightly stretched, like a small struck bell) */
static void add_bell(float *s, int n, float start, float freq, float amp, float tau)
{
    static const float ratio[4] = { 1.0f, 2.01f, 3.03f, 4.17f };
    static const float level[4] = { 1.0f, 0.42f, 0.20f, 0.09f };
    int a = (int)(start * SR);
    if (a < 0) a = 0;
    for (int i = a; i < n; i++) {
        float t = (float)(i - a) / SR;
        float attack = fminf(t / 0.004f, 1.0f);
        float v = 0;
        for (int k = 0; k < 4; k++)
            v += sinf(6.2831853f * freq * ratio[k] * t) * level[k] *
                 expf(-t * (1.0f + k * 0.8f) / tau);
        s[i] += v * attack * amp;
    }
}

static void gen_puzzle_solved(void)
{
    /* a rising run of bells: G5, B5, D6, then G6 held over a soft fifth */
    float dur = 1.15f;
    int n = (int)(dur * SR);
    float *s = calloc((size_t)n, sizeof *s);
    if (!s) return;
    add_bell(s, n, 0.00f, 783.99f, 0.55f, 0.30f);
    add_bell(s, n, 0.09f, 987.77f, 0.55f, 0.30f);
    add_bell(s, n, 0.18f, 1174.66f, 0.60f, 0.32f);
    add_bell(s, n, 0.30f, 1567.98f, 0.70f, 0.55f);
    add_bell(s, n, 0.30f, 1174.66f, 0.30f, 0.50f);
    bake(SND_PUZZLE_SOLVED, s, n);
    free(s);
}

static void gen_unlock(void)
{
    /* a latch clicks, then a low brass call opens on a rising fourth and
     * fifth: the next general's gate swings open */
    float dur = 1.35f;
    int n = (int)(dur * SR);
    float *s = calloc((size_t)n, sizeof *s);
    if (!s) return;
    for (int i = 0; i < (int)(0.05f * SR) && i < n; i++) {
        float t = (float)i / SR;
        s[i] += noise_audio() * 0.55f * expf(-t / 0.006f) +
                sinf(6.2831853f * 1320.0f * t) * 0.35f * expf(-t / 0.012f);
    }
    add_trumpet_note(s, n, 0.08f, 0.30f, 293.66f, 0.60f);
    add_trumpet_note(s, n, 0.34f, 0.30f, 392.00f, 0.66f);
    add_trumpet_note(s, n, 0.60f, 0.70f, 440.00f, 0.72f);
    add_trumpet_note(s, n, 0.60f, 0.70f, 587.33f, 0.40f);
    bake(SND_UNLOCK, s, n);
    free(s);
}

static void gen_clock_tick(void)
{
    /* a dry wood-block tick: one short resonant knock plus a noise click */
    int n = (int)(0.07f * SR);
    float *s = calloc((size_t)n, sizeof *s);
    if (!s) return;
    for (int i = 0; i < n; i++) {
        float t = (float)i / SR;
        s[i] = sinf(6.2831853f * 1240.0f * t) * expf(-t / 0.012f) +
               0.45f * sinf(6.2831853f * 2610.0f * t) * expf(-t / 0.006f) +
               noise_audio() * 0.30f * expf(-t / 0.002f);
    }
    bake(SND_CLOCK_TICK, s, n);
    free(s);
}

static void gen_clock_warn(void)
{
    /* two quick high bell strikes: "time is getting short" */
    float dur = 0.62f;
    int n = (int)(dur * SR);
    float *s = calloc((size_t)n, sizeof *s);
    if (!s) return;
    add_bell(s, n, 0.00f, 1760.0f, 0.60f, 0.16f);
    add_bell(s, n, 0.16f, 1760.0f, 0.60f, 0.22f);
    bake(SND_CLOCK_WARN, s, n);
    free(s);
}

static void synth_all(void)
{
    gen_beep(SND_SELECT, 760.0f, 1180.0f, 0.075f);
    gen_move();
    gen_capture();
    gen_fall();
    gen_trumpet(SND_START_TRUMPET, false);
    gen_trumpet(SND_WIN_TRUMPET, true);
    gen_check();
    gen_puzzle_solved();
    gen_unlock();
    gen_clock_tick();
    gen_clock_warn();
}

static bool load_wav_into(Sample *dst, const char *path)
{
    char error[256];
    size_t frames = 0;
    int16_t *pcm = pcmmix_wav_load(path, &frames, error, sizeof error);
    if (!pcm || frames > INT_MAX) {
        pcmmix_wav_free(pcm);
        return false;
    }
    free(dst->data);
    dst->data = pcm;
    dst->len = (int)frames;
    return true;
}

static void load_sfx_bank(int id, const char *const *paths, int count)
{
    char error[256];

    if (id < 0 || id >= SOUND_COUNT || !paths || count < 1) return;
    if (count > MAX_SFX_VARIANTS) count = MAX_SFX_VARIANTS;
    for (int variant = 0; variant < count; variant++)
        if (!pcmmix_bank_load_wav(&sound_bank, (uint32_t)id,
                                  (uint32_t)variant,
                                  asset_path(paths[variant]), 1.0f, 1.0f,
                                  error, sizeof error))
            break;
}

static void load_sfx_assets(void)
{
    static const char *const select[] = {
        "sfx/select.wav", "sfx/select_v02.wav", "sfx/select_v03.wav"
    };
    static const char *const move[] = {
        "sfx/move_step.wav", "sfx/move_step_v02.wav", "sfx/move_step_v03.wav",
        "sfx/move_step_v04.wav", "sfx/move_step_v05.wav", "sfx/move_step_v06.wav"
    };
    static const char *const capture[] = {
        "sfx/capture_clank.wav", "sfx/capture_clank_v02.wav",
        "sfx/capture_clank_v03.wav", "sfx/capture_clank_v04.wav",
        "sfx/capture_clank_v05.wav"
    };
    static const char *const fall[] = {
        "sfx/fall_thud.wav", "sfx/fall_thud_v02.wav",
        "sfx/fall_thud_v03.wav", "sfx/fall_thud_v04.wav"
    };
    static const char *const start[] = {
        "sfx/start_trumpet.wav", "sfx/start_trumpet_v02.wav"
    };
    static const char *const win[] = {
        "sfx/win_trumpet.wav", "sfx/win_trumpet_v02.wav"
    };
    static const char *const check[] = {
        "sfx/check.wav", "sfx/check_v02.wav", "sfx/check_v03.wav"
    };

    load_sfx_bank(SND_SELECT, select, (int)(sizeof select / sizeof select[0]));
    load_sfx_bank(SND_MOVE, move, (int)(sizeof move / sizeof move[0]));
    load_sfx_bank(SND_CAPTURE, capture, (int)(sizeof capture / sizeof capture[0]));
    load_sfx_bank(SND_FALL, fall, (int)(sizeof fall / sizeof fall[0]));
    load_sfx_bank(SND_START_TRUMPET, start, (int)(sizeof start / sizeof start[0]));
    load_sfx_bank(SND_WIN_TRUMPET, win, (int)(sizeof win / sizeof win[0]));
    load_sfx_bank(SND_CHECK, check, (int)(sizeof check / sizeof check[0]));
}

static void load_music_assets(void)
{
    load_wav_into(&music_tracks[MUS_THINKING], asset_path("music/thinking_loop.wav"));
    load_wav_into(&music_tracks[MUS_BATTLE], asset_path("music/battle_loop.wav"));
    load_wav_into(&music_tracks[MUS_VICTORY], asset_path("music/victory_fanfare.wav"));
}

/* ---------- public API ---------- */
bool sound_init(void)
{
    pcmmix_options options;

    (void)pcmmix_bank_init(&sound_bank, SOUND_COUNT, 0x51a7c0deu);
    synth_all();
    load_sfx_assets();
    load_music_assets();
    pcmmix_options_init(&options);
    options.max_voices = 16;
    if (!pcmmix_start(&mixer, &options)) return false;
    mixer_started = true;
    return true;
}

void sound_shutdown(void)
{
    if (mixer_started) pcmmix_stop(&mixer);
    mixer_started = false;
    pcmmix_bank_clear(&sound_bank);
    for (int i = 0; i < MUSIC_COUNT; i++) {
        pcmmix_wav_free(music_tracks[i].data);
        music_tracks[i] = (Sample){0};
    }
}

void sound_music_play(int id, float vol, bool loop)
{
    if (!mixer_started || id < 0 || id >= MUSIC_COUNT ||
        !music_tracks[id].data)
        return;
    pcmmix_sample track = {
        music_tracks[id].data, (size_t)music_tracks[id].len
    };
    music_base = vol;
    music_id = id;
    music_loop = loop;
    pcmmix_music_play(&mixer, &track, clampf(vol * music_gain, 0, 1.2f), loop);
}

void sound_set_volumes(int music_vol, int sfx_vol)
{
    float m = clampf((float)music_vol / 10.0f, 0, 1);
    float s = clampf((float)sfx_vol / 10.0f, 0, 1);
    bool changed = m != music_gain;
    music_gain = m;
    sfx_gain = s;
    if (!changed || !mixer_started || music_id < 0) return;
    if (pcmmix_music_current(&mixer) != music_tracks[music_id].data) return;
    pcmmix_sample track = {
        music_tracks[music_id].data, (size_t)music_tracks[music_id].len
    };
    pcmmix_music_play(&mixer, &track, clampf(music_base * music_gain, 0, 1.2f),
                      music_loop);
}

void sound_music_stop(float fade_seconds)
{
    if (mixer_started) pcmmix_music_stop(&mixer, fade_seconds);
}

int sound_music_current(void)
{
    if (!mixer_started) return -1;
    const int16_t *current = pcmmix_music_current(&mixer);
    for (int id = 0; id < MUSIC_COUNT; id++)
        if (music_tracks[id].data == current) return id;
    return -1;
}

unsigned sound_request_count(void)
{
    return sound_requests;
}

unsigned sound_cue_count(int id)
{
    return id >= 0 && id < SOUND_COUNT ? cue_requests[id] : 0;
}

static const char *const cue_names[SOUND_COUNT] = {
    "select", "move_step", "capture_clank", "fall_thud", "start_trumpet",
    "win_trumpet", "check", "puzzle_solved", "unlock", "clock_tick",
    "clock_warn"
};
static const char *const music_names[MUSIC_COUNT] = {
    "thinking_loop", "battle_loop", "victory_fanfare"
};

static bool write_wav(const char *path, const int16_t *pcm, size_t frames)
{
    FILE *f = fopen(path, "wb");
    if (!f) return false;
    uint32_t data = (uint32_t)(frames * 2), riff = 36 + data, rate = SR,
             byte_rate = SR * 2, fmt_len = 16;
    uint16_t pcm_fmt = 1, channels = 1, align = 2, bits = 16;
    bool ok = fwrite("RIFF", 1, 4, f) == 4 && fwrite(&riff, 4, 1, f) == 1 &&
              fwrite("WAVEfmt ", 1, 8, f) == 8 && fwrite(&fmt_len, 4, 1, f) == 1 &&
              fwrite(&pcm_fmt, 2, 1, f) == 1 && fwrite(&channels, 2, 1, f) == 1 &&
              fwrite(&rate, 4, 1, f) == 1 && fwrite(&byte_rate, 4, 1, f) == 1 &&
              fwrite(&align, 2, 1, f) == 1 && fwrite(&bits, 2, 1, f) == 1 &&
              fwrite("data", 1, 4, f) == 4 && fwrite(&data, 4, 1, f) == 1 &&
              fwrite(pcm, 2, frames, f) == frames;
    return fclose(f) == 0 && ok;
}

/* Measures every cue bank (energy mean of its variants' momentary maxima)
 * and music track the game would play against the loudness targets, the
 * same rule tools/audio_loudness.py applies. A bank held below its target by
 * the peak ceiling (a very short click) passes. Returns the failures. */
#define MUSIC_LUFS (-18.0f)
#define LOUDNESS_TOLERANCE 1.0f

int sound_check(void)
{
    int failures = 0;

    (void)pcmmix_bank_init(&sound_bank, SOUND_COUNT, 0x51a7c0deu);
    synth_all();
    load_sfx_assets();
    load_music_assets();
    for (int id = 0; id < SOUND_COUNT; id++) {
        size_t count = pcmmix_bank_variant_count(&sound_bank, (uint32_t)id);
        double energy = 0;
        int peak = 0;
        for (size_t v = 0; v < count; v++) {
            const pcmmix_sample *smp =
                pcmmix_bank_sample_at(&sound_bank, (uint32_t)id, (uint32_t)v);
            if (!smp || smp->frame_count > INT_MAX) continue;
            for (size_t i = 0; i < smp->frame_count; i++)
                if (abs(smp->frames[i]) > peak) peak = abs(smp->frames[i]);
            energy += pow(10.0, sound_momentary_lufs(smp->frames, NULL,
                                                     (int)smp->frame_count) / 10.0);
        }
        float lufs = count ? (float)(10.0 * log10(energy / (double)count)) : -70.0f;
        float peak_db = 20.0f * log10f((peak + 1) / 32768.0f);
        bool ok = count > 0 && (fabsf(lufs - SFX_LUFS) <= LOUDNESS_TOLERANCE ||
                                (lufs < SFX_LUFS && peak_db >= -1.5f));
        failures += !ok;
        printf("%s %-16s %zu variant(s) %6.1f LUFS (target %.0f) peak %5.1f dBFS\n",
               ok ? "ok " : "BAD", cue_names[id], count, lufs, SFX_LUFS, peak_db);
    }
    for (int id = 0; id < MUSIC_COUNT; id++) {
        float lufs = music_tracks[id].data
                         ? integrated_lufs(music_tracks[id].data, music_tracks[id].len)
                         : -70.0f;
        bool ok = fabsf(lufs - MUSIC_LUFS) <= LOUDNESS_TOLERANCE;
        failures += !ok;
        printf("%s %-16s music     %6.1f LUFS (target %.0f)\n", ok ? "ok " : "BAD",
               music_names[id], lufs, MUSIC_LUFS);
    }
    sound_shutdown();
    return failures;
}

/* Writes every cue variant and music track the game would play (WAV banks
 * where present, synthesized cues otherwise) as sfx/<cue>_<n>.wav and
 * music/<track>.wav under dir, without opening an audio sink. Used by
 * `make check-audio` to measure the mix. Returns the files written, or -1. */
int sound_export(const char *dir)
{
    char path[1024];
    int written = 0;

    (void)pcmmix_bank_init(&sound_bank, SOUND_COUNT, 0x51a7c0deu);
    synth_all();
    load_sfx_assets();
    load_music_assets();
    for (int id = 0; id < SOUND_COUNT; id++) {
        size_t count = pcmmix_bank_variant_count(&sound_bank, (uint32_t)id);
        for (size_t v = 0; v < count; v++) {
            const pcmmix_sample *smp =
                pcmmix_bank_sample_at(&sound_bank, (uint32_t)id, (uint32_t)v);
            if (!smp) continue;
            snprintf(path, sizeof path, "%s/sfx/%s_%zu.wav", dir, cue_names[id], v);
            if (!write_wav(path, smp->frames, smp->frame_count)) goto fail;
            written++;
        }
    }
    for (int id = 0; id < MUSIC_COUNT; id++) {
        if (!music_tracks[id].data) continue;
        snprintf(path, sizeof path, "%s/music/%s.wav", dir, music_names[id]);
        if (!write_wav(path, music_tracks[id].data, (size_t)music_tracks[id].len))
            goto fail;
        written++;
    }
    sound_shutdown();
    return written;
fail:
    fprintf(stderr, "chess-bash: cannot write %s\n", path);
    sound_shutdown();
    return -1;
}

void sound_play(int id, float vol, float pitch)
{
    if (id < 0 || id >= SOUND_COUNT) return;
    sound_requests++;
    cue_requests[id]++;
    if (!mixer_started) return;
    if (sfx_gain <= 0.001f) return;
    (void)pcmmix_bank_play(&mixer, &sound_bank, (uint32_t)id,
                           clampf(vol * sfx_gain, 0, 1.5f),
                           pitch <= 0 ? 1.0f : pitch);
}
