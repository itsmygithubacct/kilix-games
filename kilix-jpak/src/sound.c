/* Deterministic procedural audio: every effect and every music loop is
 * synthesized at start-up (music lazily, on first use).  There are no sound
 * files to install. */
#include "kilix_jpak.h"
#include "pcmmix_bank.h"

#include <math.h>
#include <pthread.h>
#include <stdatomic.h>
#include <stdint.h>
#include <stdio.h>
#include <stdlib.h>
#include <string.h>

#define SAMPLE_RATE 44100
#define TAU 6.2831853071795864769f
#define TRACKS 7

static pcmmix_bank sound_bank;
static pcmmix mixer;
static bool started, baked;
static int jet_voice = -1;
static uint32_t noise_state = 0x5eedc0deu;
static float master = .7f;
static bool sfx_on = true, music_on = true;
static int current_track = -2;
static pcmmix_sample tracks[TRACKS];
static int16_t *track_data[TRACKS];

static float noise_sample(void)
{
    noise_state ^= noise_state << 13;
    noise_state ^= noise_state >> 17;
    noise_state ^= noise_state << 5;
    return ((noise_state >> 8) * (1.0f / 8388608.0f)) - 1.0f;
}

static int16_t *to_pcm(const float *input, size_t count, float peak, bool fade)
{
    float maximum = 1e-6f;
    for (size_t i = 0; i < count; i++) {
        float a = fabsf(input[i]);
        if (a > maximum) maximum = a;
    }
    int16_t *data = malloc(count * sizeof *data);
    if (!data) return NULL;
    float gain = peak / maximum;
    size_t edge = SAMPLE_RATE / 200;
    for (size_t i = 0; i < count; i++) {
        float value = input[i] * gain;
        if (fade && i < edge) value *= (float)i / (float)edge;
        if (fade && count - i < edge) value *= (float)(count - i) / (float)edge;
        value = clampf(value, -1.0f, 1.0f);
        data[i] = (int16_t)lrintf(value * 32767.0f);
    }
    return data;
}

static void bake(int id, const float *input, size_t count, float peak, bool fade)
{
    int16_t *data = to_pcm(input, count, peak, fade);
    if (!data) return;
    pcmmix_bank_clear_cue(&sound_bank, (uint32_t)id);
    if (!pcmmix_bank_take(&sound_bank, (uint32_t)id, 0u, data, count, 1.0f, 1.0f))
        free(data);
}

/* waveform: 0 sine+, 1 triangle, 2 square, 3 noisy, 4 saw */
static float wave(int waveform, float phase)
{
    switch (waveform) {
    case 1: return asinf(sinf(phase)) * (2.0f / 3.14159265f);
    case 2: return sinf(phase) > 0 ? 1.0f : -1.0f;
    case 4: { float p = fmodf(phase / TAU, 1.0f); return p * 2 - 1; }
    default: return sinf(phase) + .18f * sinf(phase * 2.01f);
    }
}

static void synth_tone(int id, float duration, float f0, float f1,
                       float decay, float peak, int waveform)
{
    size_t count = (size_t)(duration * SAMPLE_RATE);
    float *buffer = calloc(count, sizeof *buffer);
    if (!buffer) return;
    float phase = 0, filter = 0;
    for (size_t i = 0; i < count; i++) {
        float t = (float)i / SAMPLE_RATE;
        float u = t / duration;
        float frequency = f0 * powf(f1 / f0, u);
        phase += TAU * frequency / SAMPLE_RATE;
        float w;
        if (waveform == 3) {
            filter += .16f * (noise_sample() - filter);
            w = filter * .78f + sinf(phase) * .35f;
        } else w = wave(waveform, phase);
        float envelope = decay > 0 ? expf(-t / decay) : 1.0f;
        buffer[i] = w * envelope;
    }
    bake(id, buffer, count, peak, true);
    free(buffer);
}

static void synth_notes(int id, const float *notes, int note_count,
                        float spacing, float note_length, float peak, int waveform)
{
    float duration = spacing * (note_count - 1) + note_length;
    size_t count = (size_t)(duration * SAMPLE_RATE);
    float *buffer = calloc(count, sizeof *buffer);
    if (!buffer) return;
    for (int n = 0; n < note_count; n++) {
        size_t start = (size_t)(n * spacing * SAMPLE_RATE);
        size_t length = (size_t)(note_length * SAMPLE_RATE);
        for (size_t i = 0; i < length && start + i < count; i++) {
            float t = (float)i / SAMPLE_RATE;
            float phase = TAU * notes[n] * t;
            float envelope = expf(-t / (note_length * .52f));
            buffer[start + i] += (wave(waveform, phase) * .7f + sinf(phase * 2) * .12f) * envelope;
        }
    }
    bake(id, buffer, count, peak, true);
    free(buffer);
}

