#include "survey.h"
#include "pcm_mixer.h"
#include <stdlib.h>
static pcmmix mixer;
static int16_t clips[CUE_COUNT][CUE_MAX];
static int lengths[CUE_COUNT];
static bool live;
/* The settings slider has five steps (0-4); the cues are levelled for the
 * default step 2. Steps scale the gain linearly, so 100% is +6 dB, which
 * the mixer's soft clip keeps clean. */
float volume_gain(int volume) {
    return volume < 0 ? 0 : volume > 4 ? 2.f : volume * .5f;
}
void audio_init(void) {
    if (getenv("KILIX_MINESWEEPER_SILENT"))
        return;
    pcmmix_options opt;
    pcmmix_options_init(&opt);
    opt.sample_rate = CUE_RATE;
    live = pcmmix_start(&mixer, &opt);
    for (int k = 0; k < CUE_COUNT; k++)
        lengths[k] = cue_render(k + 1, clips[k], CUE_MAX);
}
void audio_play(int cue, int volume) {
    if (!live || !volume || cue < 1 || cue > CUE_COUNT)
        return;
    pcmmix_sample sample = {clips[cue - 1], (size_t)lengths[cue - 1]};
    pcmmix_play(&mixer, &sample, volume_gain(volume), 1);
}
void audio_close(void) {
    if (live)
        pcmmix_stop(&mixer);
}
