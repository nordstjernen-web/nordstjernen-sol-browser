#!/usr/bin/env bash
# Nordstjernen browser-games check.
#
# Loads every game in scripts/games.list headless with a throwaway
# profile, performs the listed clicks and keys, and writes one screenshot
# and one log per game. The screenshots are for a person to look at: the
# script reports script-error counts but cannot tell whether a game plays.
# docs/games.md records what was seen.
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
shots="$out"
command -v cygpath >/dev/null 2>&1 && shots="$(cygpath -m "$out")"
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
    rm -f "$out/$name.png" "$out/$name.log"
    XDG_DATA_HOME="$profile" timeout 180 "$browser" --headless \
        --viewport=1100x760 --settle-ms=9000 "--act=$actions" \
        "--dump=png:$shots/$name.png" "$url" >"$out/$name.log" 2>&1 </dev/null
    shot=missing
    [ -s "$out/$name.png" ] && shot=written
    errors="$(grep -c -E 'JS error|unhandled rejection' "$out/$name.log")"
    printf '%-14s %-10s %s\n' "$name" "$shot" "$errors"
done <"$root/scripts/games.list"
echo "screenshots and logs: $out"
