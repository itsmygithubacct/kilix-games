/* sound.c - cue table, buses and graceful fallback. Contract: src/sound.h. */
#include "sound.h"

#include "paths.h"

#include "kilix_game_audio.h"

#include <limits.h>
#include <stdio.h>
#include <stdlib.h>
#include <string.h>
#include <strings.h>

#ifndef PATH_MAX
#define PATH_MAX 4096
#endif


static const kilix_game_audio_cue_spec cue_specs[] = {
    {CUE_SWITCH, 0u, "sfx/light-switch.wav", 1.0f, 1.0f, true},
    {CUE_UI_MOVE, 0u, "sfx/ui-move.wav", 1.0f, 1.0f, false},
    {CUE_UI_SELECT, 0u, "sfx/ui-select.wav", 1.0f, 1.0f, false},
    {CUE_UI_BACK, 0u, "sfx/ui-back.wav", 1.0f, 1.0f, false},
    {CUE_DENY, 0u, "sfx/deny.wav", 1.0f, 1.0f, false},
    {CUE_HINT, 0u, "sfx/hint.wav", 1.0f, 1.0f, false},
    {CUE_STAR, 0u, "sfx/star.wav", 1.0f, 1.0f, false},
    {CUE_SPARK, 0u, "sfx/spark.wav", 1.0f, 1.0f, false},
    {CUE_UNLOCK, 0u, "sfx/unlock.wav", 1.0f, 1.0f, false},
    {CUE_SOLVE, 0u, "sfx/solve.wav", 1.0f, 1.0f, false},
    {CUE_MUSIC, 0u, "music/workshop-loop.wav", 1.0f, 1.0f, false},
    {CUE_MUSIC_GREENHOUSE, 0u, "music/greenhouse-loop.wav", 1.0f, 1.0f, false},
    {CUE_MUSIC_OBSERVATORY, 0u, "music/observatory-loop.wav", 1.0f, 1.0f, false},
    {CUE_MUSIC_THEATRE, 0u, "music/theatre-loop.wav", 1.0f, 1.0f, false},
    {CUE_MUSIC_POWER, 0u, "music/power-station-loop.wav", 1.0f, 1.0f, false},
};

/* Scene IDs are room + 1 (scene 0 would collide with "none"). The title and
 * the workshop share one loop, so moving between them never restarts it. */
static const SoundCue room_cues[SOUND_MUSIC_ROOMS] = {
    CUE_MUSIC, CUE_MUSIC, CUE_MUSIC_GREENHOUSE, CUE_MUSIC_OBSERVATORY,
    CUE_MUSIC_THEATRE, CUE_MUSIC_POWER,
};

static const kilix_game_music_scene_spec scenes[SOUND_MUSIC_ROOMS] = {
    {1u, CUE_MUSIC, 0u, 0.55f, true},
    {2u, CUE_MUSIC, 0u, 0.55f, true},
    {3u, CUE_MUSIC_GREENHOUSE, 0u, 0.55f, true},
    {4u, CUE_MUSIC_OBSERVATORY, 0u, 0.55f, true},
    {5u, CUE_MUSIC_THEATRE, 0u, 0.55f, true},
    {6u, CUE_MUSIC_POWER, 0u, 0.55f, true},
};

static kilix_game_audio audio;
static char root[PATH_MAX];
static bool logical_enabled = true;
static bool hard_disabled;
static bool offline_mode;
static bool music_wanted;
static int music_room;
static float volume_master = 0.8f;
static float volume_sfx = 0.8f;
static float volume_music = 0.5f;
static uint64_t trace_switch;
static uint64_t trace[CUE_COUNT];

static bool env_disables_audio(void)
{
    const char *value = getenv("KILIX_LIGHTS_AUDIO");
    const char *no_audio = getenv("KILIX_LIGHTS_NO_AUDIO");
    bool audio_off = value != NULL &&
        (strcmp(value, "0") == 0 || strcasecmp(value, "off") == 0 ||
         strcasecmp(value, "false") == 0 || strcasecmp(value, "no") == 0);
    bool explicit_no = no_audio != NULL && no_audio[0] != '\0' &&
        strcmp(no_audio, "0") != 0 && strcasecmp(no_audio, "off") != 0 &&
        strcasecmp(no_audio, "false") != 0;
    return audio_off || explicit_no;
}

static void apply_buses(void)
{
    float master = logical_enabled ? volume_master : 0.0f;
    if (!kilix_game_audio_is_ready(&audio)) return;
    kilix_game_audio_set_bus(&audio, KILIX_GAME_AUDIO_BUS_MASTER, master);
    kilix_game_audio_set_bus(&audio, KILIX_GAME_AUDIO_BUS_SFX, volume_sfx);
    kilix_game_audio_set_bus(&audio, KILIX_GAME_AUDIO_BUS_UI, volume_sfx);
    kilix_game_audio_set_bus(&audio, KILIX_GAME_AUDIO_BUS_MUSIC, volume_music);
}

static bool start(kilix_game_audio *target, const char *argv0, bool offline,
                  bool start_mixer, char *error, size_t error_size)
{
    kilix_game_audio_options options;
    if (!paths_assets_root(argv0, root, sizeof root)) return false;
    kilix_game_audio_options_init(&options);
    options.cue_count = CUE_COUNT;
    options.random_seed = 0x11a675u;
    options.data.environment_variable = NULL;
    options.data.local_root = root;
    options.data.installed_root = NULL;
    options.cues = cue_specs;
    options.cue_spec_count = sizeof cue_specs / sizeof cue_specs[0];
    options.scenes = scenes;
    options.scene_count = sizeof scenes / sizeof scenes[0];
    options.mixer.offline = offline;
    options.mixer.latency_ms = 18;
    options.mixer.max_voices = 24;
    options.start_mixer = start_mixer;
    options.require_mixer = offline;
    memset(target, 0, sizeof *target);
    return kilix_game_audio_init(target, &options, error, error_size);
}

