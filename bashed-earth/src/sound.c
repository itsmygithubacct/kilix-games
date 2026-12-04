/* Banked PCM audio with a procedural fallback. Every effect is synthesized at
 * startup, then replaced by its reviewed WAV when that file is present. No
 * sink, missing/invalid assets, or a sink dying mid-game remain safe: the game
 * either uses the fallback or plays silently. */
#include "bashed_earth.h"
#include "pcmmix_bank.h"

#include <math.h>
#include <stdio.h>
#include <stdlib.h>
#include <string.h>
#include <unistd.h>

#define SR 44100

static pcmmix_bank sound_bank;
static pcmmix mixer;
static bool mixer_started;
static bool enabled = true;

/* private rng so sound never perturbs the game's frandf()/rand() streams */
static uint32_t srng = 0x51ed2701u;
static float srandf(void)
{
    srng ^= srng << 13; srng ^= srng >> 17; srng ^= srng << 5;
    return (srng >> 8) * (1.0f / 16777216.0f);
}
static float snoise(void) { return srandf() * 2 - 1; }

/* ---------- synthesis ---------- */
/* one-pole lowpass coefficient for cutoff c (Hz) */
static float lpk(float c) { return 1 - expf(-6.2832f * c / SR); }

/* normalize to `peak`, apply de-click fades, convert to s16 */
static void bake(int id, const float *s, int n, float peak)
{
    float m = 1e-6f;
    for (int i = 0; i < n; i++) if (fabsf(s[i]) > m) m = fabsf(s[i]);
    float g = peak / m;
    int16_t *out = malloc((size_t)n * sizeof *out);
    if (!out) return;
    int fadeIn = 32 < n ? 32 : n, fadeOut = 512 < n ? 512 : n;
    for (int i = 0; i < n; i++) {
        float v = s[i] * g;
        if (i < fadeIn) v *= (float)i / fadeIn;
        if (n - i < fadeOut) v *= (float)(n - i) / fadeOut;
        v = clampf(v, -1, 1);
        out[i] = (int16_t)(v * 32767);
    }
    pcmmix_bank_clear_cue(&sound_bank, (uint32_t)id);
    if (!pcmmix_bank_take(&sound_bank, (uint32_t)id, 0u, out,
                          (size_t)n, 1.0f, 1.0f))
        free(out);
}

/* shot / explosion family: filtered noise burst + pitch-swept sine body */
static void gen_boom(int id, float dur, float cut0, float cutRate,
                     float envTau, float f0, float f1, float subTau,
                     float noiseAmt, float subAmt, bool clip, float peak)
{
    int n = (int)(dur * SR);
    float *s = calloc((size_t)n, sizeof *s);
    if (!s) return;
    float lp = 0, ph = 0;
    for (int i = 0; i < n; i++) {
        float t = (float)i / SR;
        float c = (cut0 - 80) * expf(-t * cutRate) + 80;
        lp += lpk(c) * (snoise() - lp);
        float f = f1 + (f0 - f1) * expf(-t * 8);
        ph += 6.2832f * f / SR;
        float v = lp * expf(-t / envTau) * noiseAmt
                + sinf(ph) * expf(-t / subTau) * subAmt;
        s[i] = clip ? tanhf(v * 1.8f) : v;
    }
    bake(id, s, n, peak);
    free(s);
}

static void gen_fire(void)      /* launch: sharp crack + descending body */
{
    gen_boom(SFX_FIRE, 0.30f, 4200, 16, 0.055f, 340, 70, 0.09f,
             0.9f, 0.8f, false, 0.42f);
}

static void gen_splash(void)
{
    int n = (int)(0.5f * SR);
    float *s = calloc((size_t)n, sizeof *s);
    if (!s) return;
    float lp = 0, lp2 = 0;
    for (int i = 0; i < n; i++) {
        float t = (float)i / SR;
        float c = (2600 - 350) * expf(-t * 9) + 350;
        float x = snoise();
        lp += lpk(c) * (x - lp);
        lp2 += lpk(180) * (lp - lp2);
        float env = fminf(t / 0.004f, 1) * expf(-t / 0.13f);
        s[i] = (lp - lp2) * env;    /* band-passed: watery, not rumbling */
    }
    bake(SFX_SPLASH, s, n, 0.4f);
    free(s);
}