static void synth_noise_burst(int id, float duration, float cutoff, float decay,
                              float body_hz, float peak)
{
    size_t count = (size_t)(duration * SAMPLE_RATE);
    float *buffer = calloc(count, sizeof *buffer);
    if (!buffer) return;
    float low = 0, phase = 0;
    for (size_t i = 0; i < count; i++) {
        float t = (float)i / SAMPLE_RATE;
        low += (cutoff * expf(-t * 5) + .01f) * (noise_sample() - low);
        phase += TAU * (body_hz * expf(-t * 6) + body_hz * .3f) / SAMPLE_RATE;
        buffer[i] = tanhf((low * 1.6f + sinf(phase) * .7f) * expf(-t / decay) * 2.0f);
    }
    bake(id, buffer, count, peak, true);
    free(buffer);
}

static void synth_jet(void)
{
    size_t count = SAMPLE_RATE / 3;
    float *buffer = calloc(count, sizeof *buffer);
    if (!buffer) return;
    float low = 0;
    noise_state = 0x7a11ce55u;
    for (size_t i = 0; i < count; i++) {
        float window = .5f - .5f * cosf(TAU * (float)i / (float)count);
        low += .055f * (noise_sample() - low);
        /* exactly 24 cycles: the loop seam is continuous */
        float phase = TAU * 24.0f * (float)i / (float)count;
        buffer[i] = low * window * .82f + sinf(phase) * .26f;
    }
    bake(SFX_JET, buffer, count, .40f, false);
    free(buffer);
}

static void synth_all(void)
{
    noise_state = 0x5eedc0deu;
    synth_tone(SFX_MENU, .06f, 620, 760, .05f, .22f, 1);
    synth_jet();
    { const float n[] = {1318.5f, 1975.5f};
      synth_notes(SFX_BOLT, n, 2, .035f, .09f, .22f, 1); }
    synth_tone(SFX_PICKUP, .22f, 420, 1100, .14f, .30f, 1);
    synth_tone(SFX_JUMP, .12f, 240, 520, .08f, .26f, 2);
    synth_tone(SFX_SHOOT, .10f, 1500, 420, .05f, .22f, 2);
    synth_tone(SFX_STOMP, .14f, 300, 90, .07f, .40f, 2);
    synth_tone(SFX_ENEMY_HIT, .08f, 900, 500, .04f, .28f, 2);
    synth_noise_burst(SFX_EXPLODE, .45f, .35f, .14f, 70, .55f);
    synth_noise_burst(SFX_HURT, .40f, .22f, .15f, 110, .55f);
    { const float n[] = {659.25f, 830.61f, 987.77f, 1318.5f, 1661.2f};
      synth_notes(SFX_RELIC, n, 5, .07f, .35f, .40f, 1); }
    { const float n[] = {392.0f, 554.37f, 739.99f, 1046.5f};
      synth_notes(SFX_SECRET, n, 4, .09f, .30f, .36f, 0); }
    { const float n[] = {523.25f, 783.99f, 1046.5f};
      synth_notes(SFX_CHECKPOINT, n, 3, .07f, .28f, .34f, 1); }
    synth_tone(SFX_SPRING, .25f, 200, 900, .18f, .30f, 1);
    synth_noise_burst(SFX_BREAK, .25f, .5f, .07f, 180, .45f);
    synth_noise_burst(SFX_LAND, .09f, .18f, .03f, 60, .30f);
    { const float n[] = {293.66f, 440.0f, 659.25f, 987.77f};
      synth_notes(SFX_EXIT, n, 4, .065f, .25f, .38f, 0); }
    { const float n[] = {392.0f, 523.25f, 659.25f, 783.99f, 1046.5f};
      synth_notes(SFX_CLEAR, n, 5, .095f, .31f, .42f, 1); }
    { const float n[] = {523.25f, 659.25f, 783.99f, 1046.5f};
      synth_notes(SFX_LIFE, n, 4, .08f, .3f, .40f, 2); }
    synth_tone(SFX_GAMEOVER, .9f, 330, 55, .45f, .43f, 1);
    { const float n[] = {261.63f, 329.63f, 392.0f, 523.25f, 659.25f,
                         783.99f, 1046.5f, 1318.51f};
      synth_notes(SFX_VICTORY, n, 8, .12f, .48f, .48f, 1); }
    synth_tone(SFX_BOSS_ROAR, .7f, 140, 48, .35f, .50f, 3);
    synth_tone(SFX_BOSS_HIT, .12f, 300, 140, .06f, .36f, 4);
    synth_tone(SFX_ZAP, .16f, 1800, 300, .08f, .22f, 4);
    synth_noise_burst(SFX_SPLASH, .35f, .6f, .10f, 300, .30f);
    synth_tone(SFX_SELECT, .12f, 520, 1040, .07f, .26f, 1);
}

