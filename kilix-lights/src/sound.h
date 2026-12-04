/* sound.h - failure-safe cue and music playback on kilix_game_audio buses.
 *
 * Effects play on the SFX/UI buses and the room music loops on the MUSIC bus, all
 * under MASTER. Missing audio never stops the game: every call is a no-op
 * when no sink could be opened. KILIX_LIGHTS_AUDIO=off (or
 * KILIX_LIGHTS_NO_AUDIO=1) keeps the mixer from starting at all.
 */
#ifndef KILIX_LIGHTS_SOUND_H
#define KILIX_LIGHTS_SOUND_H

#include <stdbool.h>
#include <stddef.h>
#include <stdint.h>

typedef enum SoundCue {
    CUE_SWITCH = 0,
    CUE_UI_MOVE,
    CUE_UI_SELECT,
    CUE_UI_BACK,
    CUE_DENY,
    CUE_HINT,
    CUE_STAR,
    CUE_SPARK,
    CUE_UNLOCK,
    CUE_SOLVE,
    CUE_MUSIC,              /* workshop loop; also the title and menus */
    CUE_MUSIC_GREENHOUSE,
    CUE_MUSIC_OBSERVATORY,
    CUE_MUSIC_THEATRE,
    CUE_MUSIC_POWER,
    CUE_COUNT
} SoundCue;

/* Music rooms, in Backdrop order (title first, then the five rooms). */
enum { SOUND_MUSIC_ROOMS = 6 };

bool sound_init(const char *argv0, bool offline);
void sound_shutdown(void);

/* pan: -1 left .. 1 right. */
void sound_play(SoundCue cue, float gain, float pitch, float pan);
void sound_play_switch(bool ended_on);
void sound_music(bool playing);
/* Select the loop for a room (0 = title/menus, 1..5 = the rooms in Backdrop
 * order); out-of-range values mean the title. pcm-mixer crossfades on a
 * change and keeps a shared loop running across rooms that share it. */
void sound_music_room(int room);
int sound_music_room_current(void);
SoundCue sound_music_cue_for_room(int room);
void sound_update(double seconds);

/* Volumes are 0..10 steps; mute silences everything without losing them. */
void sound_set_volumes(int master, int sfx, int music);
void sound_set_enabled(bool enabled);
bool sound_is_enabled(void);
bool sound_available(void);

bool sound_validate(const char *argv0, bool verbose);

/* Test hooks. */
void sound_reset_trace(void);
uint64_t sound_trace_count(void);              /* switch cues requested */
uint64_t sound_trace_cue(SoundCue cue);        /* any cue requested */
bool sound_mix_offline(int16_t *dst, size_t frames);
bool sound_music_playing(SoundCue cue);           /* loop now playing */
bool sound_asset_loaded(void);
bool sound_mixer_running(void);

#endif
