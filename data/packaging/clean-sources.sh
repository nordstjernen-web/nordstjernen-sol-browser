#!/bin/sh
# Repacks the Wuffs and WAMR releases named in subprojects/*.wrap as the cleaned source archives the Fedora spec builds from (docs/Fedora.md).
set -eu

root=$(cd "$(dirname "$0")/../.." && pwd)
out=$(mkdir -p "${1:-.}" && cd "${1:-.}" && pwd)
work=$(mktemp -d)
trap 'rm -rf "$work"' EXIT

wrap_value() {
    sed -n "s/^$2 *= *//p" "$root/subprojects/$1.wrap" | head -n 1
}

clean() {
    wrap=$1
    shift
    url=$(wrap_value "$wrap" source_url)
    file=$(wrap_value "$wrap" source_filename)
    hash=$(wrap_value "$wrap" source_hash)
    dir=$(wrap_value "$wrap" directory)
    curl -fsSL -o "$work/$file" "$url"
    echo "$hash  $work/$file" | sha256sum -c - >/dev/null
    tar -xzf "$work/$file" -C "$work"
    (cd "$work/$dir" && "$@")
    tar --sort=name --mtime='2026-01-01 00:00:00Z' --owner=0 --group=0 \
        --numeric-owner -C "$work" -cf - "$dir" | gzip -n -9 > "$out/$dir-clean.tar.gz"
    echo "$out/$dir-clean.tar.gz"
}

keep_only() {
    for entry in * .[!.]*; do
        [ -e "$entry" ] || continue
        case " $* " in
            *" $entry "*) ;;
            *) rm -rf "$entry" ;;
        esac
    done
}

wamr_interpreter() {
    keep_only core LICENSE ATTRIBUTIONS.md README.md
    (cd core && keep_only config.h version.h version.h.in iwasm shared)
    (cd core/iwasm && keep_only common include interpreter)
    (cd core/shared && keep_only mem-alloc platform utils)
    (cd core/shared/platform && keep_only common include linux windows)
    (cd core/shared/platform/common && keep_only libc-util memory posix)
}

clean wamr wamr_interpreter
clean wuffs rm -rf test