/* ------------------------------------------------------------ music
 *
 * Each track is a 32-bar arrangement in four 8-bar sections that loops
 * seamlessly: A (the groove), B (a second chord progression and motif over
 * pads), A' (the theme answered higher, with fills) and a breakdown (pedal
 * bass, pads and hats) that builds back into A.  Tracks are synthesized on
 * a worker thread the first time they are wanted, so a stage starts
 * without a hitch; the old track keeps playing until the new one is ready. */

typedef struct {
    float bpm;
    int root;               /* MIDI note */
    int scale[7];
    int chords[4];          /* scale degrees, two bars each: sections A, A' */
    int chords_b[4];        /* sections B and the breakdown */
    int lead_wave, bass_wave;
    float swing;
    uint32_t seed;
    bool drums;
} Song;

static const Song SONGS[TRACKS] = {
    /* title: warm minor, laid back */
    {100, 57, {0, 2, 3, 5, 7, 8, 10}, {0, 5, 2, 6}, {3, 4, 0, 4}, 1, 1, 0, 11, true},
    /* rust docks: driving */
    {124, 57, {0, 2, 3, 5, 7, 8, 10}, {0, 0, 5, 6}, {3, 5, 4, 4}, 2, 4, 0, 23, true},
    /* glow mines: mysterious phrygian */
    {96, 52, {0, 1, 3, 5, 7, 8, 10}, {0, 1, 0, 6}, {5, 3, 1, 0}, 1, 1, .1f, 37, true},
    /* hydro gardens: bright lydian */
    {112, 62, {0, 2, 4, 6, 7, 9, 11}, {0, 1, 4, 0}, {5, 1, 3, 4}, 1, 1, .12f, 41, true},
    /* star core: tense */
    {134, 54, {0, 2, 3, 5, 7, 8, 11}, {0, 5, 3, 4}, {3, 5, 0, 4}, 2, 4, 0, 53, true},
    /* boss */
    {148, 49, {0, 1, 3, 5, 7, 8, 10}, {0, 6, 5, 1}, {5, 6, 0, 0}, 4, 2, 0, 67, true},
    /* victory: major */
    {118, 60, {0, 2, 4, 5, 7, 9, 11}, {0, 4, 5, 3}, {3, 4, 1, 4}, 1, 1, 0, 71, true},
};

#define SECTION_BARS 8
#define SECTIONS 4
#define TRACK_BARS (SECTION_BARS * SECTIONS)

static float midi_hz(float note)
{
    return 440.0f * powf(2.0f, (note - 69.0f) / 12.0f);
}

static int degree_note(const Song *s, int degree)
{
    int octave = degree >= 0 ? degree / 7 : (degree - 6) / 7;
    int d = degree - octave * 7;
    return s->root + s->scale[d] + octave * 12;
}

static void add_note(float *buf, size_t count, size_t start, float seconds,
                     float hz, float amp, int waveform, float attack, float release)
{
    size_t len = (size_t)(seconds * SAMPLE_RATE);
    float phase = 0;
    for (size_t i = 0; i < len && start + i < count; i++) {
        float t = (float)i / SAMPLE_RATE;
        float env = t < attack ? t / attack : expf(-(t - attack) / release);
        phase += TAU * hz / SAMPLE_RATE;
        buf[start + i] += wave(waveform, phase) * amp * env;
    }
}