static void gen_mirv(void)      /* three quick rising chirps */
{
    int n = (int)(0.34f * SR);
    float *s = calloc((size_t)n, sizeof *s);
    if (!s) return;
    for (int k = 0; k < 3; k++) {
        int start = (int)(k * 0.09f * SR);
        float ph = 0;
        for (int i = 0; i < (int)(0.08f * SR) && start + i < n; i++) {
            float t = (float)i / SR;
            ph += 6.2832f * (500 + 5000 * t) / SR;
            s[start + i] += sinf(ph) * expf(-t / 0.03f);
        }
    }
    bake(SFX_MIRV, s, n, 0.35f);
    free(s);
}

static void gen_drill(void)     /* rattly saw buzz with tremolo */
{
    int n = (int)(0.45f * SR);
    float *s = calloc((size_t)n, sizeof *s);
    if (!s) return;
    float ph = 0, lp = 0;
    for (int i = 0; i < n; i++) {
        float t = (float)i / SR;
        ph += 85.0f / SR;
        ph -= (int)ph;
        float saw = 2 * ph - 1;
        lp += lpk(900) * (snoise() - lp);
        float am = 0.55f + 0.45f * sinf(6.2832f * 29 * t);
        float env = t > 0.33f ? (0.45f - t) / 0.12f : 1;
        s[i] = (saw * 0.7f + lp * 0.6f) * am * env;
    }
    bake(SFX_DRILL, s, n, 0.32f);
    free(s);
}

static void gen_shield(void)    /* metallic inharmonic ping */
{
    int n = (int)(0.3f * SR);
    float *s = calloc((size_t)n, sizeof *s);
    if (!s) return;
    static const float F[3] = { 523, 784, 1178 };
    static const float A[3] = { 0.6f, 0.4f, 0.28f };
    for (int i = 0; i < n; i++) {
        float t = (float)i / SR, v = 0;
        for (int k = 0; k < 3; k++)
            v += A[k] * sinf(6.2832f * F[k] * t) * expf(-t * (10 + k * 5));
        s[i] = v;
    }
    bake(SFX_SHIELD, s, n, 0.35f);
    free(s);
}

static void gen_death(void)     /* long falling groan + noise */
{
    int n = (int)(0.8f * SR);
    float *s = calloc((size_t)n, sizeof *s);
    if (!s) return;
    float ph = 0, lp = 0;
    for (int i = 0; i < n; i++) {
        float t = (float)i / SR;
        float f = 45 + (280 - 45) * expf(-t / 0.35f);
        ph += f / SR;
        ph -= (int)ph;
        lp += lpk(700) * (snoise() - lp);
        float v = (2 * ph - 1) * expf(-t * 3.2f) + lp * expf(-t * 6) * 0.5f;
        s[i] = tanhf(v * 1.5f);
    }
    bake(SFX_DEATH, s, n, 0.42f);
    free(s);
}

/* short tonal blip: freq sweep f0->f1 over dur with decay tau */
static void gen_blip(int id, float dur, float f0, float f1, float tau,
                     float harm, float peak)
{
    int n = (int)(dur * SR);
    float *s = calloc((size_t)n, sizeof *s);
    if (!s) return;
    float ph = 0;
    for (int i = 0; i < n; i++) {
        float t = (float)i / SR;
        float f = f0 + (f1 - f0) * (t / dur);
        ph += 6.2832f * f / SR;
        s[i] = (sinf(ph) + harm * sinf(ph * 2)) * expf(-t / tau);
    }
    bake(id, s, n, peak);
    free(s);
}

