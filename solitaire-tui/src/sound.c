/* sound.c - semantic cues over kilix_game_audio. Missing files or no audio
 * device leave the game silent and fully playable. */
#include "app.h"
#include "gfx.h"

#include "kilix_game_audio.h"

#include <string.h>

#define CUE(id, var, file) {(uint32_t)(id), (var), (file), 1.0f, 1.0f, false}

static const kilix_game_audio_cue_spec CUES[] = {
    CUE(SND_PLACE, 0u, "sfx/place1.wav"),
    CUE(SND_PLACE, 1u, "sfx/place2.wav"),
    CUE(SND_PLACE, 2u, "sfx/place3.wav"),
    CUE(SND_PICK, 0u, "sfx/pick.wav"),
    CUE(SND_FLIP, 0u, "sfx/flip.wav"),
    CUE(SND_SHUFFLE, 0u, "sfx/shuffle.wav"),
    CUE(SND_TICK, 0u, "sfx/tick.wav"),
    CUE(SND_HOME, 0u, "sfx/home.wav"),
    CUE(SND_INVALID, 0u, "sfx/invalid.wav"),
    CUE(SND_CLICK, 0u, "sfx/click.wav"),
    CUE(SND_HINT, 0u, "sfx/hint.wav"),
    CUE(SND_UNDO, 0u, "sfx/undo.wav"),
    CUE(SND_STUCK, 0u, "sfx/stuck.wav"),
    CUE(SND_WIN, 0u, "sfx/win.wav"),
    CUE(SND_START, 0u, "sfx/start.wav"),
};

static kilix_game_audio audio;
static bool ready;
static int volume = 7;
static float tick_gap;

bool sound_init(bool offline)
{
    kilix_game_audio_options o;
    char error[256];
    kilix_game_audio_options_init(&o);
    o.cue_count = SND_COUNT;
    o.random_seed = 0x50717a1eu;
    o.data.local_root = asset_root();
    o.cues = CUES;
    o.cue_spec_count = sizeof CUES / sizeof CUES[0];
    o.start_mixer = !offline;
    o.require_mixer = false;
    ready = kilix_game_audio_init(&audio, &o, error, sizeof error);
    if (ready) sound_set_volume(volume);
    return ready;
}

void sound_shutdown(void)
{
    if (ready) kilix_game_audio_shutdown(&audio);
    ready = false;
}

int sound_loaded(void) { return ready ? (int)audio.loaded_variants : 0; }
int sound_expected(void) { return (int)(sizeof CUES / sizeof CUES[0]); }

void sound_set_volume(int v)
{
    volume = v < 0 ? 0 : v > 10 ? 10 : v;
    if (ready) {
        float g = volume / 10.0f;
        kilix_game_audio_set_bus(&audio, KILIX_GAME_AUDIO_BUS_MASTER, g * g);
    }
}

void sound_update(float dt)
{
    if (tick_gap > 0) tick_gap -= dt;
    if (ready) kilix_game_audio_update(&audio, dt);
}

static int requests;
int sound_requests(void) { return requests; }

void sound_play(Sound s, float gain, float pitch)
{
    requests++;
    if (!ready || volume == 0) return;
    if (s == SND_TICK) {                 /* deals tick fast: thin them out */
        if (tick_gap > 0) return;
        tick_gap = 0.035f;
    }
    (void)kilix_game_audio_play(&audio, (uint32_t)s,
                                s == SND_CLICK ? KILIX_GAME_AUDIO_BUS_UI : KILIX_GAME_AUDIO_BUS_SFX,
                                gain, pitch);
}
