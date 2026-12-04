# SDK proposal: `kittyts_is_interrupt()`

Status: proposed, not in the SDK. Bashed Earth keeps a local copy
(`is_interrupt()` in `src/term.c`) until the SDK has it.

## Problem

A game on kitty-terminal-session runs the terminal raw, so Ctrl+C is not a
signal. It arrives as a key, in one of three forms:

1. a kitty keyboard event with the Ctrl modifier and the key `c` (or `C`
   when the terminal reports the shifted spelling);
2. the same event on a non-Latin layout, where `key` is the layout's letter
   (for example Cyrillic U+0441) and the PC-101 position `c` is only in
   `base_layout_key`;
3. on a terminal without the kitty keyboard protocol, the bare ETX byte,
   decoded as key 3 with no modifiers.

Each game recognises these itself, and the copies drift. In the kilix-games
collection at 0.2.4, kilix-lander, joustix, kitty-brokeout and kilix-jpak each
carry the same few lines (matching through `kittykb_event_matches_key`, so the
base-layout key counts), tictactoe-gfx checks the two forms separately, and
bashed-earth compared `key` with `c`/`C` only (fixed now), so on a Cyrillic or
Greek layout Ctrl+C quit the other games but not this one.

## Proposal

In `kitty_terminal_session.h`:

```c
/* True for Ctrl+C in any form a raw terminal delivers it: a kitty key event
 * with Ctrl and the key c (logical, shifted or base-layout spelling), or the
 * legacy ETX byte (key 3). Release events return false, so a game that
 * quits on press does not see a second interrupt on release. */
bool kittyts_is_interrupt(const kittykb_event *event);
```

Implementation (the body Bashed Earth uses, plus the release check):

```c
bool kittyts_is_interrupt(const kittykb_event *event)
{
    if (event == NULL || event->action == KITTYKB_ACTION_RELEASE) return false;
    if (event->key == 3u) return true;
    if ((event->modifiers & KITTYKB_MOD_CTRL) == 0u) return false;
    return kittykb_event_matches_key(event, 'c') ||
           kittykb_event_matches_key(event, 'C');
}
```

It belongs in kitty-terminal-session rather than kitty-keyboard because the
ETX form depends on the session having put the terminal in raw mode.

## Tests for the SDK

- Ctrl+`c`, Ctrl+`C`, key 3: true.
- Ctrl + U+0441 with `base_layout_key` `c`: true.
- Plain `c`, Ctrl+`x`, Ctrl + U+0441 without a base-layout key: false.
- A release event of Ctrl+`c`: false.

Bashed Earth's `--menu-test` already checks the first three groups against its
local copy (`term_interrupt_check()`).

## Adoption

Once the SDK pin has it, each game replaces its local helper with the SDK
call; Bashed Earth deletes `is_interrupt()` and `term_interrupt_check()` and
keeps the menu-test cases pointed at `kittyts_is_interrupt()`.
