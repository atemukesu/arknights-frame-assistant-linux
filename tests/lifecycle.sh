#!/bin/bash
# Exercise both edges without starting Wine or using the desktop's own settings.
set -eu
tmp=$(mktemp -d)
export XDG_CONFIG_HOME="$tmp/config" XDG_RUNTIME_DIR="$tmp" QT_QPA_PLATFORM=offscreen
mkdir -p "$tmp/config/AFA" "$tmp/config/autostart" "$tmp/game"
cp build/afa "$tmp/"
cp /usr/bin/sleep "$tmp/Arknights.exe"
touch "$tmp/config/autostart/afa-linux.desktop" "$tmp/game/system.reg"
ln -s . "$tmp/game/pfx"
printf '[General]\nprefix=%s/game/\nconfig=test\nautoExit=true\n' "$tmp" > "$tmp/config/AFA/Linux.conf"
printf '#!/bin/sh\ntouch "$WINEPREFIX/started"\nwhile test -f "$1"; do sleep 0.1; done\n' > "$tmp/afa-input.exe"
chmod +x "$tmp/afa-input.exe"
"$tmp/afa" --watch &
watcher=$!
trap 'kill "$watcher" 2>/dev/null || true; rm -rf -- "$tmp"' EXIT
for cycle in 1 2; do
    WINEPREFIX="$tmp/game/pfx" "$tmp/Arknights.exe" 10 &
    game=$!
    for i in {1..50}; do
        test -e "$tmp/game/started" && break
        sleep .1
    done
    test -e "$tmp/game/started"
    kill "$game"
    wait "$game" || true
    for i in {1..60}; do
        test -e "$tmp/afa-panel.lock" || break
        sleep .1
    done
    test ! -e "$tmp/afa-panel.lock"
    mv "$tmp/game/started" "$tmp/game/finished-$cycle"
    echo "Lifecycle $cycle passed"
done
