/* Drill mini-games: one per drill, picked by the drill's primary gift.
 * Mastery (drill_level) speeds each game up a little and pays a little more. */
#include "kilix.h"

#include <math.h>
#include <string.h>

MinigameType drill_minigame(int index)
{
    switch (DRILLS[clampi(index, 0, DRILL_COUNT - 1)].primary) {
    case STAT_POWER:     return MG_TIMING;
    case STAT_SPEED:     return MG_REACTION;
    case STAT_SKILL:     return MG_MEMORY;
    case STAT_INTELLECT: return MG_MASH;
    case STAT_DEFENSE:   return MG_HOLD;
    case STAT_LIFE:      return MG_RHYTHM;
    default:             return MG_TIMING;
    }
}

float triangle_wave(float t)
{
    float p = fmodf(t, 2.0f);
    return p < 1.0f ? p : 2.0f - p;
}

static float level_speed(const MinigameState *m)
{
    return 1.0f + 0.07f * (float)(clampi(m->level, 1, DRILL_MAX_LEVEL) - 1);
}

void mg_begin_round(MinigameState *m)
{
    m->clock = 0.0f;
    m->cue_live = false;
    m->showing = false;
    m->seq_pos = 0;
    switch (m->type) {
    case MG_TIMING:
        m->marker = 0.0f;
        m->marker_vel = (0.85f + 0.28f * (float)m->round) * level_speed(m);
        m->target = 0.5f;
        m->half = 0.12f;
        break;
    case MG_REACTION:
        m->cue_at = 0.8f + 0.5f * (float)((m->round * 7 + 3) % 5) / 4.0f;
        break;
    case MG_MEMORY:
        m->seq_len = clampi(3 + m->round + (m->level - 1) / 2, 1, 9);
        for (int i = 0; i < m->seq_len; i++)
            m->seq[i] = rng_range(0, 3);
        m->showing = true;
        break;
    default:
        break;
    }
}

void enter_drill(int index)
{
    MinigameState *m = &G.minigame;
    memset(m, 0, sizeof(*m));
    m->drill = index;
    m->type = drill_minigame(index);
    m->level = drill_level(index);
    m->phase = 0;
    switch (m->type) {
    case MG_TIMING:   m->rounds = 3; break;
    case MG_REACTION: m->rounds = 3; break;
    case MG_MEMORY:   m->rounds = 3; break;
    case MG_MASH:     m->rounds = 1; m->taps_target = 20 + (m->level - 1); break;
    case MG_HOLD:     m->rounds = 1; m->marker = 0.5f; m->target = 0.5f;
                      m->half = 0.15f; break;
    case MG_RHYTHM:   m->rounds = RHY_BEATS; break;
    default:          m->rounds = 1; break;
    }
    change_screen(SCREEN_DRILL);
    play_sound(SFX_CONFIRM);
}

static void mg_finish(MinigameState *m)
{
    m->quality = clampf(m->quality / (float)(m->rounds > 0 ? m->rounds : 1),
                        0.0f, 1.0f);
    m->phase = 2;
    m->clock = 0.0f;
    if (m->quality >= 0.82f)      copy_text(m->banner, sizeof(m->banner), "BRILLIANT!");
    else if (m->quality >= 0.55f) copy_text(m->banner, sizeof(m->banner), "GREAT WORK");
    else if (m->quality >= 0.30f) copy_text(m->banner, sizeof(m->banner), "NICE TRY");
    else                          copy_text(m->banner, sizeof(m->banner), "KEEP AT IT");
    play_sound(m->quality >= 0.55f ? SFX_WIN : SFX_MOVE);
}

static void note_streak(MinigameState *m, float q)
{
    if (q >= 0.6f) m->streak++;
    else m->streak = 0;
}

static void rhythm_advance(MinigameState *m, float q, const char *tag)
{
    m->quality += clampf(q, 0.0f, 1.0f);
    m->feedback = 0.30f;
    m->cue_live = false;
    note_streak(m, q);
    copy_text(m->banner, sizeof(m->banner), tag);
    play_sound(q >= 0.5f ? SFX_CONFIRM : SFX_MOVE);
    m->round++;
    if (m->round >= m->rounds)
        mg_finish(m);
}

static void mg_score_round(MinigameState *m, float q, const char *tag)
{
    m->quality += clampf(q, 0.0f, 1.0f);
    m->feedback = 0.6f;
    note_streak(m, q);
    copy_text(m->banner, sizeof(m->banner), tag);
    play_sound(q >= 0.6f ? SFX_CONFIRM : SFX_MOVE);
    m->round++;
    if (m->round >= m->rounds)
        mg_finish(m);
    else
        mg_begin_round(m);
}

static void mg_finish_mash_or_hold(MinigameState *m)
{
    if (m->type == MG_MASH)
        m->quality = clampf((float)m->taps /
                            (float)(m->taps_target > 0 ? m->taps_target : 1),
                            0.0f, 1.0f);
    mg_finish(m);
}

