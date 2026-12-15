# Tests

Kilix Rancher's tests are built into the game binary and driven by `make test`:

| Command | What it checks |
|---|---|
| `./kilix-rancher --validate-assets` | Checks image dimensions, all 18 rival plates, six distinct grounded or leaping poses per rival, and the 29 sound effects |
| `python3 tests/test_rival_strip.py` | Supplies a valid strip and rejects missing, blank, duplicate, misaligned and clipped poses in an isolated asset directory |
| `./kilix-rancher --selftest [seed] [weeks]` | 182 deterministic rule checks in 14 sections (below), then a long scripted run of `weeks` weeks checking state invariants every week |
| `./kilix-rancher --render-test [dir] [seed]` | Renders 50 headless snapshots of the screens, drills, rival rest, close-range lunge and simultaneous attacks at 960×540, 640×360 and 1440×900, and fails if a frame cannot be staged or written; it prints the frame CPU time (mean, min, max; thread CPU time, so it is little affected by machine load) |
| `make test-cli` | Malformed seeds, week counts and unknown flags exit with status 2; valid ones are accepted |
| `make test-mouse` (`tests/pty_mouse_check.py`) | Live mouse: starts the game on a pseudo-terminal and sends real SGR pixel mouse reports. A hover and click on NEW RANCH opens naming, a click on the DRILLS row opens drills, a right-click goes back, a click on CATNAP passes a week; then `q` quits with status 0, the terminal is restored and the save exists. Click targets come from the game's own `KILIX_RANCHER_TRACE` log |

The selftest sections, in `src/selftest.c`:

- **determinism**: identical seeds reproduce identical growth, battles and
  happenings.
- **calendar**: season and year boundaries, and cup weeks.
- **flow**: naming and difficulty choice, difficulty rent and hunger, catnap
  gating, care items and the field guide.
- **leagues**: unlock order, free back-out from the ready card, promotion
  after beating all three rivals, half-purse rematches.
- **battle mechanics**: range bands, dodges, parries, late guards, counters
  that break a wind-up, power-ups, drains, sulk rates by bond, and timeouts;
  a parry and a broken wind-up each play their own cue.
- **AI**:
  - A strong Kilix beats all 18 rivals.
  - A fresh kit loses to the Crown warden.
  - Kiters hold a longer range than brawlers.
  - AI battles are deterministic.
  - Difficulty scaling works.
- **cups**: entry week, three bouts with no healing between them, trophy and
  purse; the cup fanfare plays for a sweep and not for a loss.
- **life**: stages, lifespan care, then the retirement chain: hall entry,
  legacy naming and a second-generation heir with 15% inheritance; joining
  the Hall plays its chime. Also hall
  ordering and capacity, and hall and settings round-trips.
- **happenings**: spacing, eligibility and choices.
- **drills**: mastery levels, skill versus sloppy play, inspired moves, and
  the pause and abandon paths.
- **economy**: rent, vault, hunger, dojo, forfeit, eviction to the hall, and
  rent after the championship.
- **saves**: round-trips of the current version, corrupt-file rejection,
  migration from v2 and v3, the failed-save warning, and deletion. Every save
  goes to a private temporary directory, never the player's data.
- **menus**: pause items, quit confirmation, settings, the pause that freezes
  the battle clock, help over a battle, mouse hover and click, and locked
  arena rows.
- **demo**: the idle attract match starts, ends by itself, leaves no trace in
  the save, makes no sound and stops on any key.

Run everything:

```sh
make test
```
