#include "kilix.h"
#include "kilix_game_audio.h"

#include <string.h>

/* The 29 bundled variations across the ten cues. Every cue is optional: with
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
    /* Procedural event cues (tools/generate_cues.py). */
    SFX(SFX_PARRY, 0u, "sfx/parry.wav"),
    SFX(SFX_PARRY, 1u, "sfx/parry_v02.wav"),
    SFX(SFX_STAGGER, 0u, "sfx/stagger.wav"),
    SFX(SFX_STAGGER, 1u, "sfx/stagger_v02.wav"),
    SFX(SFX_CUP_WIN, 0u, "sfx/cup_win.wav"),
    SFX(SFX_HALL_ENTRY, 0u, "sfx/hall_entry.wav"),
};

#define SFX_SPEC_COUNT (sizeof SFX_SPECS / sizeof SFX_SPECS[0])

static uint32_t read_le(const unsigned char *p, int bytes)
{
    uint32_t v = 0;
    for (int i = bytes - 1; i >= 0; i--)
        v = (v << 8) | p[i];
    return v;
}

/* --validate-assets: every cue variation must exist as mono 44.1 kHz 16-bit
 * PCM WAV with some audio in it, and every cue needs at least one file. */
bool sound_validate_assets(char *error, size_t error_len)
{
    bool covered[SFX_COUNT] = {false};
    for (size_t i = 0; i < SFX_SPEC_COUNT; i++) {
        const char *rel = SFX_SPECS[i].relative_path;
        FILE *f = fopen(asset_path(rel), "rb");
        unsigned char h[44];
        bool ok = f && fread(h, 1, sizeof h, f) == sizeof h &&
                  !memcmp(h, "RIFF", 4) && !memcmp(h + 8, "WAVE", 4) &&
                  !memcmp(h + 12, "fmt ", 4) && read_le(h + 20, 2) == 1 &&
                  read_le(h + 22, 2) == 1 && read_le(h + 24, 4) == 44100 &&
                  read_le(h + 34, 2) == 16;
        if (ok) {
            /* Find the data chunk; it must hold at least 1000 samples and
             * fit inside the file (a truncated WAV fails). */
            long pos = 12, length = -1;
            if (fseek(f, 0, SEEK_END) == 0) length = ftell(f);
            ok = false;
            while (fseek(f, pos, SEEK_SET) == 0 && fread(h, 1, 8, f) == 8) {
                uint32_t size = read_le(h + 4, 4);
                if (!memcmp(h, "data", 4)) {
                    ok = size >= 2u * 1000u && pos + 8 + (long)size <= length;
                    break;
                }
                pos += 8 + (long)size + (long)(size & 1u);
            }
        }
        if (f) fclose(f);
        if (!ok) {
            snprintf(error, error_len, "sound %s is missing or not mono "
                     "44.1 kHz 16-bit PCM WAV", rel);
            return false;
        }
        covered[SFX_SPECS[i].cue] = true;
    }
    for (int i = 0; i < SFX_COUNT; i++)
        if (!covered[i]) {
            snprintf(error, error_len, "sound cue %d has no file", i);
            return false;
        }
    /* Finally load the whole bank the way the game does, without starting
     * an audio sink, and require every variation to decode. */
    kilix_game_audio_options options;
    kilix_game_audio bank;
    char why[256] = "";
    memset(&bank, 0, sizeof bank);
    kilix_game_audio_options_init(&options);
    options.cue_count = SFX_COUNT;
    options.data.local_root = asset_path("");
    options.cues = SFX_SPECS;
    options.cue_spec_count = SFX_SPEC_COUNT;
    options.start_mixer = false;
    options.require_mixer = false;
    bool loaded = kilix_game_audio_init(&bank, &options, why, sizeof why);
    size_t variants = loaded ? bank.loaded_variants : 0;
    if (loaded)
        kilix_game_audio_shutdown(&bank);
    if (!loaded || variants != SFX_SPEC_COUNT) {
        snprintf(error, error_len, "sound bank loaded %zu of %zu variations%s%s",
                 variants, (size_t)SFX_SPEC_COUNT, why[0] ? ": " : "", why);
        return false;
    }
    return true;
}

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
    options.cue_spec_count = SFX_SPEC_COUNT;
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
