#!/bin/bash
# Exercise the standalone build and both lifecycle edges with a Wine stub.
set -eu
tmp=$(mktemp -d)
export XDG_CONFIG_HOME="$tmp/config" XDG_RUNTIME_DIR="$tmp" QT_QPA_PLATFORM=offscreen
export TMPDIR="$tmp/temp files" WINELOADER="$tmp/wine" AFA_TEST_BACKEND="$PWD/build/afa-input.exe.so"
mkdir -p "$tmp/app" "$tmp/config/AFA" "$tmp/config/autostart" "$tmp/game" "$TMPDIR"
trap 'rm -rf -- "$tmp"' EXIT
cp build/afa "$tmp/app/"
"$tmp/app/afa" --self-test
cp /usr/bin/sleep "$tmp/Arknights.exe"
touch "$tmp/config/autostart/afa-linux.desktop" "$tmp/game/system.reg"
ln -s . "$tmp/game/pfx"
printf '[General]\nprefix=%s/game/\nconfig=test\nautoExit=true\n' "$tmp" > "$tmp/config/AFA/Linux.conf"
cat > "$WINELOADER" <<'EOF'
#!/bin/sh
set -eu
test "${1##*/}" = afa-input.exe.so
cmp "$1" "$AFA_TEST_BACKEND"
test -s "$2"
touch "$WINEPREFIX/started"
while test -f "$2"; do sleep 0.1; done
EOF
chmod +x "$WINELOADER"
"$tmp/app/afa" --watch &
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
    test -z "$(find "$TMPDIR" -maxdepth 1 -name 'afa-input-*' -print -quit)"
    mv "$tmp/game/started" "$tmp/game/finished-$cycle"
    echo "Lifecycle $cycle passed"
done
