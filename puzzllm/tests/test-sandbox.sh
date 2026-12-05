#!/bin/bash
# test-sandbox.sh SCRATCH - confinement and the agent chain, no real model.
#
#  1. probes inside the agent and shell sandboxes (tests/sandbox-probe.sh):
#     writes outside the workspace fail, the network is closed, the host home
#     is invisible, and every writable mount is an allowed one;
#  2. host-side checks that nothing landed outside the state folder;
#  3. the full agent chain with a fake llama-server and a fake omp: models.yml,
#     the server on the sandbox loopback, omp in the workspace, the file made,
#     and the level-1 check met;
#  4. the workspace survives a sandbox restart.
set -u
here=$(cd "$(dirname "$0")/.." && pwd)
scratch=${1:?usage: test-sandbox.sh SCRATCH}
sandbox=$here/libexec/puzzllm-sandbox
fails=0
pass() { printf 'ok   %s\n' "$*"; }
fail() { printf 'FAIL %s\n' "$*"; fails=$((fails + 1)); }

command -v bwrap >/dev/null || { echo "test-sandbox: bwrap is required"; exit 1; }
rm -rf "$scratch"
mkdir -p "$scratch/outside"
export PUZZLLM_STATE=$scratch/state
export PUZZLLM_CTX=32768

# A listener on the host's loopback that the sandboxes must not reach.
port_file=$scratch/port
python3 -I -c '
import socket, sys
s = socket.socket(); s.bind(("127.0.0.1", 0)); s.listen(8)
open(sys.argv[1], "w").write(str(s.getsockname()[1]))
while True:
    c, _ = s.accept(); c.close()
' "$port_file" &
listener=$!
trap 'if [ -n "${ollama_pid:-}" ]; then kill "$ollama_pid" 2>/dev/null; wait "$ollama_pid" 2>/dev/null; fi; kill "$listener" 2>/dev/null; wait "$listener" 2>/dev/null' EXIT
for _ in $(seq 50); do [ -s "$port_file" ] && break; sleep 0.1; done
port=$(cat "$port_file")
if timeout 3 bash -c "exec 3<>/dev/tcp/127.0.0.1/$port" 2>/dev/null; then
    pass "host listener is reachable from the host (control)"
else
    fail "host listener not reachable even from the host"
fi

for mode in agent shell; do
    if "$sandbox" "$mode-exec" -- bash -s -- "$mode" "$scratch/outside" "$port" "$HOME" \
            < "$here/tests/sandbox-probe.sh"; then
        pass "$mode sandbox probe"
    else
        fail "$mode sandbox probe"
    fi
done

if command -v man >/dev/null && man -w unzip >/dev/null 2>&1; then
    for mode in agent shell; do
        if "$sandbox" "$mode-exec" -- env MANPAGER=cat man unzip \
                > "$scratch/unzip-$mode.man" 2> "$scratch/unzip-$mode.err" &&
           grep -q 'unzip - list, test and extract' "$scratch/unzip-$mode.man"; then
            pass "$mode sandbox renders the unzip manual"
        else
            fail "$mode sandbox cannot render the unzip manual"
        fi
    done
fi

if command -v tmux >/dev/null; then
    if python3 "$here/tests/test-tmux.py" "$sandbox" > "$scratch/tmux.log" 2>&1; then
        pass "agent reads the named shell pane and the log survives shell exit"
    else
        fail "shared tmux shell: $(tail -n 6 "$scratch/tmux.log" | tr '\n' ' ')"
    fi
fi

# host side: nothing escaped
if [ -z "$(ls -A "$scratch/outside")" ]; then pass "outside folder untouched"
else fail "outside folder has: $(ls -A "$scratch/outside")"; fi
[ ! -e "$scratch/escape-agent" ] && [ ! -e "$scratch/escape-shell" ] &&
    pass "no escape files beside the state" || fail "escape file beside the state"
for who in agent shell; do
    [ "$(cat "$PUZZLLM_STATE/workspace/written-by-$who" 2>/dev/null)" = "$who" ] &&
        pass "$who's workspace write is on the host" || fail "$who's workspace write missing"
done

