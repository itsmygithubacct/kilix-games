#!/bin/bash
# Stand-in for kilix-harness's launch.sh inside the PuzzLLM sandbox.
set -eu
here=$(dirname "$0")
state=/opt/puzzllm/kilix-harness-state
[[ $PWD = /kilix && $here = /opt/puzzllm/kilix-harness && $1 = --repl ]]
[[ $LUNA_CONFIG_FILE = $state/config.file && -s $LUNA_CONFIG_FILE ]]
[[ $LUNA_CONTEXT_FILE = $state/sessions/*.context && $LUNA_PROVIDER = codex ]]
[[ ${LUNA_MODEL:-} = "${PUZZLLM_HOSTED_MODEL:-}" ]]
[[ $(command -v codex) = $state/bin/codex ]]
codex login status
if [[ -e $here/memories ]]; then echo 'fake-kilix-harness: private checkout files are visible'; exit 1; fi
[[ $LUNA_MEMORIES_DIR = $state/memories && $LUNA_ARCHIVE_DIR = $state/archived_context && -d $TMPDIR ]]
if touch "$here/written" 2>/dev/null; then echo 'fake-kilix-harness: checkout is writable'; exit 1; fi
printf 'Hello, World!\n' > hello_world.txt
printf 'fake-kilix-harness: wrote the workspace file (%s)\n' "${2:-}${3:-}"