bool sound_init(const char *argv0, bool offline)
{
    char error[256];
    sound_shutdown();
    hard_disabled = !offline && env_disables_audio();
    if (hard_disabled) logical_enabled = false;
    if (!start(&audio, argv0, offline, !hard_disabled, error,
               sizeof error)) {
        if (offline) fprintf(stderr, "audio: %s\n", error);
        return false;
    }
    offline_mode = offline && audio.mixer_started;
    apply_buses();
    if (music_wanted) sound_music(true);
    if (hard_disabled) return true;
    return offline ? audio.mixer_started : true;
}

void sound_shutdown(void)
{
    kilix_game_audio_shutdown(&audio);
    memset(&audio, 0, sizeof audio);
    offline_mode = false;
    hard_disabled = false;
}

void sound_play(SoundCue cue, float gain, float pitch, float pan)
{
    kilix_game_audio_bus bus = KILIX_GAME_AUDIO_BUS_SFX;
    if ((int)cue < 0 || cue >= CUE_COUNT || cue >= CUE_MUSIC) return;
    trace[cue]++;
    if (cue == CUE_UI_MOVE || cue == CUE_UI_SELECT || cue == CUE_UI_BACK ||
        cue == CUE_DENY)
        bus = KILIX_GAME_AUDIO_BUS_UI;
    if (!logical_enabled || !kilix_game_audio_is_ready(&audio)) return;
    (void)kilix_game_audio_play_pan(&audio, cue, bus, gain, pitch, pan);
}

void sound_play_switch(bool ended_on)
{
    trace_switch++;
    sound_play(CUE_SWITCH, 0.78f, ended_on ? 1.04f : 0.94f, 0.0f);
}

void sound_music(bool playing)
{
    music_wanted = playing;
    if (!kilix_game_audio_is_ready(&audio)) return;
    if (playing) {
        uint32_t scene = (uint32_t)music_room + 1u;
        if (audio.current_scene != scene)
            (void)kilix_game_audio_set_scene(&audio, scene);
    } else {
        kilix_game_audio_stop_music(&audio, 0.8f);
    }
}

static int clamp_room(int room)
{
    return room < 0 || room >= SOUND_MUSIC_ROOMS ? 0 : room;
}

void sound_music_room(int room)
{
    music_room = clamp_room(room);
    if (music_wanted) sound_music(true);
}

int sound_music_room_current(void)
{
    return music_room;
}

SoundCue sound_music_cue_for_room(int room)
{
    return room_cues[clamp_room(room)];
}

bool sound_music_playing(SoundCue cue)
{
    const pcmmix_sample *sample;
    if (!kilix_game_audio_is_ready(&audio) || !audio.mixer_started)
        return false;
    sample = pcmmix_bank_sample_at(&audio.bank, cue, 0u);
    return sample != NULL && pcmmix_music_current(&audio.mixer) ==
                             sample->frames;
}

void sound_update(double seconds)
{
    kilix_game_audio_update(&audio, (float)seconds);
}

void sound_set_volumes(int master, int sfx, int music)
{
    volume_master = (float)(master < 0 ? 0 : (master > 10 ? 10 : master)) / 10.0f;
    volume_sfx = (float)(sfx < 0 ? 0 : (sfx > 10 ? 10 : sfx)) / 10.0f;
    volume_music = (float)(music < 0 ? 0 : (music > 10 ? 10 : music)) / 10.0f;
    apply_buses();
}

void sound_set_enabled(bool enabled)
{
    logical_enabled = enabled && !hard_disabled;
    apply_buses();
}

bool sound_is_enabled(void)
{
    return logical_enabled;
}

bool sound_available(void)
{
    return kilix_game_audio_is_ready(&audio) && audio.mixer_started &&
           !hard_disabled;
}

bool sound_validate(const char *argv0, bool verbose)
{
    static kilix_game_audio probe;   /* never the live mixer */
    char error[256] = "";
    bool ok = start(&probe, argv0, false, false, error, sizeof error) &&
              probe.loaded_cues == CUE_COUNT;
    if (verbose) {
        if (ok)
            printf("audio: %zu cues loaded from %s/{sfx,music}\n",
                   probe.loaded_cues, root);
        else
            fprintf(stderr, "audio: %s (%zu of %d cues)\n",
                    error[0] != '\0' ? error : "cue missing",
                    probe.loaded_cues, (int)CUE_COUNT);
    }
    kilix_game_audio_shutdown(&probe);
    memset(&probe, 0, sizeof probe);
    return ok;
}

void sound_reset_trace(void)
{
    trace_switch = 0u;
    memset(trace, 0, sizeof trace);
}

uint64_t sound_trace_count(void)
{
    return trace_switch;
}

uint64_t sound_trace_cue(SoundCue cue)
{
    return (int)cue >= 0 && cue < CUE_COUNT ? trace[cue] : 0u;
}

bool sound_mix_offline(int16_t *dst, size_t frames)
{
    if (dst == NULL || frames == 0) return false;
    if (!offline_mode || !audio.mixer_started) {
        memset(dst, 0, frames * sizeof *dst);
        return false;
    }
    pcmmix_mix_block(&audio.mixer, dst, frames);
    return true;
}

bool sound_asset_loaded(void)
{
    return kilix_game_audio_is_ready(&audio) && audio.loaded_cues > 0u;
}

bool sound_mixer_running(void)
{
    return kilix_game_audio_is_ready(&audio) && audio.mixer_started &&
           pcmmix_is_running(&audio.mixer);
}