static void gen_win(void)       /* little victory arpeggio */
{
    static const float NOTES[4] = { 523.25f, 659.25f, 783.99f, 1046.5f };
    int n = (int)(0.9f * SR);
    float *s = calloc((size_t)n, sizeof *s);
    if (!s) return;
    for (int k = 0; k < 4; k++) {
        int start = (int)(k * 0.15f * SR);
        for (int i = 0; i < (int)(0.35f * SR) && start + i < n; i++) {
            float t = (float)i / SR;
            s[start + i] += (sinf(6.2832f * NOTES[k] * t)
                           + 0.3f * sinf(6.2832f * NOTES[k] * 2 * t))
                          * fminf(t / 0.008f, 1) * expf(-t / 0.12f);
        }
    }
    bake(SFX_WIN, s, n, 0.35f);
    free(s);
}

static void gen_deny(void)      /* flat low buzz */
{
    int n = (int)(0.16f * SR);
    float *s = calloc((size_t)n, sizeof *s);
    if (!s) return;
    for (int i = 0; i < n; i++) {
        float t = (float)i / SR;
        float sq = sinf(6.2832f * 120 * t) > 0 ? 1.0f : -1.0f;
        s[i] = sq * (t > 0.12f ? (0.16f - t) / 0.04f : 1);
    }
    bake(SFX_DENY, s, n, 0.2f);
    free(s);
}

/* ---------- 2.0 cues ---------- */
static float *cue_buf(float dur, int *n)
{
    *n = (int)(dur * SR);
    return calloc((size_t)*n, sizeof(float));
}

static void gen_thunder(void)   /* crack, then a long rolling rumble */
{
    int n;
    float *s = cue_buf(2.4f, &n);
    if (!s) return;
    float lp = 0, lp2 = 0;
    for (int i = 0; i < n; i++) {
        float t = (float)i / SR;
        float x = snoise();
        lp += lpk(t < 0.05f ? 5000 : 260) * (x - lp);
        lp2 += lpk(90) * (lp - lp2);
        float roll = 0.6f + 0.4f * sinf(6.2832f * 3.1f * t) * sinf(6.2832f * 0.7f * t);
        float env = (t < 0.05f ? 1.4f : 1) * expf(-t / 0.9f) * roll;
        s[i] = tanhf((lp * 0.6f + lp2 * 2.2f) * env * 2);
    }
    bake(SFX_THUNDER, s, n, 0.7f);
    free(s);
}

static void gen_beam(void)      /* zapping lance: falling FM whine */
{
    int n;
    float *s = cue_buf(0.55f, &n);
    if (!s) return;
    float ph = 0, mph = 0;
    for (int i = 0; i < n; i++) {
        float t = (float)i / SR;
        float f = 300 + 1700 * expf(-t * 7);
        mph += 6.2832f * 63 / SR;
        ph += 6.2832f * f * (1 + 0.3f * sinf(mph)) / SR;
        s[i] = (sinf(ph) + 0.4f * sinf(ph * 3.01f)) * fminf(t / 0.005f, 1) * expf(-t / 0.2f);
    }
    bake(SFX_BEAM, s, n, 0.4f);
    free(s);
}

static void gen_warp(void)      /* rising whoosh with flutter */
{
    int n;
    float *s = cue_buf(0.6f, &n);
    if (!s) return;
    float ph = 0, lp = 0;
    for (int i = 0; i < n; i++) {
        float t = (float)i / SR;
        float f = 200 * powf(10, t / 0.6f);
        ph += 6.2832f * f / SR;
        lp += lpk(f * 2) * (snoise() - lp);
        float flutter = 0.6f + 0.4f * sinf(6.2832f * 24 * t);
        s[i] = (sinf(ph) * 0.6f + lp * 0.8f) * flutter * sinf(3.1416f * t / 0.6f);
    }
    bake(SFX_WARP, s, n, 0.35f);
    free(s);
}

