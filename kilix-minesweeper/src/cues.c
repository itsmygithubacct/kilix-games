/* The survey's four sound cues, synthesized at start-up.
 *
 * Every cue is made here from sines, a seeded noise source and envelopes, so
 * there are no sound files to ship. The levels are set for the default
 * volume (50%, a gain of 1.0) and checked by `make test`, which renders the
 * cues with --sound-render and measures them against docs/audio-levels.json:
 * a found mine and a finished chart lead at -16 LUFS, the sounding that
 * plays on nearly every click sits at -23 and the marker at -25. */
#include "survey.h"
#include <math.h>
#include <stdio.h>
#include <string.h>

#define TAU 6.283185307179586

typedef struct {
    uint32_t state;
    double low;
} Noise;

static double white(Noise *n)
{
    n->state = n->state * 1664525u + 1013904223u;
    return (double)(n->state >> 8) / 8388608.0 - 1.0;
}

/* one-pole low-pass of white noise; `k` in (0, 1], smaller is darker */
static double dark(Noise *n, double k)
{
    n->low += k * (white(n) - n->low);
    return n->low;
}

static double attack(double t, double seconds)
{
    return t < seconds ? t / seconds : 1.0;
}

/* Sounding a tile: a short sonar ping that glides down a little, with a
 * soft water tick under its start. */
static int synth_reveal(float *out, int max)
{
    int n = (int)(.24 * CUE_RATE);
    Noise z = {0x5eed01u, 0};
    double phase = 0;
    for (int i = 0; i < n && i < max; i++) {
        double t = (double)i / CUE_RATE;
        double f = 760 + 260 * exp(-t * 38);
        phase += TAU * f / CUE_RATE;
        double ping = (sin(phase) + .22 * sin(2 * phase) + .08 * sin(3.01 * phase)) *
                      attack(t, .003) * exp(-t * 19);
        double tick = dark(&z, .35) * exp(-t * 160);
        out[i] = (float)(ping + .7 * tick);
    }
    return n < max ? n : max;
}

/* Placing or lifting a marker: a wooden tock, two inharmonic partials over
 * a click of noise. */
static int synth_mark(float *out, int max)
{
    int n = (int)(.16 * CUE_RATE);
    Noise z = {0x7a9u, 0};
    for (int i = 0; i < n && i < max; i++) {
        double t = (double)i / CUE_RATE;
        double body = (sin(TAU * 1180 * t) * exp(-t * 55) + .6 * sin(TAU * 1730 * t) * exp(-t * 75) +
                       .45 * sin(TAU * 410 * t) * exp(-t * 32)) * attack(t, .0015);
        double click = white(&z) * exp(-t * 420);
        out[i] = (float)(body + .5 * click);
    }
    return n < max ? n : max;
}

/* Sounding a mine: a deep underwater thump whose pitch falls away, a burst
 * of dark noise for the blast, and a rumble with bubbles rising in its tail.
 * A gentle tanh keeps the thump's crest low enough to be heard at level. */
static int synth_sunk(float *out, int max)
{
    int n = (int)(1.6 * CUE_RATE);
    Noise blast = {0xb1a57u, 0}, rumble = {0x2u, 0};
    double phase = 0, low = 0;
    for (int i = 0; i < n && i < max; i++) {
        double t = (double)i / CUE_RATE;
        double f = 38 + 110 * exp(-t * 9);
        phase += TAU * f / CUE_RATE;
        double thump = sin(phase) * attack(t, .004) * exp(-t * 3.2);
        double burst = dark(&blast, .22) * 2.6 * attack(t, .002) * exp(-t * 7);
        low += .02 * (dark(&rumble, .05) - low);
        double roll = low * 26 * attack(t, .05) * exp(-t * 1.6);
        /* bubbles: short rising chirps scattered through the tail */
        double bubbles = 0;
        for (int b = 0; b < 7; b++) {
            double start = .18 + b * .17 + .05 * sin(b * 2.3);
            double u = t - start;
            if (u > 0 && u < .06) {
                double bf = 340 + b * 55 + 2600 * u;
                bubbles += sin(TAU * bf * u) * sin(M_PI * u / .06) * (.5 - .05 * b);
            }
        }
        out[i] = (float)tanh(1.6 * (thump + burst + roll) + .5 * bubbles);
    }
    return n < max ? n : max;
}

