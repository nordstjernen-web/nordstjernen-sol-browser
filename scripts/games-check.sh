#!/usr/bin/env bash
# Nordstjernen browser-games check.
#
# Loads every game in scripts/games.list headless with a throwaway
# profile, performs the listed clicks and keys through the renderer's real
# input path, and writes one screenshot and one log per game. The
# screenshots are for a person to look at: the script reports script-error
# counts but cannot tell whether a game plays. docs/games.md records what
# was seen.
#
# The page is driven without --dump=png on purpose: that switch selects the
# in-process headless path, whose click is a bare click event and whose
# keys reach only a focused text field. The screenshot comes from a
# trailing "shot" action instead.
#
# Usage: scripts/games-check.sh [--out=DIR] [--browser=PATH] [NAME...]
#   NAME limits the run to the listed games.

set -u

root="$(cd "$(dirname "$0")/.." && pwd)"
out="$root/builddir/games-check"
browser=""
names=()
for arg in "$@"; do
    case "$arg" in
        --out=*) out="${arg#--out=}" ;;
        --browser=*) browser="${arg#--browser=}" ;;
        *) names+=("$arg") ;;
    esac
done
if [ -z "$browser" ]; then
    browser="$root/builddir/src/gtk/nordstjernen"
    [ -x "$browser.exe" ] && browser="$browser.exe"
fi
if [ ! -x "$browser" ]; then
    echo "games-check: no browser at $browser (build first or pass --browser=)" >&2
    exit 1
fi

mkdir -p "$out"
out="$(cd "$out" && pwd)"
profile="$(mktemp -d)"
trap 'rm -rf "$profile"' EXIT

wanted() {
    [ "${#names[@]}" -eq 0 ] && return 0
    for n in "${names[@]}"; do [ "$n" = "$1" ] && return 0; done
    return 1
}

printf '%-14s %-10s %s\n' game screenshot script-errors
while IFS='|' read -r name url actions; do
    case "$name" in ''|'#'*) continue ;; esac
    wanted "$name" || continue
    rm -f "$out/$name.png" "$out/$name.log" "$out/$name.out"
    XDG_DATA_HOME="$profile" timeout 240 "$browser" --headless \
        --viewport=1100x760 --settle-ms=9000 "--act=$actions;shot $name" \
        "$url" >"$out/$name.out" 2>"$out/$name.log" </dev/null
    sed -n "s/^shot-b64:$name://p" "$out/$name.out" | tail -n 1 |
        base64 -d >"$out/$name.png" 2>/dev/null
    rm -f "$out/$name.out"
    shot=missing
    [ -s "$out/$name.png" ] && shot=written
    errors="$(grep -c -E 'JS error|unhandled rejection' "$out/$name.log")"
    printf '%-14s %-10s %s\n' "$name" "$shot" "$errors"
done <"$root/scripts/games.list"
echo "screenshots and logs: $out"