static void gen_engine(void)    /* a short tread rumble, repeated while driving */
{
    int n;
    float *s = cue_buf(0.2f, &n);
    if (!s) return;
    float ph = 0, lp = 0;
    for (int i = 0; i < n; i++) {
        float t = (float)i / SR;
        ph += 58.0f / SR;
        ph -= (int)ph;
        lp += lpk(500) * (snoise() - lp);
        float clank = 0.5f + 0.5f * (sinf(6.2832f * 18 * t) > 0.6f);
        s[i] = ((2 * ph - 1) * 0.6f + lp) * clank * sinf(3.1416f * t / 0.2f);
    }
    bake(SFX_ENGINE, s, n, 0.25f);
    free(s);
}

static void gen_quake(void)     /* deep shuddering rumble */
{
    int n;
    float *s = cue_buf(1.8f, &n);
    if (!s) return;
    float lp = 0, ph = 0;
    for (int i = 0; i < n; i++) {
        float t = (float)i / SR;
        lp += lpk(120) * (snoise() - lp);
        ph += 6.2832f * (38 + 6 * sinf(6.2832f * 2 * t)) / SR;
        float shudder = 0.55f + 0.45f * sinf(6.2832f * 9 * t);
        s[i] = tanhf((lp * 3 + sinf(ph) * 0.8f) * shudder * fminf(t / 0.05f, 1) * expf(-t / 0.8f) * 1.5f);
    }
    bake(SFX_QUAKE, s, n, 0.65f);
    free(s);
}

static void gen_hiss(void)      /* steam / lava sizzle */
{
    int n;
    float *s = cue_buf(0.6f, &n);
    if (!s) return;
    float lp = 0;
    for (int i = 0; i < n; i++) {
        float t = (float)i / SR, x = snoise();
        lp += lpk(2500) * (x - lp);
        float crackle = srandf() < 0.004f ? 3.0f : 1.0f;
        s[i] = (x - lp) * crackle * fminf(t / 0.02f, 1) * expf(-t / 0.25f);
    }
    bake(SFX_HISS, s, n, 0.25f);
    free(s);
}

static void gen_freeze(void)    /* crystalline chimes over crackle */
{
    int n;
    float *s = cue_buf(0.9f, &n);
    if (!s) return;
    static const float F[6] = { 1318.5f, 1760, 2093, 2637, 3136, 1975.5f };
    for (int k = 0; k < 6; k++) {
        int start = (int)(k * 0.045f * SR);
        for (int i = start; i < n; i++) {
            float t = (float)(i - start) / SR;
            s[i] += sinf(6.2832f * F[k] * t) * expf(-t / 0.25f) * 0.5f;
        }
    }
    for (int i = 0; i < n; i++)
        if (srandf() < 0.01f) s[i] += snoise() * expf(-(float)i / SR / 0.3f);
    bake(SFX_FREEZE, s, n, 0.3f);
    free(s);
}

static void gen_notes(int id, const float *hz, int count, float step, float tau, float peak, bool square)
{
    int n;
    float *s = cue_buf(step * (float)count + tau * 4, &n);
    if (!s) return;
    for (int k = 0; k < count; k++) {
        int start = (int)(k * step * SR);
        for (int i = start; i < n; i++) {
            float t = (float)(i - start) / SR;
            float v = sinf(6.2832f * hz[k] * t);
            if (square) v = tanhf(v * 3);
            s[i] += (v + 0.25f * sinf(6.2832f * hz[k] * 2 * t)) * fminf(t / 0.006f, 1) * expf(-t / tau);
        }
    }
    bake(id, s, n, peak);
    free(s);
}

static void gen_nuke(void)      /* the Sunburst: huge clipped boom, long tail */
{
    gen_boom(SFX_NUKE, 2.8f, 700, 3, 0.9f, 60, 22, 0.8f, 1.0f, 1.0f, true, 0.75f);
}

static void gen_whistle(void)   /* falling bombs */
{
    int n;
    float *s = cue_buf(1.1f, &n);
    if (!s) return;
    float ph = 0;
    for (int i = 0; i < n; i++) {
        float t = (float)i / SR;
        ph += 6.2832f * (1900 - 1300 * t / 1.1f) / SR;
        s[i] = sinf(ph) * fminf(t / 0.1f, 1) * (t > 0.95f ? (1.1f - t) / 0.15f : 1);
    }
    bake(SFX_WHISTLE, s, n, 0.18f);
    free(s);
}