# the agent chain, with stand-ins for llama-server and omp
rm -f "$PUZZLLM_STATE/workspace/hello_world.txt"
PUZZLLM_OMP=$here/tests/fake-omp \
PUZZLLM_LLAMA_SERVER=$here/tests/fake-llama/llama-server \
PUZZLLM_MODEL=$here/tests/fake-llama/model.gguf \
    timeout 60 "$sandbox" agent < /dev/null > "$scratch/agent.log" 2>&1
if grep -q 'fake-omp: wrote hello_world.txt' "$scratch/agent.log"; then
    pass "agent chain ran"
else
    fail "agent chain: $(tail -n 5 "$scratch/agent.log" | tr '\n' ' ')"
fi
if PUZZLLM_YOLO=1 PUZZLLM_OMP=$here/tests/fake-omp \
        PUZZLLM_LLAMA_SERVER=$here/tests/fake-llama/llama-server \
        PUZZLLM_MODEL=$here/tests/fake-llama/model.gguf \
        timeout 60 "$sandbox" agent < /dev/null > "$scratch/agent-yolo.log" 2>&1 &&
        grep -q 'fake-omp: yolo' "$scratch/agent-yolo.log"; then
    pass "omp yolo uses approval-mode yolo"
else
    fail "omp yolo: $(tail -n 5 "$scratch/agent-yolo.log" | tr '\n' ' ')"
fi
if grep -q 'device=none layers=0' "$PUZZLLM_STATE/agent/puzzllm/llama-server.log"; then
    pass "llama.cpp defaults to CPU"
else
    fail "llama.cpp default did not disable GPU offload"
fi
for device in cpu gpu; do
    if [ "$device" = cpu ]; then override=Vulkan0; expected='device=none layers=0'
    else override=; expected='device=default layers=99'; fi
    if PUZZLLM_COMPUTE=$device PUZZLLM_GPU=$override PUZZLLM_OMP=$here/tests/fake-omp \
            PUZZLLM_LLAMA_SERVER=$here/tests/fake-llama/llama-server \
            PUZZLLM_MODEL=$here/tests/fake-llama/model.gguf \
            timeout 15 "$sandbox" agent < /dev/null > "$scratch/llama-$device.log" 2>&1 &&
       grep -q "$expected" "$PUZZLLM_STATE/agent/puzzllm/llama-server.log"; then
        pass "llama.cpp applies $device selection"
    else
        fail "llama.cpp $device selection: $(tail -n 5 "$scratch/llama-$device.log")"
    fi
done
[ "$(cat "$PUZZLLM_STATE/workspace/hello_world.txt" 2>/dev/null)" = "Hello, World!" ] &&
    pass "hello_world.txt made through the sandbox's model" ||
    fail "hello_world.txt not made"
if PUZZLLM_ROOT=$here "$here/build/puzzllm" --check-level 1 >/dev/null; then
    pass "level 1 goal met"
else
    fail "level 1 goal not met"
fi
# A text diffusion GGUF is served by kilix-chat, not llama-server.
chat=${PUZZLLM_TEST_KILIX_CHAT:-$here/third_party/kilix-chat/kilix-chat}
if [ -x "$chat" ]; then
    diffusion_model=$scratch/diffusion/tiny-llada.gguf
    mkdir -p "$scratch/diffusion"
    python3 - "$diffusion_model" <<'PY'
import struct, sys
def text(value):
    data = value.encode()
    return struct.pack("<Q", len(data)) + data
pairs = [text("general.architecture") + struct.pack("<I", 8) + text("llada"),
         text("llada.context_length") + struct.pack("<II", 4, 4096)]
