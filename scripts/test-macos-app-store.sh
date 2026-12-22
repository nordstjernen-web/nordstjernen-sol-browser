#!/usr/bin/env bash
# Run an ad-hoc signed App Store build inside the App Sandbox and check it.
#
#   test-macos-app-store.sh APP
#
# The WebDriver server needs to listen on a port, which the store build may
# not do, so that part runs on a copy signed with one more entitlement.
set -uo pipefail

ROOT=$(cd "$(dirname "$0")/.." && pwd)
APP=$(cd "$1" && pwd)
OUT="$ROOT/app-store-test"
BIN="$APP/Contents/MacOS/Nordstjernen"
CONTAINER="$HOME/Library/Containers/org.nordstjernen.Nordstjernen"
failed=0
mkdir -p "$OUT"
BREW=$(brew --prefix)

check() {
    if [ "$2" = 0 ]; then echo "PASS: $1"; else echo "::error::FAIL: $1"; failed=1; fi
}

limit() {
    local secs=$1; shift
    perl -e 'alarm shift; exec @ARGV' "$secs" "$@"
}

START=$(date '+%Y-%m-%d %H:%M:%S')
sudo mv "$BREW" "$BREW.hidden"
WD=
cleanup() {
    [ -n "$WD" ] && kill "$WD" 2>/dev/null
    sudo mv "$BREW.hidden" "$BREW"
}
trap cleanup EXIT

limit 60 "$BIN" --headless --dump=text about:start > "$OUT/start.txt" 2> "$OUT/start.err"
grep -q Nordstjernen "$OUT/start.txt"; check "headless about:start" $?
[ -d "$CONTAINER" ]; check "the system made an App Sandbox container" $?

limit 60 "$BIN" --headless --dump=text https://example.com > "$OUT/https.txt" 2> "$OUT/https.err"
grep -qiE "Example Domain|documentation examples" "$OUT/https.txt"; check "HTTPS fetch" $?

OUTSIDE="$HOME/nordstjernen-outside.png"
rm -f "$OUTSIDE"
limit 60 "$BIN" --headless "--dump=png:$OUTSIDE" about:start > /dev/null 2> "$OUT/outside.err"
[ ! -e "$OUTSIDE" ]; check "a write outside the container is refused" $?

limit 60 "$BIN" --headless '--eval=JSON.stringify([typeof WebAssembly, new WebAssembly.Instance(new WebAssembly.Module(new Uint8Array([0,97,115,109,1,0,0,0,1,5,1,96,0,1,127,3,2,1,0,7,5,1,1,102,0,0,10,6,1,4,0,65,42,11]))).exports.f()])' \
    about:start > "$OUT/wasm.txt" 2> "$OUT/wasm.err"
grep -q 42 "$OUT/wasm.txt"; check "WebAssembly without a JIT entitlement" $?

DRIVEN=$(mktemp -d)/Nordstjernen.app
cp -R "$APP" "$DRIVEN"
ENTITLEMENTS=$(mktemp)
cp "$ROOT/packaging/macos/entitlements-app-store.plist" "$ENTITLEMENTS"
/usr/libexec/PlistBuddy -c "Add :com.apple.security.network.server bool true" "$ENTITLEMENTS"
codesign --force --sign - --entitlements "$ENTITLEMENTS" "$DRIVEN"
"$DRIVEN/Contents/MacOS/Nordstjernen" --webdriver=0 > "$OUT/webdriver.out" 2> "$OUT/webdriver.err" &
WD=$!
for _ in $(seq 150); do
    grep -q "listening on" "$OUT/webdriver.out" && break
    kill -0 $WD 2>/dev/null || break
    sleep 0.2
done
BASE=$(sed -n 's|.*listening on \(http://[^ ]*\).*|\1|p' "$OUT/webdriver.out")
wd() { curl -sS -m 60 --noproxy '*' -H 'Content-Type: application/json' "$@"; }
[ -n "$BASE" ]; check "WebDriver server started" $?
SID=$(wd -X POST -d '{"capabilities":{}}' "$BASE/session" | sed -n 's/.*"sessionId":"\([^"]*\)".*/\1/p')
[ -n "$SID" ]; check "a sandboxed renderer process started" $?
wd -X POST -d '{"url":"https://example.com"}' "$BASE/session/$SID/url" > /dev/null
wd -X POST -d '{"script":"return document.body.innerText","args":[]}' \
    "$BASE/session/$SID/execute/sync" > "$OUT/renderer.txt"
grep -qiE "Example Domain|documentation examples" "$OUT/renderer.txt"; check "the renderer process loads a page" $?
wd "$BASE/session/$SID/screenshot" | sed 's/.*"value":"\([^"]*\)".*/\1/' | base64 -D > "$OUT/renderer.png"
file "$OUT/renderer.png" | grep -q PNG; check "the renderer paints into the shared framebuffer" $?
ps -axo pid,ppid,command | grep -i '[n]ordstjernen' > "$OUT/processes.txt"
wd -X DELETE "$BASE/session/$SID" > /dev/null
kill $WD 2>/dev/null
WD=

python3 "$ROOT/scripts/drive-macos-app-store.py" "$DRIVEN/Contents/MacOS/Nordstjernen" "$OUT"
check "sites, media, downloads and storage in the window" $?

"$BIN" https://example.com > "$OUT/window.out" 2> "$OUT/window.err" &
WD=$!
sleep 15
kill -0 $WD 2>/dev/null; check "the windowed browser stays up" $?
ps -axo pid,ppid,command | grep '[n]ordstjernen-renderer' >> "$OUT/processes.txt"
check "the windowed browser runs a renderer process" $?
screencapture -x "$OUT/window.png" || true
kill $WD 2>/dev/null; wait $WD 2>/dev/null
WD=

swiftc -o "$OUT/display-mode" "$ROOT/scripts/macos-display-mode.swift" && "$OUT/display-mode" 1440 900
shot() {
    rm -f "$CONTAINER"/Data/.config/nordstjernen/running-*
    "$BIN" "$2" > /dev/null 2>> "$OUT/shots.err" &
    WD=$!
    sleep 12
    osascript -e "tell application \"System Events\" to set frontmost of (first process whose unix id is $WD) to true" 2>/dev/null
    sleep 1
    screencapture -x "$OUT/shot-$1.png"
    kill $WD; wait $WD 2>/dev/null
    WD=
}
shot home https://nordstjernen.org/
shot news 'https://nordstjernen.org/#news'
shot specs https://nordstjernen.org/specs.html
shot wikipedia https://en.wikipedia.org/wiki/Polaris
shot map 'https://www.openstreetmap.org/#map=12/59.91/10.75'
shot start about:start

log show --start "$START" --style compact \
    --predicate 'eventMessage CONTAINS "deny" AND eventMessage CONTAINS[c] "nordstjernen"' 2>/dev/null |
    sed 's/.*Sandbox: //' | sed -E 's/\([0-9]+\)//' | sort | uniq -c | sort -rn | head -60 > "$OUT/denials.txt"
echo "--- sandbox denials"; cat "$OUT/denials.txt"
for f in "$OUT"/*.err; do echo "--- $(basename "$f")"; head -c 3000 "$f"; done
cat "$OUT/processes.txt"
exit $failed