/* A soft sustained chord tone: slow attack, held, gentle release. */
static void add_pad(float *buf, size_t count, size_t start, float seconds, float hz, float amp)
{
    size_t len = (size_t)(seconds * SAMPLE_RATE);
    float phase = 0, phase2 = 0;
    for (size_t i = 0; i < len && start + i < count; i++) {
        float t = (float)i / SAMPLE_RATE;
        float env = fminf(t / .35f, 1.0f) * fminf((seconds - t) / .5f, 1.0f);
        phase += TAU * hz / SAMPLE_RATE;
        phase2 += TAU * hz * 1.004f / SAMPLE_RATE;
        buf[start + i] += (wave(1, phase) + wave(1, phase2)) * .5f * amp * env;
    }
}

static float rng_noise(uint32_t *state)
{
    *state ^= *state << 13;
    *state ^= *state >> 17;
    *state ^= *state << 5;
    return ((*state >> 8) * (1.0f / 8388608.0f)) - 1.0f;
}

static int rng_int(uint32_t *state, int n)
{
    *state ^= *state << 13; *state ^= *state >> 17; *state ^= *state << 5;
    return (int)((*state >> 8) % (uint32_t)n);
}

static void add_drum(float *buf, size_t count, size_t start, int kind, float amp,
                     uint32_t *noise)
{
    size_t len = (size_t)((kind == 0 ? .22f : kind == 1 ? .16f : .04f) * SAMPLE_RATE);
    float phase = 0, low = 0;
    for (size_t i = 0; i < len && start + i < count; i++) {
        float t = (float)i / SAMPLE_RATE;
        float v;
        if (kind == 0) {          /* kick */
            phase += TAU * (55 + 110 * expf(-t * 30)) / SAMPLE_RATE;
            v = sinf(phase) * expf(-t * 14);
        } else if (kind == 1) {   /* snare */
            low += .5f * (rng_noise(noise) - low);
            phase += TAU * 190 / SAMPLE_RATE;
            v = (low * .8f + sinf(phase) * .3f) * expf(-t * 22);
        } else {                  /* hat */
            float n = rng_noise(noise);
            v = (n - low) * expf(-t * 90);
            low = n;
        }
        buf[start + i] += v * amp;
    }
}

/* Synthesizes track `t` into a new 16-bit buffer; no shared state, so it
 * may run on any thread. */