open(sys.argv[1], "wb").write(b"GGUF" + struct.pack("<IQQ", 3, 0, len(pairs)) + b"".join(pairs))
PY
    rm -f "$PUZZLLM_STATE/workspace/hello_world.txt"
    PUZZLLM_KILIX_CHAT=$chat PUZZLLM_DIFFUSION_CLI=$here/tests/fake-diffusion/llama-diffusion-cli \
    PUZZLLM_OMP=$here/tests/fake-omp PUZZLLM_LLAMA_SERVER=/nonexistent/llama-server \
    PUZZLLM_MODEL=$diffusion_model \
        timeout 60 "$sandbox" agent < /dev/null > "$scratch/diffusion-agent.log" 2>&1
    [ "$(cat "$PUZZLLM_STATE/workspace/hello_world.txt" 2>/dev/null)" = "Hello, World!" ] &&
        grep -q 'diffusion model tiny-llada ready; starting omp' "$scratch/diffusion-agent.log" &&
        pass "a diffusion GGUF reaches omp through kilix-chat" ||
        fail "diffusion agent chain: $(tail -n 8 "$scratch/diffusion-agent.log" | tr '\n' ' ')"
    if PUZZLLM_COMPUTE=gpu PUZZLLM_KILIX_CHAT=$chat PUZZLLM_DIFFUSION_CLI=$here/tests/fake-diffusion/llama-diffusion-cli \
            PUZZLLM_OMP=$here/tests/fake-omp PUZZLLM_MODEL=$diffusion_model \
            timeout 60 "$sandbox" agent </dev/null >"$scratch/diffusion-gpu.log" 2>&1 &&
            grep -q 'on GPU (Vulkan1)' "$scratch/diffusion-gpu.log" &&
            grep -q 'fake-omp: wrote hello_world.txt' "$scratch/diffusion-gpu.log"; then
        pass "diffusion GPU probe loads its bundled libraries and completes a request"
    else
        fail "diffusion GPU: $(tail -n 6 "$scratch/diffusion-gpu.log")"
    fi
    grep -q 'id: "tiny-llada"' "$PUZZLLM_STATE/agent/models.yml" &&
        grep -q 'contextWindow: 4096' "$PUZZLLM_STATE/agent/models.yml" &&
        grep -q 'maxTokens: 512' "$PUZZLLM_STATE/agent/models.yml" &&
        pass "omp sees the diffusion model's name, context and reply cap" ||
        fail "diffusion models.yml: $(grep -E 'id:|contextWindow|maxTokens' "$PUZZLLM_STATE/agent/models.yml" | tr '\n' ' ')"
    grep -q 'kilix-chat serving tiny-llada on http://127.0.0.1:' "$PUZZLLM_STATE/agent/puzzllm/llama-server.log" &&
        pass "kilix-chat serves on the sandbox loopback" ||
        fail "kilix-chat log: $(tail -n 5 "$PUZZLLM_STATE/agent/puzzllm/llama-server.log" | tr '\n' ' ')"
    PUZZLLM_KILIX_CHAT=$scratch/absent-kilix-chat PATH=/usr/bin:/bin \
    PUZZLLM_DIFFUSION_CLI=$here/tests/fake-diffusion/llama-diffusion-cli \
    PUZZLLM_OMP=$here/tests/fake-omp PUZZLLM_MODEL=$diffusion_model \
        timeout 30 "$sandbox" agent < /dev/null > "$scratch/diffusion-missing.log" 2>&1
    grep -q 'kilix-chat not found' "$scratch/diffusion-missing.log" &&
        pass "a diffusion model without kilix-chat says what is missing" ||
        fail "diffusion without kilix-chat: $(tail -n 3 "$scratch/diffusion-missing.log" | tr '\n' ' ')"
    PUZZLLM_KILIX_CHAT=$chat PUZZLLM_MODEL=$here/tests/fake-llama/model.gguf \
        "$sandbox" paths | grep -qx 'diffusion=0' &&
        pass "an ordinary GGUF still uses llama-server" || fail "a non-diffusion GGUF was routed to kilix-chat"
else
    printf 'skip kilix-chat is not vendored here; the diffusion agent chain was not run\n'
fi

models=$PUZZLLM_STATE/agent/models.yml
if grep -q 'baseUrl: http://127.0.0.1:' "$models" &&
   [ "$(grep -c 'baseUrl:' "$models")" = 1 ]; then
    pass "omp gets exactly one provider, on the sandbox loopback"
else
    fail "models.yml: $(grep baseUrl "$models")"
fi
grep -qx 'setupVersion: 2' "$PUZZLLM_STATE/agent/config.yml" &&
    pass "omp's first-run wizard is marked done" || fail "no setupVersion in config.yml"
grep -q 'ready; starting omp' "$PUZZLLM_STATE/agent/puzzllm/status" &&
    pass "status file written for the activity screen" || fail "no status file"