static void synth_all(void)
{
    gen_fire();
    gen_boom(SFX_EXPL_SMALL, 0.60f, 1600, 11, 0.16f, 110, 42, 0.14f,
             1.0f, 0.7f, false, 0.5f);
    gen_boom(SFX_EXPL_BIG, 1.40f, 950, 6, 0.38f, 75, 28, 0.30f,
             1.0f, 0.9f, true, 0.6f);
    gen_boom(SFX_DIRT, 0.35f, 320, 10, 0.09f, 60, 38, 0.09f,
             1.0f, 0.8f, false, 0.42f);
    gen_blip(SFX_BOUNCE, 0.13f, 740, 370, 0.045f, 0.2f, 0.3f);
    gen_splash();
    gen_mirv();
    gen_drill();
    gen_shield();
    gen_death();
    gen_win();
    gen_blip(SFX_MENU_MOVE, 0.06f, 660, 660, 0.018f, 0, 0.22f);
    gen_blip(SFX_MENU_SELECT, 0.16f, 550, 880, 0.05f, 0.2f, 0.28f);
    gen_blip(SFX_BUY, 0.18f, 988, 1319, 0.06f, 0.3f, 0.28f);
    gen_deny();
    gen_thunder();
    gen_beam();
    gen_warp();
    gen_engine();
    gen_quake();
    gen_blip(SFX_POP, 0.12f, 900, 220, 0.04f, 0.3f, 0.3f);
    gen_hiss();
    gen_freeze();
    static const float REPAIR[3] = { 659.25f, 880, 1318.5f };
    gen_notes(SFX_REPAIR, REPAIR, 3, 0.07f, 0.12f, 0.3f, false);
    static const float TURN[2] = { 783.99f, 1174.66f };
    gen_notes(SFX_TURN, TURN, 2, 0.09f, 0.14f, 0.22f, false);
    static const float LOSE[4] = { 440, 349.23f, 293.66f, 220 };
    gen_notes(SFX_LOSE, LOSE, 4, 0.2f, 0.25f, 0.33f, true);
    gen_nuke();
    gen_whistle();
}

/* ---------- music: two loops composed at start-up ---------- */
static float midi_hz(int m) { return 440.0f * powf(2.0f, (float)(m - 69) / 12.0f); }

typedef struct { float *s; int n; } Score;

/* add a note; samples past the end wrap to the start so the loop is seamless */
static void note(Score *sc, float start, float dur, int midi, float amp, int wave,
                 float attack, float release)
{
    float hz = midi_hz(midi);
    int i0 = (int)(start * SR), len = (int)((dur + release) * SR);
    float ph = 0, lp = 0;
    for (int k = 0; k < len; k++) {
        float t = (float)k / SR;
        ph += hz / SR;
        ph -= (int)ph;
        float v;
        switch (wave) {
        case 0: v = sinf(6.2832f * ph); break;                               /* sine */
        case 1: lp += lpk(hz * 3) * ((2 * ph - 1) - lp); v = lp; break;      /* soft saw */
        case 2: v = tanhf(sinf(6.2832f * ph) * 2.5f) * 0.8f; break;          /* buzzy */
        default: v = 4 * fabsf(ph - 0.5f) - 1; break;                        /* triangle */
        }
        float env = fminf(t / attack, 1);
        if (t > dur) env *= expf(-(t - dur) / (release * 0.35f));
        sc->s[(i0 + k) % sc->n] += v * env * amp;
    }
}

