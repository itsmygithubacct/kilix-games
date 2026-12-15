# Recognizing Ctrl+C in raw mode

Implemented in the pinned `kitty-terminal-session` library. The terminal
runs in raw mode during play, so the game receives Ctrl+C as a key event.

Call `kittyts_is_interrupt(&event.data.key)` after checking that the
event is a key. It recognizes a bare ETX byte and Ctrl+C reported through
the logical, shifted or base-layout key. On a Cyrillic keyboard, for example,
the logical key can be U+0441 while the base-layout key is `c`. Releases
are ignored. The game still owns saving, shutdown and terminal restoration.

Bashed Earth uses the helper in `src/term.c` to ignore the shortcut during
play and in menus. It tests the mapping with
`--menu-test`. The library tests also cover repeats, missing events and
other Ctrl combinations.