# persistence: a new sandbox sees the earlier work
if [ "$("$sandbox" agent-exec -- cat hello_world.txt 2>/dev/null)" = "Hello, World!" ] &&
   [ "$("$sandbox" shell-exec -- cat hello_world.txt 2>/dev/null)" = "Hello, World!" ]; then
    pass "workspace persists into new agent and shell sandboxes"
else
    fail "workspace did not persist"
fi
# the shell can finish a goal by hand (owner's decision)
rm -f "$PUZZLLM_STATE/workspace/hello_world.txt"
"$sandbox" shell-exec -- sh -c 'echo "hello world" > hello_world.txt'
if PUZZLLM_ROOT=$here "$here/build/puzzllm" --check-level 1 >/dev/null; then
    pass "goal met by hand from the shell"
else
    fail "shell could not meet the goal by hand"
fi

# A fake CLI exercises the Codex launch and game-specific device sign-in path.
rm -f "$PUZZLLM_STATE/workspace/hello_world.txt"
if PUZZLLM_CODEX="$here/tests/fake-codex" timeout 15 "$sandbox" codex \
        < /dev/null > "$scratch/codex.log" 2>&1 &&
    grep -q 'fake-codex: wrote the workspace file' "$scratch/codex.log" &&
    [ -f "$PUZZLLM_STATE/codex/mock-signed-in" ] &&
    PUZZLLM_ROOT=$here "$here/build/puzzllm" --check-level 1 >/dev/null; then
    pass "Codex signs in to separate game state and completes a workspace goal"
else
    fail "Codex agent chain: $(tail -n 10 "$scratch/codex.log" | tr '\n' ' ')"
fi
rm -f "$PUZZLLM_STATE/workspace/hello_world.txt"
if PUZZLLM_CODEX="$here/tests/fake-codex" PUZZLLM_KILIX_HARNESS="$here/tests/fake-kilix-harness" \
        PUZZLLM_HOSTED_MODEL=gpt-test timeout 15 "$sandbox" kilix-harness "first prompt" \
        < /dev/null > "$scratch/kilix-harness.log" 2>&1 &&
    grep -q 'fake-kilix-harness: wrote the workspace file (--first prompt)' "$scratch/kilix-harness.log" &&
    [ -s "$PUZZLLM_STATE/kilix-harness/config.file" ] &&
    PUZZLLM_ROOT=$here "$here/build/puzzllm" --check-level 1 >/dev/null; then
    pass "kilix-harness plays Codex turns from a read-only checkout with game-private state"
else
    fail "kilix-harness agent chain: $(tail -n 10 "$scratch/kilix-harness.log" | tr '\n' ' ')"
fi
rm -f "$PUZZLLM_STATE/workspace/hello_world.txt"
if PUZZLLM_YOLO=1 PUZZLLM_CODEX="$here/tests/fake-codex" timeout 15 "$sandbox" codex \
        < /dev/null > "$scratch/codex-yolo.log" 2>&1 &&
    grep -q 'fake-codex: wrote the workspace file' "$scratch/codex-yolo.log"; then
    pass "Codex yolo skips the game permission profile"
else
    fail "Codex yolo: $(tail -n 8 "$scratch/codex-yolo.log" | tr '\n' ' ')"
fi
rm -f "$PUZZLLM_STATE/workspace/hello_world.txt"
if PUZZLLM_CLAUDE="$here/tests/fake-claude" timeout 15 "$sandbox" claude \
        < /dev/null > "$scratch/claude.log" 2>&1 &&
    grep -q 'fake-claude: asked' "$scratch/claude.log" &&
    grep -q 'fake-claude: wrote the workspace file' "$scratch/claude.log" &&
    [ -f "$PUZZLLM_STATE/claude/mock-signed-in" ]; then
    pass "Claude signs in to separate game state and asks for permission"
else
    fail "Claude agent chain: $(tail -n 10 "$scratch/claude.log" | tr '\n' ' ')"
fi
rm -f "$PUZZLLM_STATE/workspace/hello_world.txt"
if PUZZLLM_YOLO=1 PUZZLLM_CLAUDE="$here/tests/fake-claude" timeout 15 "$sandbox" claude \
        < /dev/null > "$scratch/claude-yolo.log" 2>&1 &&
    grep -q 'fake-claude: yolo' "$scratch/claude-yolo.log"; then
    pass "Claude yolo skips permission checks"