/* The chart is finished: a rising four-note bell arpeggio over a held
 * fifth, like a harbour bell answering. */
static int synth_cleared(float *out, int max)
{
    static const double notes[] = {523.25, 659.25, 783.99, 1046.5};
    int n = (int)(1.7 * CUE_RATE);
    for (int i = 0; i < n && i < max; i++) {
        double t = (double)i / CUE_RATE, v = 0;
        for (int k = 0; k < 4; k++) {
            double u = t - k * .11;
            if (u <= 0)
                continue;
            double f = notes[k];
            double env = attack(u, .004) * exp(-u * (2.4 + k * .3));
            /* a bell: the fundamental, a bright partial and a soft hum */
            v += env * (sin(TAU * f * u) + .32 * sin(TAU * f * 2.76 * u) * exp(-u * 6) +
                        .18 * sin(TAU * f * .5 * u));
        }
        double pad = attack(t, .25) * exp(-t * 1.4) *
                     (sin(TAU * 261.63 * t) + .7 * sin(TAU * 392.0 * t));
        out[i] = (float)(.42 * v + .3 * pad);
    }
    return n < max ? n : max;
}

/* Linear gain of each cue at the default volume, from docs/audio-levels.json
 * (tools/audio-levels.py measure on the --sound-render output). */
static const float cue_gain[CUE_COUNT + 1] = {0, .394f, .40f, .337f, .429f};

int cue_render(int cue, int16_t *out, int max)
{
    static float work[CUE_MAX];
    if (cue < 1 || cue > CUE_COUNT || max <= 0)
        return 0;
    if (max > CUE_MAX)
        max = CUE_MAX;
    memset(work, 0, sizeof work);
    int (*make[])(float *, int) = {0, synth_reveal, synth_mark, synth_sunk, synth_cleared};
    int n = make[cue](work, max);
    /* start from silence within half a millisecond and fade the last 50 ms,
     * so no cue begins or ends on a click */
    int rise = CUE_RATE / 2000, fade = CUE_RATE / 20;
    for (int i = 0; i < n; i++) {
        double edge = i < rise ? (double)i / rise : n - i < fade ? (double)(n - i) / fade : 1.0;
        double s = work[i] * edge * cue_gain[cue] * 32767.0;
        out[i] = (int16_t)(s > 32767 ? 32767 : s < -32768 ? -32768 : lrint(s));
    }
    return n;
}

static void put16(FILE *f, unsigned v)
{
    fputc((int)(v & 255), f);
    fputc((int)(v >> 8 & 255), f);
}

static void put32(FILE *f, unsigned long v)
{
    put16(f, (unsigned)(v & 0xffff));
    put16(f, (unsigned)(v >> 16 & 0xffff));
}

/* --sound-render DIR: write each cue as a mono 16-bit WAV for measuring. */
int sound_render(const char *dir)
{
    static const char *names[] = {0, "reveal", "mark", "sunk", "cleared"};
    static int16_t pcm[CUE_MAX];
    for (int cue = 1; cue <= CUE_COUNT; cue++) {
        char path[4096];
        snprintf(path, sizeof path, "%s/%s.wav", dir, names[cue]);
        int n = cue_render(cue, pcm, CUE_MAX);
        FILE *f = fopen(path, "wb");
        if (!f) {
            perror(path);
            return 1;
        }
        unsigned long bytes = (unsigned long)n * 2;
        fwrite("RIFF", 1, 4, f);
        put32(f, 36 + bytes);
        fwrite("WAVEfmt ", 1, 8, f);
        put32(f, 16);
        put16(f, 1);
        put16(f, 1);
        put32(f, CUE_RATE);
        put32(f, CUE_RATE * 2ul);
        put16(f, 2);
        put16(f, 16);
        fwrite("data", 1, 4, f);
        put32(f, bytes);
        for (int i = 0; i < n; i++)
            put16(f, (unsigned)(uint16_t)pcm[i]);
        if (fclose(f) != 0) {
            perror(path);
            return 1;
        }
        printf("wrote %s (%d samples)\n", path, n);
    }
    return 0;
}
