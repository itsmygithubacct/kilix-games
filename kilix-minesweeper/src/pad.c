#include "pad.h"
enum { LEFT, RIGHT, UP, DOWN, SELECT, MARK, BACK, PAUSE_GAME, COMMANDS };
void pad_bind(kittyin_action_map *map) {
    kittyin_action_map_init(map);
    kittyin_action_map_set_dead_zone(map, 16000);
    kittyin_action_map_set_repeat(map, 350, 110);
    for (int i = 0; i < 4; i++) {
        for (int base = 0; base <= 6; base += 6)
            kittyin_action_map_bind_gamepad_axis(map, i, KITTYIN_GAMEPAD_ANY, base + i / 2,
                                                 i % 2 ? 1 : -1);
    }
    const int buttons[] = {0, 2, 1, 7};
    for (int i = 0; i < 4; i++)
        kittyin_action_map_bind_gamepad_button(map, SELECT + i, KITTYIN_GAMEPAD_ANY,
                                               buttons[i]);
}
static bool actions(App *a, const kittyin_action_event *events, size_t count) {
    const uint32_t keys[] = {'h', 'l', 'k', 'j', ' ', 'f', 27, 'p'};
    bool changed = false;
    for (size_t i = 0; i < count; i++) {
        if (events[i].phase == KITTYIN_ACTION_RELEASE ||
            (events[i].phase == KITTYIN_ACTION_REPEAT && events[i].action >= SELECT))
            continue;
        key(a, keys[events[i].action]);
        changed = true;
    }
    return changed;
}
bool pad_event(App *a, kittyin_action_map *map, const kittyin_gamepad_event *event) {
    kittyin_action_event out[COMMANDS];
    size_t count = kittyin_action_map_gamepad(map, event, out, COMMANDS);
    return actions(a, out, count);
}
bool pad_repeat(App *a, kittyin_action_map *map, uint32_t ms) {
    kittyin_action_event out[COMMANDS];
    size_t count = kittyin_action_map_advance(map, ms, out, COMMANDS);
    return actions(a, out, count);
}