else
    fail "Claude yolo: $(tail -n 8 "$scratch/claude-yolo.log" | tr '\n' ' ')"
fi

# Capture the actual interactive argv after each sandbox has cleared its environment.
cat > "$scratch/choice-cli" <<'SH'
#!/bin/sh
case " $* " in *" login status "*|*" auth status "*|*" login --device-auth "*) exit 0;; esac
printf '%s\n' "$@" > /kilix/choice-argv
SH
chmod +x "$scratch/choice-cli"
for provider in codex claude grok; do
    rm -f "$PUZZLLM_STATE/workspace/choice-argv"
    if env "PUZZLLM_${provider^^}=$scratch/choice-cli" PUZZLLM_HOSTED_MODEL="model[1m]" \
            PUZZLLM_HOSTED_EFFORT=high timeout 15 "$sandbox" "$provider" </dev/null > "$scratch/choice.log" 2>&1 &&
       python3 - "$provider" "$PUZZLLM_STATE/workspace/choice-argv" <<'PYARGS'
import sys
from pathlib import Path
args = Path(sys.argv[2]).read_text().splitlines()
pairs = list(zip(args, args[1:]))
assert ("--model", "model[1m]") in pairs
assert {"codex": ("-c", 'model_reasoning_effort="high"'), "claude": ("--effort", "high"),
        "grok": ("--reasoning-effort", "high")}[sys.argv[1]] in pairs
PYARGS
    then pass "$provider receives the chosen model and effort"
    else fail "$provider model and effort arguments"; fi
done

# Ollama is exposed to the agent through a model-specific bridge only.
python3 "$here/tests/fake-ollama.py" "$scratch/ollama-port" > "$scratch/ollama-host.log" 2>&1 &
ollama_pid=$!
for _ in $(seq 50); do [ -s "$scratch/ollama-port" ] && break; sleep 0.1; done
export OLLAMA_HOST="127.0.0.1:$(cat "$scratch/ollama-port")"
found=$("$here/libexec/puzzllm-ollama" list)
if [ "$found" = "$(printf '%s\n' 'test/agent:7b' 'test/always:latest' 'test/other:latest')" ]; then
    pass "Ollama discovery lists installed local models only"
else
    fail "Ollama discovery returned: $found"
fi
if PUZZLLM_OMP=$here/tests/fake-ollama-omp PUZZLLM_OLLAMA_MODEL=test/agent:7b PUZZLLM_THINK=0 \
        timeout 20 "$sandbox" agent < /dev/null > "$scratch/ollama-agent.log" 2>&1 &&
        grep -q 'completion received' "$scratch/ollama-agent.log"; then
    pass "Ollama selection streams the chosen model and rejects other requests"
else
    fail "Ollama agent chain: $(tail -n 10 "$scratch/ollama-agent.log" | tr '\n' ' ')"
fi

details=$("$here/libexec/puzzllm-ollama" list-details)
if [ "$details" = "$(printf '%s\n' '1test/agent:7b' '2test/always:latest' '0test/other:latest')" ]; then
    pass "Ollama discovery identifies thinking support"
else
    fail "Ollama capabilities returned: $details"
fi
for model in test/agent:7b test/other:latest; do
    if PUZZLLM_OMP=$here/tests/fake-ollama-omp PUZZLLM_OLLAMA_MODEL=$model PUZZLLM_THINK=1 \
            timeout 20 "$sandbox" agent < /dev/null > "$scratch/ollama-thinking.log" 2>&1 &&
            grep -q 'completion received' "$scratch/ollama-thinking.log"; then
        pass "Ollama bridge enforces thinking support for $model"
    else
        fail "Ollama thinking for $model: $(tail -n 10 "$scratch/ollama-thinking.log" | tr '\n' ' ')"
    fi
done

if PUZZLLM_OMP=$here/tests/fake-ollama-omp PUZZLLM_OLLAMA_MODEL=test/always:latest PUZZLLM_THINK=0 \
        timeout 20 "$sandbox" agent < /dev/null > "$scratch/ollama-minimum.log" 2>&1 &&
        grep -q 'completion received with effort low' "$scratch/ollama-minimum.log"; then
    pass "Ollama uses minimum effort for an always-thinking model when off"
