#ifndef PAD_H
#define PAD_H
#include "survey.h"
#include "kitty_input_posix.h"
void pad_bind(kittyin_action_map *map);
bool pad_event(App *a, kittyin_action_map *map, const kittyin_gamepad_event *event);
bool pad_repeat(App *a, kittyin_action_map *map, uint32_t ms);
#endif
