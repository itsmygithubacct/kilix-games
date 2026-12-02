# Kilix integration

The Kilix catalog launches Joustix with `kilix games play joustix`. Its build entry runs `make -C joustix all` from the monorepo root and its executable is `joustix/joustix`. Managed installations use the source revision selected by the catalog.

To try a worktree before a catalog release, build from the root and run `./joustix/joustix` in a Kilix tab. For an installed build, `make -C joustix install PREFIX="$HOME/.local"` places the executable in bin and the assets in share/joustix/assets.

The terminal must forward Kitty graphics. The game requests held-key reporting and SGR mouse events, and leaves the terminal session through the SDK cleanup path.