static void drum(Score *sc, float start, int kind, float amp)
{
    int i0 = (int)(start * SR), len = (int)(0.35f * SR);
    float lp = 0, ph = 0;
    for (int k = 0; k < len; k++) {
        float t = (float)k / SR, v;
        if (kind == 0) {                       /* kick */
            ph += 6.2832f * (42 + 90 * expf(-t * 30)) / SR;
            v = sinf(ph) * expf(-t / 0.12f);
        } else if (kind == 1) {                /* snare */
            float x = snoise();
            lp += lpk(3000) * (x - lp);
            ph += 6.2832f * 185 / SR;
            v = (lp * 0.9f + sinf(ph) * 0.4f) * expf(-t / 0.07f);
        } else {                               /* hat */
            float x = snoise();
            lp += lpk(6000) * (x - lp);
            v = (x - lp) * expf(-t / 0.018f);
        }
        sc->s[(i0 + k) % sc->n] += v * amp;
    }
}

static int16_t *music_pcm[MUSIC_COUNT];
static size_t music_frames[MUSIC_COUNT];

static void finish_score(int track, Score *sc, float peak)
{
    float m = 1e-6f;
    for (int i = 0; i < sc->n; i++) if (fabsf(sc->s[i]) > m) m = fabsf(sc->s[i]);
    int16_t *out = malloc((size_t)sc->n * sizeof *out);
    if (out) {
        for (int i = 0; i < sc->n; i++) out[i] = (int16_t)(tanhf(sc->s[i] / m * 1.2f) * peak * 32767);
        music_pcm[track] = out;
        music_frames[track] = (size_t)sc->n;
    }
    free(sc->s);
}

/* Menu: A minor at 84 bpm, eight bars. Pad, bass, arpeggio, soft drums. */
static void compose_menu(void)
{
    const float beat = 60.0f / 84.0f, bar = beat * 4;
    Score sc = { NULL, (int)(bar * 8 * SR) };
    if (!(sc.s = calloc((size_t)sc.n, sizeof(float)))) return;
    static const int ROOT[8] = { 57, 53, 48, 55, 57, 53, 55, 52 };       /* A F C G A F G E */
    static const int MINOR[8] = { 1, 0, 0, 0, 1, 0, 0, 0 };
    for (int b = 0; b < 8; b++) {
        float t0 = (float)b * bar;
        int r = ROOT[b], third = r + (MINOR[b] ? 3 : 4), fifth = r + 7;
        note(&sc, t0, bar, r, 0.10f, 1, 0.4f, 0.6f);
        note(&sc, t0, bar, third, 0.08f, 1, 0.4f, 0.6f);
        note(&sc, t0, bar, fifth, 0.08f, 1, 0.4f, 0.6f);
        note(&sc, t0, beat * 2, r - 24, 0.30f, 0, 0.01f, 0.2f);
        note(&sc, t0 + beat * 2, beat * 2, r - 24 + (b % 2 ? 7 : 0), 0.26f, 0, 0.01f, 0.2f);
        int arp[4] = { r + 12, third + 12, fifth + 12, third + 24 };
        for (int k = 0; k < 8; k++)
            note(&sc, t0 + (float)k * beat / 2, beat / 2, arp[k % 4], 0.05f, 3, 0.005f, 0.3f);
        drum(&sc, t0, 0, 0.35f);
        drum(&sc, t0 + beat * 2, 0, 0.25f);
        for (int k = 0; k < 4; k++) drum(&sc, t0 + (float)k * beat + beat / 2, 2, 0.05f);
    }
    finish_score(MUSIC_MENU, &sc, 0.55f);
}

/* Battle: D minor at 118 bpm, sixteen bars. A marching snare, a driving
 * bass, power-chord pads and a brassy theme. */