void minigame_tick(float dt)
{
    MinigameState *m = &G.minigame;
    m->clock += dt;
    if (m->feedback > 0.0f)
        m->feedback = clampf(m->feedback - dt, 0.0f, 1.0f);

    if (m->phase == 0) {
        if (m->clock >= 2.4f) {
            m->phase = 1;
            m->clock = 0.0f;
            mg_begin_round(m);
        }
        return;
    }
    if (m->phase != 1)
        return;

    switch (m->type) {
    case MG_TIMING:
        m->marker = triangle_wave(m->clock * m->marker_vel);
        if (m->clock > 6.0f)
            mg_score_round(m, 0.15f, "TOO SLOW");
        break;
    case MG_REACTION:
        if (m->clock >= m->cue_at)
            m->cue_live = true;
        if (m->clock >= m->cue_at + 1.4f / level_speed(m))
            mg_score_round(m, 0.1f, "TOO SLOW");
        break;
    case MG_MEMORY:
        if (m->showing) {
            int shown = (int)(m->clock / MEMO_SLOT);
            if (shown >= m->seq_len) {
                m->showing = false;
                m->clock = 0.0f;
                m->seq_pos = 0;
            }
        } else if (m->clock > 6.0f) {
            mg_score_round(m, (float)m->seq_pos / (float)m->seq_len, "TIME!");
        }
        break;
    case MG_MASH:
        if (m->clock >= 4.0f)
            mg_finish_mash_or_hold(m);
        break;
    case MG_HOLD: {
        float drift = sinf(m->clock * 1.7f) * 0.9f + sinf(m->clock * 0.55f) * 0.6f;
        m->marker = clampf(m->marker + drift * dt * 0.22f * level_speed(m),
                           0.0f, 1.0f);
        if (fabsf(m->marker - m->target) < m->half)
            m->quality += dt / 5.0f;
        if (m->clock >= 5.0f)
            mg_finish_mash_or_hold(m);
        break;
    }
    case MG_RHYTHM: {
        float beat = RHY_FIRST + (float)m->round * RHY_PERIOD;
        if (m->clock >= beat - RHY_WINDOW && m->clock <= beat + RHY_WINDOW)
            m->cue_live = true;
        else if (m->clock > beat + RHY_WINDOW)
            rhythm_advance(m, 0.0f, "MISS");
        break;
    }
    default:
        break;
    }
}

/* End a live drill early: the week is spent and the rounds played so far are
 * the result, so a weak session can never be discarded and replayed. */
static void abandon_live(MinigameState *m)
{
    if (m->type == MG_MASH)
        m->quality = (float)m->taps / (float)(m->taps_target > 0 ? m->taps_target : 1);
    else
        m->quality /= (float)(m->rounds > 0 ? m->rounds : 1);
    resolve_drill(m->drill, m->quality, false);
}

void minigame_key(int key)
{
    MinigameState *m = &G.minigame;
    if (key == KEY_ESC) {
        if (m->phase == 0) {
            change_screen(SCREEN_TRAINING);
            game_show_toast("Drill called off. No week was spent.");
        } else if (m->phase == 1) {
            game_open_pause();
        } else {
            resolve_drill(m->drill, m->quality, false);
        }
        return;
    }
    if (key == KEY_TAB) {             /* the pause menu's "End Drill Early" */
        if (m->phase == 1)
            abandon_live(m);
        return;
    }
    if (m->phase == 0)
        return;
    if (m->phase == 2) {
        if (is_enter_key(key) && m->clock > 0.25f)
            resolve_drill(m->drill, m->quality, false);
        return;
    }

    switch (m->type) {
    case MG_TIMING:
        if (is_confirm_key(key)) {
            float off = fabsf(m->marker - m->target);
            float q = clampf(1.0f - off / 0.42f, 0.0f, 1.0f);
            mg_score_round(m, q, off < m->half * 0.35f ? "PERFECT!" :
                                 off < m->half ? "GREAT" : "GOOD");
        }
        break;
    case MG_REACTION:
        if (is_confirm_key(key)) {
            if (!m->cue_live) {
                mg_score_round(m, 0.0f, "TOO EARLY");
            } else {
                float rt = m->clock - m->cue_at;
                mg_score_round(m, clampf(1.0f - rt / 0.55f, 0.0f, 1.0f),
                               rt < 0.25f ? "SHARP!" : "OK");
            }
        }
        break;
    case MG_MEMORY:
        if (!m->showing && key >= '1' && key <= '4') {
            int val = key - '1';
            if (val == m->seq[m->seq_pos]) {
                m->seq_pos++;
                m->feedback = 0.3f;
                play_sound(SFX_MOVE);
                if (m->seq_pos >= m->seq_len)
                    mg_score_round(m, 1.0f, "PERFECT!");
            } else {
                mg_score_round(m, (float)m->seq_pos / (float)m->seq_len, "MISSED");
            }
        }
        break;
    case MG_MASH:
        if (is_confirm_key(key) && !input_key_repeated()) {
            m->taps++;
            m->feedback = 0.12f;
        }
        break;
    case MG_HOLD:
        if (key == KEY_LEFT || lower_key(key) == 'a')
            m->marker = clampf(m->marker - 0.07f, 0.0f, 1.0f);
        else if (key == KEY_RIGHT || lower_key(key) == 'd')
            m->marker = clampf(m->marker + 0.07f, 0.0f, 1.0f);
        break;
    case MG_RHYTHM:
        if (is_confirm_key(key)) {
            float beat = RHY_FIRST + (float)m->round * RHY_PERIOD;
            float off = fabsf(m->clock - beat);
            if (off <= RHY_WINDOW)
                rhythm_advance(m, clampf(1.0f - off / RHY_WINDOW, 0.0f, 1.0f),
                               off < 0.10f ? "ON BEAT!" : "GOOD");
        }
        break;
    default:
        break;
    }
}
