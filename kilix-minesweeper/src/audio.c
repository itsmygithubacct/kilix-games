#include "survey.h"
#include "pcm_mixer.h"
#include <math.h>
#include <stdlib.h>
static pcmmix mixer;
static int16_t clips[4][11025];
static bool live;
void audio_init(void) {
    if (getenv("KILIX_MINESWEEPER_SILENT"))
        return;
    pcmmix_options opt;
    pcmmix_options_init(&opt);
    opt.sample_rate = 22050;
    live = pcmmix_start(&mixer, &opt);
    const double notes[] = {530, 840, 95, 620};
    for (int k = 0; k < 4; k++)
        for (int i = 0; i < 11025; i++) {
            double t = i / 22050., phase = 6.2831853 * t * notes[k];
            double tone = sin(phase) + .3 * sin(phase * 1.51);
            if (k == 3)
                tone += .65 * sin(phase * 1.25) + .5 * sin(phase * 1.5);
            clips[k][i] =
                (int16_t)(7500 * tone * fmin(1, t * 250) * exp(-t * (k < 2 ? 24 : 9)));
        }
}
void audio_play(int cue, int volume) {
    if (!live || !volume || cue < 1 || cue > 4)
        return;
    pcmmix_sample sample = {clips[cue - 1], 11025};
    pcmmix_play(&mixer, &sample, volume * .18f, 1);
}
void audio_close(void) {
    if (live)
        pcmmix_stop(&mixer);
}