static void compose_battle(void)
{
    const float beat = 60.0f / 118.0f, bar = beat * 4;
    Score sc = { NULL, (int)(bar * 16 * SR) };
    if (!(sc.s = calloc((size_t)sc.n, sizeof(float)))) return;
    static const int ROOT[16] = { 50, 50, 46, 48, 50, 50, 46, 45,
                                  43, 46, 48, 45, 50, 46, 48, 45 };   /* Dm Dm Bb C ... */
    /* the theme, in quarter notes per bar (0 = rest), bars 0-7 then varied */
    static const int THEME[16][4] = {
        { 62, 65, 69, 67 }, { 65, 64, 62, 0 }, { 65, 62, 58, 62 }, { 64, 67, 72, 0 },
        { 62, 65, 69, 74 }, { 72, 69, 67, 65 }, { 65, 70, 69, 67 }, { 69, 0, 0, 0 },
        { 67, 70, 74, 72 }, { 70, 69, 65, 0 }, { 67, 72, 76, 74 }, { 73, 69, 64, 0 },
        { 74, 72, 69, 65 }, { 70, 69, 65, 62 }, { 67, 69, 72, 73 }, { 74, 0, 0, 0 },
    };
    for (int b = 0; b < 16; b++) {
        float t0 = (float)b * bar;
        int r = ROOT[b];
        note(&sc, t0, bar, r, 0.07f, 1, 0.05f, 0.3f);
        note(&sc, t0, bar, r + 7, 0.06f, 1, 0.05f, 0.3f);
        for (int k = 0; k < 8; k++)
            note(&sc, t0 + (float)k * beat / 2, beat / 2 * 0.8f, r - 12 + (k == 6 ? 7 : 0),
                 0.16f, 2, 0.004f, 0.08f);
        for (int k = 0; k < 4; k++)
            if (THEME[b][k])
                note(&sc, t0 + (float)k * beat, beat * (THEME[b][k + (k < 3)] == 0 && k < 3 ? 1.9f : 0.9f),
                     THEME[b][k], 0.07f, 1, 0.02f, 0.25f);
        drum(&sc, t0, 0, 0.45f);
        drum(&sc, t0 + beat * 2, 0, 0.4f);
        drum(&sc, t0 + beat * 3.5f, 0, 0.25f);
        drum(&sc, t0 + beat, 1, 0.28f);
        drum(&sc, t0 + beat * 3, 1, 0.28f);
        if (b % 4 == 3)
            for (int k = 0; k < 4; k++) drum(&sc, t0 + beat * 3 + (float)k * beat / 4, 1, 0.12f + 0.04f * (float)k);
        for (int k = 0; k < 8; k++) drum(&sc, t0 + (float)k * beat / 2, 2, k % 2 ? 0.06f : 0.035f);
    }
    finish_score(MUSIC_BATTLE, &sc, 0.5f);
}

static const char *const sfx_files[SFX_COUNT] = {
    [SFX_FIRE] = "sfx/fire.wav",
    [SFX_EXPL_SMALL] = "sfx/expl_small.wav",
    [SFX_EXPL_BIG] = "sfx/expl_big.wav",
    [SFX_DIRT] = "sfx/dirt.wav",
    [SFX_BOUNCE] = "sfx/bounce.wav",
    [SFX_SPLASH] = "sfx/splash.wav",
    [SFX_MIRV] = "sfx/mirv.wav",
    [SFX_DRILL] = "sfx/drill.wav",
    [SFX_SHIELD] = "sfx/shield.wav",
    [SFX_DEATH] = "sfx/death.wav",
    [SFX_WIN] = "sfx/win.wav",
    [SFX_MENU_MOVE] = "sfx/menu_move.wav",
    [SFX_MENU_SELECT] = "sfx/menu_select.wav",
    [SFX_BUY] = "sfx/buy.wav",
    [SFX_DENY] = "sfx/deny.wav",
};

static void load_external_sounds(void)
{
    for (int id = 0; id < SFX_COUNT; id++) {
        char full[768];
        char err[128];
        if (!sfx_files[id]) continue;
        if (snprintf(full, sizeof full, "%s/%s", art_root(), sfx_files[id]) >= (int)sizeof full)
            continue;
        (void)pcmmix_bank_load_wav(&sound_bank, (uint32_t)id, 0u,
                                   full, 1.0f, 1.0f,
                                   err, sizeof err);
    }
}

