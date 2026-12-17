#!/bin/sh
# Refresh the apt index on a hosted CI runner after dropping its preinstalled Microsoft package source, whose outages fail the update though no package comes from it.
set -eu
for list in /etc/apt/sources.list.d/*; do
    [ -f "$list" ] || continue
    if grep -q 'packages\.microsoft\.com' "$list"; then
        sudo rm -f "$list"
    fi
done
sudo apt-get update "$@"