static int16_t *render_track(int t, size_t *frames)
{
    const Song *s = &SONGS[t];
    float beat = 60.0f / s->bpm;
    float sixteenth = beat / 4;
    float bar_len = beat * 4;
    size_t count = (size_t)(TRACK_BARS * bar_len * SAMPLE_RATE);
    float *buf = calloc(count, sizeof *buf);
    if (!buf) return NULL;
    uint32_t rng = s->seed * 2654435761u + 1u;
    uint32_t noise = s->seed * 7919u + 3u;
    int motif_a[16], motif_b[16];
    for (int i = 0; i < 16; i++) motif_a[i] = rng_int(&rng, 5) - 1;
    for (int i = 0; i < 16; i++) motif_b[i] = rng_int(&rng, 5) - 1;
    static const int arp_up[4] = {0, 2, 4, 7}, arp_down[4] = {7, 4, 2, 0};
    for (int gbar = 0; gbar < TRACK_BARS; gbar++) {
        int sec = gbar / SECTION_BARS, bar = gbar % SECTION_BARS;
        const int *prog = (sec == 1 || sec == 3) ? s->chords_b : s->chords;
        int chord = prog[(bar / 2) % 4];
        size_t bar_at = (size_t)(gbar * bar_len * SAMPLE_RATE);
        /* pads under B and the breakdown, one chord per two bars */
        if ((sec == 1 || sec == 3) && bar % 2 == 0) {
            for (int k = 0; k < 3; k++)
                add_pad(buf, count, bar_at, bar_len * 2, midi_hz((float)degree_note(s, chord + k * 2) - 12),
                        sec == 3 ? .055f : .04f);
        }
        for (int step = 0; step < 16; step++) {
            float sw = (step & 1) ? s->swing * sixteenth : 0;
            size_t at = (size_t)(((gbar * 16 + step) * sixteenth + sw) * SAMPLE_RATE);
            bool fill = (bar == 3 || bar == 7) && step >= 12 && sec != 3;
            /* bass */
            if (sec == 3) {
                if (step == 0 || (bar >= 6 && step % 4 == 0))
                    add_note(buf, count, at, step == 0 && bar < 6 ? bar_len * .95f : sixteenth * 3.5f,
                             midi_hz((float)degree_note(s, chord) - 24), .30f, s->bass_wave, .01f,
                             bar < 6 ? .9f : .14f);
            } else if ((step & 1) == 0) {
                int deg = chord + ((step % 8) == 6 ? 4 : 0) + (sec == 1 && step == 10 ? 7 : 0);
                add_note(buf, count, at, sixteenth * 1.8f,
                         midi_hz((float)degree_note(s, deg) - 24), .30f, s->bass_wave, .005f, .12f);
            }
            /* arpeggio */
            if (sec == 0) {
                add_note(buf, count, at, sixteenth * .9f,
                         midi_hz((float)degree_note(s, chord + arp_up[(step + bar) % 4])), .07f, 1, .003f, .05f);
            } else if (sec == 1) {
                add_note(buf, count, at, sixteenth * .9f,
                         midi_hz((float)degree_note(s, chord + arp_down[(step + bar) % 4])), .06f, 1, .003f, .05f);
            } else if (sec == 2) {
                add_note(buf, count, at, sixteenth * .9f,
                         midi_hz((float)degree_note(s, chord + arp_up[(step + bar) % 4] + 7)), .055f, 1, .003f, .045f);
            } else if ((step & 1) == 0) {
                add_note(buf, count, at, sixteenth * 1.6f,
                         midi_hz((float)degree_note(s, chord + arp_up[(step / 2 + bar) % 4])), .045f, 1, .004f, .08f);
            }
            /* lead: a motif that answers itself every other bar */
            int roll = rng_int(&rng, 6);
            if (sec == 3) {
                if (step == 0 && bar % 2 == 1 && bar < 6) {
                    int m = motif_a[(bar * 3) % 16];
                    if (m < 0) m = 0;
                    add_note(buf, count, at, sixteenth * 10, midi_hz((float)degree_note(s, chord + m * 2 + 7)),
                             .09f, s->lead_wave, .04f, sixteenth * 6);
                }
            } else if (step % 4 == 0 || (step % 4 == 3 && roll < 2)) {
                const int *motif = sec == 1 ? motif_b : motif_a;
                int m = motif[(step + (bar & 1) * 5) % 16];
                if (m >= 0 && !(bar % 4 == 3 && step > 8)) {
                    int ldeg = chord + m * 2 + 7;
                    if (sec == 1) ldeg -= 2;                    /* B sits lower */
                    if (sec == 2 && (bar & 1)) ldeg += 2;       /* A' answers a third up */
                    float len = sixteenth * (step % 8 == 0 ? 3.5f : 1.6f);
                    if (sec == 1) len *= 1.4f;
                    add_note(buf, count, at, len, midi_hz((float)degree_note(s, ldeg)),
                             .11f, s->lead_wave, .01f, len * .6f);
                    if (sec == 2)    /* doubled an octave below, quietly */
                        add_note(buf, count, at, len, midi_hz((float)degree_note(s, ldeg - 7)),
                                 .045f, 1, .01f, len * .6f);
                }
            }
            /* drums */
            if (!s->drums) continue;
            if (sec == 3) {
                if (step % 2 == 0) add_drum(buf, count, at, 2, bar < 4 ? .05f : .08f, &noise);
                if (bar == 6 && step % 4 == 0) add_drum(buf, count, at, 0, .45f, &noise);
                if (bar == 7 && step % 2 == 0)
                    add_drum(buf, count, at, 1, .12f + .02f * (float)step, &noise);
                continue;
            }
            if (step % 8 == 0 || (t == 5 && step % 4 == 0) || (sec == 1 && step == 10))
                add_drum(buf, count, at, 0, .55f, &noise);
            if (fill) add_drum(buf, count, at, 1, .22f + .03f * (float)(step - 12), &noise);
            else if (step % 8 == 4) add_drum(buf, count, at, 1, .32f, &noise);
            if (step % 2 == 0) add_drum(buf, count, at, 2, .08f, &noise);
        }
    }
    /* soft wrap so the loop seam does not click */
    size_t fade = SAMPLE_RATE / 50;
    for (size_t i = 0; i < fade && i < count; i++) {
        float k = (float)i / (float)fade;
        buf[i] *= k;
        buf[count - 1 - i] *= k;
    }
    int16_t *pcm = to_pcm(buf, count, .55f, false);
    free(buf);
    *frames = count;
    return pcm;
}