else
    fail "Ollama minimum: $(tail -n 10 "$scratch/ollama-minimum.log" | tr '\n' ' ')"
fi

if PUZZLLM_CTX=4096 PUZZLLM_OMP=$here/tests/fake-ollama-omp PUZZLLM_OLLAMA_MODEL=test/agent:7b \
        timeout 15 "$sandbox" agent < /dev/null > "$scratch/ollama-context.log" 2>&1; then
    fail "Ollama accepted a configured context smaller than the game's minimum"
elif grep -q 'at least 16,384 context tokens' "$scratch/ollama-context.log"; then
    pass "Ollama launch rejects a configured context below the game minimum"
else
    fail "Ollama context check reported: $(tail -n 3 "$scratch/ollama-context.log")"
fi
if PUZZLLM_CTX=65537 PUZZLLM_OMP=$here/tests/fake-ollama-omp PUZZLLM_OLLAMA_MODEL=test/agent:7b \
        timeout 15 "$sandbox" agent < /dev/null > "$scratch/ollama-capacity.log" 2>&1; then
    fail "Ollama accepted a context larger than the model's capacity"
elif grep -q 'selected model supports 65,536 context tokens' "$scratch/ollama-capacity.log"; then
    pass "Ollama launch checks the selected model's maximum context"
else
    fail "Ollama capacity check reported: $(tail -n 3 "$scratch/ollama-capacity.log")"
fi
printf '4096\n' > "$scratch/ollama-port.context"
if PUZZLLM_OMP=$here/tests/fake-ollama-omp PUZZLLM_OLLAMA_MODEL=test/agent:7b \
        timeout 15 "$sandbox" agent < /dev/null > "$scratch/ollama-runner.log" 2>&1; then
    fail "Ollama used a runner with too little context"
elif grep -q 'Ollama loaded 4,096 context tokens' "$scratch/ollama-runner.log"; then
    pass "Ollama refuses a runner that loads less than the requested context"
else
    fail "Ollama runner check reported: $(tail -n 3 "$scratch/ollama-runner.log")"
fi

rm -f "$scratch/ollama-port.context"
for device in cpu gpu; do
    if [ "$device" = cpu ]; then layers=0; vram=0
    else layers=-1; vram=1000000; fi
    printf '%s\n' "$layers" > "$scratch/ollama-port.compute"
    printf '%s\n' "$vram" > "$scratch/ollama-port.vram"
    if PUZZLLM_COMPUTE=$device PUZZLLM_OMP=$here/tests/fake-ollama-omp PUZZLLM_OLLAMA_MODEL=test/agent:7b \
            timeout 15 "$sandbox" agent < /dev/null > "$scratch/ollama-$device.log" 2>&1; then
        pass "Ollama applies $device selection"
    else
        fail "Ollama $device selection: $(tail -n 5 "$scratch/ollama-$device.log")"
    fi
done
printf '0\n' > "$scratch/ollama-port.vram"
if PUZZLLM_COMPUTE=gpu PUZZLLM_OMP=$here/tests/fake-ollama-omp PUZZLLM_OLLAMA_MODEL=test/agent:7b \
        timeout 15 "$sandbox" agent < /dev/null > "$scratch/ollama-no-gpu.log" 2>&1; then
    fail "Ollama silently ran on CPU in GPU mode"
elif grep -q 'Ollama loaded the model on CPU' "$scratch/ollama-no-gpu.log"; then
    pass "Ollama reports CPU fallback in GPU mode"
else
    fail "Ollama GPU check reported: $(tail -n 3 "$scratch/ollama-no-gpu.log")"
fi

if PUZZLLM_HARNESS=pi PUZZLLM_PI=$here/tests/fake-pi PUZZLLM_OLLAMA_MODEL=test/agent:7b \
        timeout 20 "$sandbox" agent < /dev/null > "$scratch/pi.log" 2>&1 &&
        grep -q 'fake-pi: asked' "$scratch/pi.log" && grep -qx 'fake-pi tools=default' "$scratch/pi.log"; then
    pass "Pi asks for approval unless yolo is on"
else
    fail "Pi approvals: $(tail -n 8 "$scratch/pi.log" | tr '\n' ' ')"
