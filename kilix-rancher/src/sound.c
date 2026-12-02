#include "kilix.h"
#include "kilix_game_audio.h"

/* The 23 bundled variations across the six cues. Every cue is optional: with
 * assets missing or no usable mixer the game stays fully playable, silent.
 * Variant selection (random, no immediate repeat) comes from the shared cue
 * bank. */
#define SFX(id, variant, file) {(uint32_t)(id), (variant), (file), \
                                1.0f, 1.0f, false}

static const kilix_game_audio_cue_spec SFX_SPECS[] = {
    SFX(SFX_MOVE, 0u, "sfx/move.wav"),
    SFX(SFX_MOVE, 1u, "sfx/move_v02.wav"),
    SFX(SFX_MOVE, 2u, "sfx/move_v03.wav"),
    SFX(SFX_MOVE, 3u, "sfx/move_v04.wav"),
    SFX(SFX_CONFIRM, 0u, "sfx/confirm.wav"),
    SFX(SFX_CONFIRM, 1u, "sfx/confirm_v02.wav"),
    SFX(SFX_CONFIRM, 2u, "sfx/confirm_v03.wav"),
    SFX(SFX_TRAIN, 0u, "sfx/train.wav"),
    SFX(SFX_TRAIN, 1u, "sfx/train_v02.wav"),
    SFX(SFX_TRAIN, 2u, "sfx/train_v03.wav"),
    SFX(SFX_TRAIN, 3u, "sfx/train_v04.wav"),
    SFX(SFX_HIT, 0u, "sfx/hit.wav"),
    SFX(SFX_HIT, 1u, "sfx/hit_v02.wav"),
    SFX(SFX_HIT, 2u, "sfx/hit_v03.wav"),
    SFX(SFX_HIT, 3u, "sfx/hit_v04.wav"),
    SFX(SFX_HIT, 4u, "sfx/hit_v05.wav"),
    SFX(SFX_HIT, 5u, "sfx/hit_v06.wav"),
    SFX(SFX_WIN, 0u, "sfx/win.wav"),
    SFX(SFX_WIN, 1u, "sfx/win_v02.wav"),
    SFX(SFX_WIN, 2u, "sfx/win_v03.wav"),
    SFX(SFX_LOSE, 0u, "sfx/lose.wav"),
    SFX(SFX_LOSE, 1u, "sfx/lose_v02.wav"),
    SFX(SFX_LOSE, 2u, "sfx/lose_v03.wav"),
};

static kilix_game_audio audio;
static bool audio_ready;
static bool audio_inited;
static float master_gain = 0.8f;
static unsigned pitch_state = 0x2545f491u;

void sound_set_volume(int volume)
{
    master_gain = (float)clampi(volume, 0, 10) / 10.0f;
}

bool sound_init(void)
{
    kilix_game_audio_options options;
    char error[256];

    if (G.headless) return false;
    kilix_game_audio_options_init(&options);
    options.cue_count = SFX_COUNT;
    options.random_seed = 0x4b17c4e5u;
    /* asset_paths_init already located the asset root; resolve cue paths
     * beneath it rather than re-deriving roots here. */
    options.data.local_root = asset_path("");
    options.cues = SFX_SPECS;
    options.cue_spec_count = sizeof SFX_SPECS / sizeof SFX_SPECS[0];
    if (!kilix_game_audio_init(&audio, &options, error, sizeof error))
        return false;
    audio_inited = true;
    audio_ready = kilix_game_audio_is_running(&audio);
    sound_set_volume(G.sound_on ? G.settings.volume : 0);
    return audio_ready;
}

void sound_play(SoundId id)
{
    if (!audio_ready || G.headless || !G.sound_on || master_gain <= 0.0f ||
        (int)id < 0 || id >= SFX_COUNT)
        return;
    /* A little pitch spread keeps repeated cues (menu ticks, hits) lively;
     * it never touches the rules' RNG. */
    pitch_state ^= pitch_state << 13;
    pitch_state ^= pitch_state >> 17;
    pitch_state ^= pitch_state << 5;
    float spread = id == SFX_HIT ? 0.12f : id == SFX_MOVE ? 0.05f : 0.0f;
    float pitch = 1.0f + spread * ((float)(pitch_state & 1023u) / 511.5f - 1.0f);
    (void)kilix_game_audio_play(&audio, (uint32_t)id, KILIX_GAME_AUDIO_BUS_SFX,
                                master_gain, pitch);
}

void sound_shutdown(void)
{
    if (!audio_inited)
        return;
    audio_inited = audio_ready = false;
    kilix_game_audio_shutdown(&audio);
}