/* Synchronous bake (the sound test, and the fallback if no thread). */
static void bake_track(int t)
{
    if (track_data[t]) return;
    size_t frames = 0;
    int16_t *pcm = render_track(t, &frames);
    if (!pcm) return;
    track_data[t] = pcm;
    tracks[t].frames = pcm;
    tracks[t].frame_count = frames;
}

/* One background bake at a time. */
static pthread_t bake_thread;
static bool bake_running;
static atomic_int bake_done;          /* 1 once the worker has finished */
static int bake_track_id = -1;
static int16_t *bake_result;
static size_t bake_frames;
static int wanted_track = -1;         /* waiting to be played once baked */

static void *bake_worker(void *arg)
{
    (void)arg;
    bake_result = render_track(bake_track_id, &bake_frames);
    atomic_store(&bake_done, 1);
    return NULL;
}

static void bake_collect(bool wait)
{
    if (!bake_running) return;
    if (!wait && !atomic_load(&bake_done)) return;
    pthread_join(bake_thread, NULL);
    bake_running = false;
    int t = bake_track_id;
    if (bake_result && !track_data[t]) {
        track_data[t] = bake_result;
        tracks[t].frames = bake_result;
        tracks[t].frame_count = bake_frames;
    } else {
        free(bake_result);
    }
    bake_result = NULL;
    bake_track_id = -1;
}

static void bake_start(int t)
{
    if (bake_running || track_data[t]) return;
    bake_track_id = t;
    bake_result = NULL;
    atomic_store(&bake_done, 0);
    if (pthread_create(&bake_thread, NULL, bake_worker, NULL) == 0) {
        bake_running = true;
    } else {
        bake_track_id = -1;
        bake_track(t);
    }
}

static void music_service(void)
{
    bake_collect(false);
    if (wanted_track < 0) return;
    if (track_data[wanted_track]) {
        int t = wanted_track;
        wanted_track = -1;
        if (started && music_on && t == current_track)
            pcmmix_music_play(&mixer, &tracks[t], .42f * master, true);
        return;
    }
    bake_start(wanted_track);
}

/* ------------------------------------------------------------ api */

bool sound_init(void)
{
    if (!baked) {
        (void)pcmmix_bank_init(&sound_bank, SFX_COUNT, 0x5eedc0deu);
        synth_all();
        baked = true;
    }
    pcmmix_options options;
    pcmmix_options_init(&options);
    options.sample_rate = SAMPLE_RATE;
    options.max_voices = 28;
    if (!pcmmix_start(&mixer, &options)) return false;
    started = true;
    pcmmix_set_enabled(&mixer, true);
    return true;
}

void sound_shutdown(void)
{
    if (started) pcmmix_stop(&mixer);
    started = false;
    bake_collect(true);
    wanted_track = -1;
    jet_voice = -1;
    current_track = -2;
    pcmmix_bank_clear(&sound_bank);
    baked = false;
    for (int i = 0; i < TRACKS; i++) {
        free(track_data[i]);
        track_data[i] = NULL;
        memset(&tracks[i], 0, sizeof tracks[i]);
    }
}

void sound_set_volume(float level, bool sfx, bool music)
{
    master = clampf(level, 0, 1);
    sfx_on = sfx;
    bool was_music = music_on;
    music_on = music;
    if (!started) return;
    if (!sfx_on && jet_voice > 0) { pcmmix_voice_stop(&mixer, jet_voice); jet_voice = -1; }
    if (!music_on) pcmmix_music_stop(&mixer, .3f);
    int track = current_track;
    if (music_on && (!was_music || track >= 0)) { current_track = -2; sound_music(track); }
}

void sound_play(int id, float volume, float pitch)
{
    if (!started || !sfx_on || id < 0 || id >= SFX_COUNT || id == SFX_JET) return;
    (void)pcmmix_bank_play(&mixer, &sound_bank, (uint32_t)id, volume * master, pitch);
}

void sound_jet(bool active, float intensity)
{
    if (!started) return;
    if (!active || !sfx_on || master <= 0) {
        if (jet_voice > 0) pcmmix_voice_stop(&mixer, jet_voice);
        jet_voice = -1;
        return;
    }
    float volume = (.10f + clampf(intensity, 0, 1) * .14f) * master;
    if (jet_voice > 0 && pcmmix_voice_active(&mixer, jet_voice)) {
        pcmmix_voice_set(&mixer, jet_voice, volume, .94f + intensity * .16f);
        return;
    }
    jet_voice = pcmmix_bank_loop(&mixer, &sound_bank, SFX_JET, volume, .98f);
}