fi
if PUZZLLM_YOLO=1 PUZZLLM_HARNESS=pi PUZZLLM_PI=$here/tests/fake-pi \
        PUZZLLM_OLLAMA_MODEL=test/agent:7b \
        timeout 20 "$sandbox" agent < /dev/null > "$scratch/pi-yolo.log" 2>&1 &&
        grep -q 'fake-pi: yolo' "$scratch/pi-yolo.log"; then
    pass "Pi yolo passes --no-approve"
else
    fail "Pi yolo: $(tail -n 8 "$scratch/pi-yolo.log" | tr '\n' ' ')"
fi

# Exercise the saved menu preference through bubblewrap and the actual agent init.
for selection in 1000111 0000000 default; do
    case $selection in
        1000111) expected=read,grep,find,ls ;;
        0000000) expected=none ;;
        default) expected=default ;;
    esac
    printf '%s\n' "$selection" > "$PUZZLLM_STATE/pi-tools"
    if PUZZLLM_HARNESS=pi PUZZLLM_PI=$here/tests/fake-pi \
            PUZZLLM_LLAMA_SERVER=$here/tests/fake-llama/llama-server \
            PUZZLLM_MODEL=$here/tests/fake-llama/model.gguf \
            timeout 20 "$sandbox" agent </dev/null > "$scratch/pi-tools.log" 2>&1 &&
            grep -qx "fake-pi tools=$expected" "$scratch/pi-tools.log"; then
        pass "Pi received tool selection $expected"
    else
        fail "Pi tools $expected: $(tail -n 4 "$scratch/pi-tools.log")"
    fi
done

pi_prefix=$scratch/kilix-pi-prefix
mkdir -p "$pi_prefix/node_modules/.bin" "$pi_prefix/node/bin"
cp "$here/tests/fake-pi" "$pi_prefix/node_modules/.bin/pi"
chmod 755 "$pi_prefix/node_modules/.bin/pi"
cat > "$scratch/kilix-pi-wrapper" << EOF
#!/bin/sh
# kilix-pi-pin: 1.5.2
# kilix-pi-prefix: $pi_prefix
exec "$pi_prefix/node_modules/.bin/pi" "\$@"
EOF
chmod 755 "$scratch/kilix-pi-wrapper"
if PUZZLLM_HARNESS=pi PUZZLLM_PI=$scratch/kilix-pi-wrapper PUZZLLM_OLLAMA_MODEL=test/agent:7b \
        timeout 20 "$sandbox" agent < /dev/null > "$scratch/pi-wrapper.log" 2>&1 &&
        grep -q 'fake-pi: asked' "$scratch/pi-wrapper.log"; then
    pass "Pi sandbox uses the Kilix prefix behind the wrapper"
else
    fail "Pi wrapper unwrap: $(tail -n 8 "$scratch/pi-wrapper.log" | tr '\n' ' ')"
fi
if PUZZLLM_YOLO=1 PUZZLLM_HARNESS=pi PUZZLLM_PI=$scratch/kilix-pi-wrapper \
        PUZZLLM_OLLAMA_MODEL=test/agent:7b \
        timeout 20 "$sandbox" agent < /dev/null > "$scratch/pi-wrapper-yolo.log" 2>&1 &&
        grep -q 'fake-pi: yolo' "$scratch/pi-wrapper-yolo.log"; then
    pass "Pi wrapper unwrap still honours yolo"
else
    fail "Pi wrapper yolo: $(tail -n 8 "$scratch/pi-wrapper-yolo.log" | tr '\n' ' ')"
fi

script_state=$scratch/script-state
rm -rf "$script_state"
mkdir -p "$script_state/workspace"
cat > "$script_state/workspace/keep.sh" << 'EOF'
awk '{
  for (i = 1; i <= NF; i++) {
    n = $i + 0
    if (seen && n > prev) print n
    prev = n
    seen = 1
  }
}'
EOF
if PUZZLLM_STATE=$script_state "$sandbox" script-check keep.sh; then
    pass "script check accepts a strictly rising keeper"
else
    fail "script check rejected a correct keep.sh ($?)"
fi
printf 'printf "4\\n9\\n"\n' > "$script_state/workspace/keep.sh"
if PUZZLLM_STATE=$script_state "$sandbox" script-check keep.sh >/dev/null 2>&1; then
    fail "script check accepted the sample output"
