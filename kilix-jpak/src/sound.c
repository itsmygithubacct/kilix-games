/* Deterministic procedural audio: every effect and every music loop is
 * synthesized at start-up (music lazily, on first use).  There are no sound
 * files to install. */
#include "kilix_jpak.h"
#include "pcmmix_bank.h"

#include <math.h>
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

/* ------------------------------------------------------------ music */

typedef struct {
    float bpm;
    int root;               /* MIDI note */
    int scale[7];
    int chords[4];          /* scale degrees */
    int lead_wave, bass_wave;
    float swing;
    uint32_t seed;
    bool drums;
} Song;

static const Song SONGS[TRACKS] = {
    /* title: warm minor, laid back */
    {100, 57, {0, 2, 3, 5, 7, 8, 10}, {0, 5, 2, 6}, 1, 1, 0, 11, true},
    /* rust docks: driving */
    {124, 57, {0, 2, 3, 5, 7, 8, 10}, {0, 0, 5, 6}, 2, 4, 0, 23, true},
    /* glow mines: mysterious phrygian */
    {96, 52, {0, 1, 3, 5, 7, 8, 10}, {0, 1, 0, 6}, 1, 1, .1f, 37, true},
    /* hydro gardens: bright lydian */
    {112, 62, {0, 2, 4, 6, 7, 9, 11}, {0, 1, 4, 0}, 1, 1, .12f, 41, true},
    /* star core: tense */
    {134, 54, {0, 2, 3, 5, 7, 8, 11}, {0, 5, 3, 4}, 2, 4, 0, 53, true},
    /* boss */
    {148, 49, {0, 1, 3, 5, 7, 8, 10}, {0, 6, 5, 1}, 4, 2, 0, 67, true},
    /* victory: major */
    {118, 60, {0, 2, 4, 5, 7, 9, 11}, {0, 4, 5, 3}, 1, 1, 0, 71, true},
};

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

static void add_drum(float *buf, size_t count, size_t start, int kind, float amp)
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
            low += .5f * (noise_sample() - low);
            phase += TAU * 190 / SAMPLE_RATE;
            v = (low * .8f + sinf(phase) * .3f) * expf(-t * 22);
        } else {                  /* hat */
            float n = noise_sample();
            v = (n - low) * expf(-t * 90);
            low = n;
        }
        buf[start + i] += v * amp;
    }
}

static uint32_t song_rng;
static int song_rand(int n)
{
    song_rng ^= song_rng << 13; song_rng ^= song_rng >> 17; song_rng ^= song_rng << 5;
    return (int)((song_rng >> 8) % (uint32_t)n);
}

static void bake_track(int t)
{
    if (track_data[t]) return;
    const Song *s = &SONGS[t];
    float beat = 60.0f / s->bpm;
    float sixteenth = beat / 4;
    int bars = 8;
    size_t count = (size_t)(bars * 4 * beat * SAMPLE_RATE);
    float *buf = calloc(count, sizeof *buf);
    if (!buf) return;
    song_rng = s->seed * 2654435761u + 1u;
    noise_state = s->seed * 7919u + 3u;
    int motif[16];
    for (int i = 0; i < 16; i++) motif[i] = song_rand(5) - 1;
    for (int bar = 0; bar < bars; bar++) {
        int chord = s->chords[(bar / 2) % 4];
        for (int step = 0; step < 16; step++) {
            float sw = (step & 1) ? s->swing * sixteenth : 0;
            size_t at = (size_t)(((bar * 16 + step) * sixteenth + sw) * SAMPLE_RATE);
            /* bass on eighths */
            if ((step & 1) == 0) {
                int deg = chord + ((step % 8) == 6 ? 4 : 0);
                add_note(buf, count, at, sixteenth * 1.8f,
                         midi_hz((float)degree_note(s, deg) - 24), .30f, s->bass_wave, .005f, .12f);
            }
            /* arpeggio on sixteenths, chord tones climbing */
            static const int arp[4] = {0, 2, 4, 7};
            int adeg = chord + arp[(step + bar) % 4];
            add_note(buf, count, at, sixteenth * .9f,
                     midi_hz((float)degree_note(s, adeg)), .07f, 1, .003f, .05f);
            /* lead: a motif that answers itself every other bar */
            if (step % 4 == 0 || (step % 4 == 3 && song_rand(3) == 0)) {
                int m = motif[(step + (bar & 1) * 5) % 16];
                if (m >= 0 && !(bar % 4 == 3 && step > 8)) {
                    int ldeg = chord + m * 2 + 7;
                    float len = sixteenth * (step % 8 == 0 ? 3.5f : 1.6f);
                    add_note(buf, count, at, len, midi_hz((float)degree_note(s, ldeg)),
                             .11f, s->lead_wave, .01f, len * .6f);
                }
            }
            if (s->drums) {
                if (step % 8 == 0 || (t == 5 && step % 4 == 0)) add_drum(buf, count, at, 0, .55f);
                if (step % 8 == 4) add_drum(buf, count, at, 1, .32f);
                if (step % 2 == 0) add_drum(buf, count, at, 2, .08f);
            }
        }
    }
    /* soft wrap so the loop seam does not click */
    size_t fade = SAMPLE_RATE / 50;
    for (size_t i = 0; i < fade && i < count; i++) {
        float k = (float)i / (float)fade;
        buf[i] *= k;
        buf[count - 1 - i] *= k;
    }
    track_data[t] = to_pcm(buf, count, .55f, false);
    free(buf);
    if (track_data[t]) {
        tracks[t].frames = track_data[t];
        tracks[t].frame_count = count;
    }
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
        pcmmix_music_stop(&mixer, .6f);
        return;
    }
    bake_track(track);
    if (!track_data[track]) return;
    pcmmix_music_play(&mixer, &tracks[track], .42f * master, true);
}

void sound_tick(float dt)
{
    (void)dt;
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
    }
    return true;
}