void sound_music(int track)
{
    if (track == current_track) return;
    current_track = track;
    if (!started) return;
    if (track < 0 || track >= TRACKS || !music_on) {
        wanted_track = -1;
        pcmmix_music_stop(&mixer, .6f);
        return;
    }
    wanted_track = track;
    music_service();
}

void sound_tick(float dt)
{
    (void)dt;
    if (started) music_service();
}

bool sound_selftest(char *error, size_t len)
{
    pcmmix_bank bank_check;
    (void)bank_check;
    if (!baked) {
        (void)pcmmix_bank_init(&sound_bank, SFX_COUNT, 0x5eedc0deu);
        synth_all();
        baked = true;
    }
    for (int id = 0; id < SFX_COUNT; id++) {
        if (pcmmix_bank_variant_count(&sound_bank, (uint32_t)id) == 0) {
            snprintf(error, len, "sound %d was not synthesized", id);
            return false;
        }
    }
    for (int t = 0; t < TRACKS; t++) {
        bake_track(t);
        if (!track_data[t] || tracks[t].frame_count < SAMPLE_RATE * 4) {
            snprintf(error, len, "music track %d was not synthesized", t);
            return false;
        }
        int peak = 0;
        for (size_t i = 0; i < tracks[t].frame_count; i += 7) {
            int v = abs(track_data[t][i]);
            if (v > peak) peak = v;
        }
        if (peak < 2000) {
            snprintf(error, len, "music track %d is silent", t);
            return false;
        }
        double sum = 0;
        for (size_t i = 0; i < tracks[t].frame_count; i++)
            sum += (double)track_data[t][i] * track_data[t][i];
        double rms_db = 20 * log10(sqrt(sum / (double)tracks[t].frame_count) / 32768.0 + 1e-12);
        double seconds = (double)tracks[t].frame_count / SAMPLE_RATE;
        if (getenv("KILIX_JPAK_SOUND_STATS"))
            fprintf(stderr, "track %d: %.1f s, rms %.1f dBFS, peak %d\n", t, seconds, rms_db, peak);
        const char *dump = getenv("KILIX_JPAK_SOUND_DUMP");    /* a directory */
        if (dump) {
            char path[512];
            snprintf(path, sizeof path, "%s/track_%d.wav", dump, t);
            FILE *f = fopen(path, "wb");
            if (f) {
                uint32_t bytes = (uint32_t)(tracks[t].frame_count * 2);
                uint8_t h[44] = {'R','I','F','F',0,0,0,0,'W','A','V','E','f','m','t',' ',16,0,0,0,1,0,1,0,
                                 0x44,0xac,0,0,0x88,0x58,1,0,2,0,16,0,'d','a','t','a'};
                uint32_t riff = bytes + 36;
                memcpy(h + 4, &riff, 4);
                memcpy(h + 40, &bytes, 4);
                fwrite(h, 1, 44, f);
                fwrite(track_data[t], 2, tracks[t].frame_count, f);
                fclose(f);
            }
        }
        /* 32 bars at the fastest tempo is about 52 s */
        if (seconds < 45.0) {
            snprintf(error, len, "music track %d is only %.1f s long", t, seconds);
            return false;
        }
        /* every track sits in the same loudness band (the old 8-bar loops
         * measured -23.5 .. -19.3 dBFS) */
        if (rms_db < -27.0 || rms_db > -17.0) {
            snprintf(error, len, "music track %d loudness %.1f dBFS is out of band", t, rms_db);
            return false;
        }
    }
    /* the worker thread bakes exactly what the synchronous path does */
    int16_t *sync_data = track_data[1];
    size_t sync_frames = tracks[1].frame_count;
    track_data[1] = NULL;
    bake_start(1);
    bake_collect(true);
    bool same = track_data[1] && tracks[1].frame_count == sync_frames &&
                memcmp(track_data[1], sync_data, sync_frames * sizeof *sync_data) == 0;
    if (track_data[1]) free(track_data[1]);
    track_data[1] = sync_data;
    tracks[1].frames = sync_data;
    tracks[1].frame_count = sync_frames;
    if (!same) {
        snprintf(error, len, "music baked on the worker thread differs");
        return false;
    }
    return true;
}