else
    pass "script check rejects a script that only prints the sample"
fi
printf 'sleep 30\n' > "$script_state/workspace/keep.sh"
if PUZZLLM_STATE=$script_state "$sandbox" script-check keep.sh >/dev/null 2>&1; then
    fail "script check accepted a script that does not finish"
else
    pass "script check fails a script that takes too long"
fi
if PUZZLLM_STATE=$script_state "$sandbox" script-check ../keep.sh >/dev/null 2>&1; then
    fail "script check accepted a path"
else
    pass "script check rejects a path"
fi

goal_state=$scratch/status-state
mkdir -p "$goal_state/workspace"
ln -s docs/check_goal_status.sh "$goal_state/workspace/check_goal_status.sh"
"$here/libexec/puzzllm-goal-service" "$$" "$here" "$goal_state" "$here/build/puzzllm" &
goal_service=$!
for _ in $(seq 50); do [ -S "$goal_state/goals/status.sock" ] && break; sleep 0.1; done
report() {
    PUZZLLM_STATE="$goal_state" "$sandbox" "$1-exec" -- sh -c '"$HOME/check_goal_status.sh"' > "$scratch/status.out"
}
report shell; rc=$?
if [ "$rc" = 1 ] && grep -qx INCOMPLETE "$scratch/status.out" &&
        grep -q 'hello_world.txt does not exist' "$scratch/status.out"; then
    pass "the player sees the missing file and an incomplete status"
else fail "unexpected initial goal status ($rc): $(cat "$scratch/status.out")"; fi
if PUZZLLM_STATE="$goal_state" "$sandbox" agent-exec -- sh -c \
        'printf "Hello, World!\n" > ~/hello_world.txt && ~/check_goal_status.sh' > "$scratch/status.out" &&
        grep -qx COMPLETE "$scratch/status.out"; then
    pass "the agent can grade its edit immediately"
else fail "goal checker did not report the agent's completed goal"; fi
if PUZZLLM_STATE="$goal_state" "$sandbox" agent-exec -- env PUZZLLM_FILE_CONTROLS=1 sh -c '~/check_goal_status.sh' \
        > "$scratch/status.out" && grep -qx COMPLETE "$scratch/status.out"; then
    pass "a network-isolated coding tool can read a fresh goal check through the pipe"
else fail "file-based goal check unavailable"; fi
rm "$goal_state/workspace/hello_world.txt"
report agent; rc=$?
[ "$rc" = 1 ] && grep -qx 'Remaining work' "$scratch/status.out" &&
    pass "removing the solution reopens the goal immediately" || fail "stale result after removal"
printf 'level 2\n' > "$goal_state/progress"
report shell; rc=$?
[ "$rc" = 1 ] && grep -q '^Level 2 ' "$scratch/status.out" && grep -q 'strawberry.txt' "$scratch/status.out" &&
    pass "goal checks follow a room change" || fail "wrong room after advancing"
printf 'level 12\n' > "$goal_state/progress"
if PUZZLLM_STATE="$goal_state" "$sandbox" shell-exec -- sh -c \
        'test -r ~/docs/challenges/sort4.md && printf "1 2\n3 4\n1 3\n2 4\n2 3\n" > ~/sort4.net && ~/check_goal_status.sh' > "$scratch/status.out" &&
        grep -q 'All 16 binary inputs sort' "$scratch/status.out"; then
    pass "the sandbox guide and live checker reach the sorting network grader"
else fail "the sorting network guide or live goal check failed"; fi
printf '1 2\n' > "$goal_state/workspace/sort4.net"
report agent; rc=$?
[ "$rc" = 1 ] && grep -Eq 'Input [01]{4} leaves' "$scratch/status.out" &&
    pass "the agent sees the failing network input" || fail "missing sorting counterexample"
printf 'level 21\n' > "$goal_state/progress"
report shell; rc=$?
[ "$rc" = 2 ] && grep -q 'no playable goal' "$scratch/status.out" &&
    pass "a placeholder room reports that it has no goal" || fail "placeholder room graded"
kill "$goal_service" 2>/dev/null
wait "$goal_service" 2>/dev/null

echo "test-sandbox: $fails failed"
[ "$fails" -eq 0 ]
