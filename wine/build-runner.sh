#!/usr/bin/env bash
set -euo pipefail
if [[ $# != 3 ]]; then
    echo "Usage: bash wine/build-runner.sh WINE_SOURCE DW_PROTON NEW_RUNNER" >&2
    exit 2
fi
here=$(cd "$(dirname "$0")" && pwd)
src=$(realpath "$1")
base=$(realpath "$2")
dest=$(realpath -m "$3")
[[ ! -e $dest && ! -L $3 && $dest != "$base"/* ]] || { echo "Choose a new output directory" >&2; exit 1; }
grep -qx '1790724403 dwproton-11.0-14' "$base/version" || { echo "Unexpected DW-Proton build" >&2; exit 1; }
[[ $(git -C "$src" rev-parse HEAD) == 957ac7cfa4f533fe995b3cccdddf9646b25f16f0 ]] || exit 1
(
    cd "$src"
    export XDG_CACHE_HOME="$src/.cache"
    git apply "$here/afa-touch.patch"
    ./autogen.sh
    ./configure --disable-tests --enable-win64 --without-x --without-wayland --without-freetype \
        --without-vulkan --without-alsa --without-pulse --without-gstreamer --without-cups \
        --without-dbus --without-gnutls --without-opengl --without-oss --without-pcap \
        --without-sane --without-usb --without-v4l2 --without-capi --without-coreaudio \
        --without-gphoto --without-pcsclite --without-udev --without-unwind --without-fontconfig \
        --without-netapi --without-krb5 --without-sdl --without-inotify
    make -j8 dlls/user32/x86_64-windows/user32.dll
)
mkdir "$dest"
rsync -a --exclude=/.protonplus --exclude=/__pycache__ --exclude=/compatibilitytool.vdf "$base/" "$dest/"
install -m 555 "$src/dlls/user32/x86_64-windows/user32.dll" "$dest/files/lib/wine/x86_64-windows/user32.dll"
sed 's/DW-Proton Latest/DW-Proton-AFA-Touch/g' "$base/compatibilitytool.vdf" | tee "$dest/compatibilitytool.vdf"
install -m 644 "$here/afa-touch.patch" "$here/README.md" "$here/build-runner.sh" "$src/COPYING.LIB" -D -t "$dest/afa-touch"