int sound_missing(char *buf, size_t n)
{
    int count = 0;
    size_t used = 0;
    if (n) buf[0] = '\0';
    for (int id = 0; id < SFX_COUNT; id++) {
        char full[768];
        if (!sfx_files[id]) continue;
        snprintf(full, sizeof full, "%s/%s", art_root(), sfx_files[id]);
        if (access(full, R_OK) == 0) continue;
        count++;
        if (used < n) {
            int k = snprintf(buf + used, n - used, "%s%s", used ? ", " : "", sfx_files[id]);
            if (k > 0) used += (size_t)k;
        }
    }
    return count;
}

/* ---------- public API ---------- */
static float masterGain = 0.8f, musicGain = 0.5f;
static int musicTrack = MUSIC_NONE;

bool sound_init(void)
{
    pcmmix_options options;

    if (mixer_started) return true;
    (void)pcmmix_bank_init(&sound_bank, SFX_COUNT, 0x51ed2701u);
    synth_all();
    load_external_sounds();
    compose_menu();
    compose_battle();
    pcmmix_options_init(&options);
    options.max_voices = 24;
    options.latency_ms = 60;
    options.output_channels = 2;
    if (!pcmmix_start(&mixer, &options)) return false;
    mixer_started = true;
    pcmmix_set_enabled(&mixer, enabled);
    return true;
}

void sound_shutdown(void)
{
    if (mixer_started) pcmmix_stop(&mixer);
    mixer_started = false;
    pcmmix_bank_clear(&sound_bank);
    for (int i = 0; i < MUSIC_COUNT; i++) {
        free(music_pcm[i]);
        music_pcm[i] = NULL;
    }
}

void sound_set_enabled(bool on)
{
    enabled = on;
    if (mixer_started) pcmmix_set_enabled(&mixer, on);
    if (on && musicTrack != MUSIC_NONE) {
        int t = musicTrack;
        musicTrack = MUSIC_NONE;
        sound_music(t);
    }
}
bool sound_is_enabled(void) { return enabled; }

void sound_set_volume(int master, int music)
{
    masterGain = clampf((float)master / 10.0f, 0, 1);
    musicGain = clampf((float)music / 10.0f, 0, 1);
    if (mixer_started && musicTrack != MUSIC_NONE && music_pcm[musicTrack]) {
        pcmmix_sample sample = { music_pcm[musicTrack], music_frames[musicTrack] };
        pcmmix_music_play(&mixer, &sample, masterGain * musicGain * 0.7f, true);
    }
}

void sound_music(int track)
{
    if (!mixer_started || track == musicTrack) return;
    musicTrack = track;
    if (track <= MUSIC_NONE || track >= MUSIC_COUNT || !music_pcm[track] || musicGain <= 0) {
        pcmmix_music_stop(&mixer, 0.8f);
        return;
    }
    /* pcmmix_music_play crossfades (0.5 s) from whatever loop is playing,
     * so the menu to battle switch needs no fade of its own */
    pcmmix_sample sample = { music_pcm[track], music_frames[track] };
    pcmmix_music_play(&mixer, &sample, masterGain * musicGain * 0.7f, true);
}

void sound_play_at(int id, float vol, float pitch, float x)
{
    if (!mixer_started || !enabled || id < 0 || id >= SFX_COUNT) return;
    if (pitch <= 0.05f) pitch = 1;
    pitch *= 0.97f + srandf() * 0.06f;   /* tiny jitter so repeats vary */
    float pan = G.W > 0 ? clampf((x / (float)G.W) * 2 - 1, -1, 1) * 0.7f : 0;
    (void)pcmmix_bank_play_pan(&mixer, &sound_bank, (uint32_t)id,
                               clampf(vol * masterGain, 0, 1), pitch, pan);
}

void sound_play(int id, float vol, float pitch)
{
    if (!mixer_started || !enabled || id < 0 || id >= SFX_COUNT) return;
    if (pitch <= 0.05f) pitch = 1;
    pitch *= 0.97f + srandf() * 0.06f;
    (void)pcmmix_bank_play(&mixer, &sound_bank, (uint32_t)id,
                           clampf(vol * masterGain, 0, 1), pitch);
}
