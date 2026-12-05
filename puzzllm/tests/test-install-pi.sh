#!/bin/bash
# Decline installs nothing. Accept with stand-in node and npm publishes 1.5.2.
set -u
scratch=${1:?usage: test-install-pi.sh SCRATCH}
here=$(cd "$(dirname "$0")/.." && pwd)
installer=$here/libexec/puzzllm-install-pi
sandbox=$here/libexec/puzzllm-sandbox
fails=0
pass() { printf 'ok   %s\n' "$*"; }
fail() { printf 'FAIL %s\n' "$*"; fails=$((fails + 1)); }

rm -rf "$scratch"
mkdir -p "$scratch/bin" "$scratch/home"
cat > "$scratch/bin/node" << 'EOF'
#!/bin/sh
if [ "$1" = "-e" ]; then
    exit 0
fi
exec "$@"
EOF
cat > "$scratch/bin/npm" << 'EOF'
#!/bin/sh
printf '%s\n' "$*" >> "${NPM_LOG:?}"
prefix=.
prev=
for arg in "$@"; do
    if [ "$prev" = "--prefix" ]; then
        prefix=$arg
    fi
    prev=$arg
done
mkdir -p "$prefix/node_modules/.bin"
cat > "$prefix/node_modules/.bin/pi" << 'SHIM'
#!/bin/sh
printf '1.5.2\n'
SHIM
chmod 755 "$prefix/node_modules/.bin/pi"
EOF
cat > "$scratch/bin/curl" << 'EOF'
#!/bin/sh
printf '%s\n' "$*" >> "${CURL_LOG:?}"
exit 99
EOF
chmod 755 "$scratch/bin/node" "$scratch/bin/npm" "$scratch/bin/curl"

export PATH="$scratch/bin:$PATH"
export HOME="$scratch/home"
export NPM_LOG="$scratch/npm.log"
export CURL_LOG="$scratch/curl.log"
: > "$NPM_LOG"
: > "$CURL_LOG"

runtime=$scratch/decline/runtime/pi
if "$installer" "$runtime" </dev/null > "$scratch/decline.out" 2>"$scratch/decline.err"; then
    fail "EOF decline exited 0"
else
    pass "EOF decline exits non-zero"
fi
if [ -e "$scratch/decline" ]; then
    fail "EOF decline created $scratch/decline"
else
    pass "EOF decline writes nothing"
fi
if [ -s "$CURL_LOG" ]; then
    fail "EOF decline ran curl: $(cat "$CURL_LOG")"
else
    pass "EOF decline does not download"
fi
grep -q 'MIT License' "$scratch/decline.out" && pass "decline still shows the Pi licence" \
    || fail "decline output hid the licence"

: > "$CURL_LOG"
runtime=$scratch/no/runtime/pi
if printf 'n\n' | "$installer" "$runtime" > "$scratch/no.out" 2>"$scratch/no.err"; then
    fail "answer n exited 0"
else
    pass "answer n exits non-zero"
fi
if [ -e "$scratch/no" ] || [ -s "$CURL_LOG" ]; then
    fail "answer n installed or downloaded: $(cat "$CURL_LOG" 2>/dev/null)"
else
    pass "answer n installs nothing"
fi

: > "$NPM_LOG"
: > "$CURL_LOG"
runtime=$scratch/yes/runtime/pi
if printf 'y\n' | "$installer" "$runtime" > "$scratch/yes.out" 2>"$scratch/yes.err"; then
    version=$("$runtime/node_modules/.bin/pi" --version)
    if [ "$version" = "1.5.2" ]; then
        pass "accept installs Pi 1.5.2"
    else
        fail "accept version was ${version:-empty}"
    fi
else
    fail "accept failed: $(cat "$scratch/yes.err" "$scratch/yes.out")"
fi
if grep -q '@earendil-works/pi-coding-agent@1.5.2' "$NPM_LOG" && ! grep -q '@latest' "$NPM_LOG"; then
    pass "accept npm spec is the pin"
else
    fail "npm log: $(cat "$NPM_LOG")"
fi
if [ -s "$CURL_LOG" ]; then
    fail "accept with a new node still curled: $(cat "$CURL_LOG")"
else
    pass "accept with Node 22 does not download Node"
fi

: > "$NPM_LOG"
runtime=$scratch/assent/runtime/pi
if PUZZLLM_PI_ASSENT=1 "$installer" "$runtime" </dev/null > "$scratch/assent.out" 2>"$scratch/assent.err"; then
    pass "PUZZLLM_PI_ASSENT installs without a question"
else
    fail "assent install failed: $(cat "$scratch/assent.err")"
fi

if command -v bwrap >/dev/null; then
    : > "$CURL_LOG"
    export PUZZLLM_STATE=$scratch/sandbox-state
    export PUZZLLM_HARNESS=pi
    export PUZZLLM_OLLAMA_MODEL=test/agent:7b
    unset PUZZLLM_PI || true
    if printf 'n\n' | timeout 20 "$sandbox" agent > "$scratch/sandbox-no.out" 2>"$scratch/sandbox-no.err"; then
        fail "sandbox decline exited 0"
    elif [ -e "$PUZZLLM_STATE/runtime/pi" ] || [ -s "$CURL_LOG" ]; then
        fail "sandbox decline installed or downloaded"
    else
        pass "sandbox decline installs nothing"
    fi
    unset PUZZLLM_STATE PUZZLLM_HARNESS PUZZLLM_OLLAMA_MODEL
else
    fail "bwrap is required for the sandbox decline check"
fi

if [ "$fails" -eq 0 ]; then
    printf 'install-pi: all checks passed\n'
    exit 0
fi
printf 'install-pi: %s failed\n' "$fails"
exit 1
