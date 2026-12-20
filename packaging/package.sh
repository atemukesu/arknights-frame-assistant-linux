#!/usr/bin/env bash
set -euo pipefail

VERSION=$(make --no-print-directory -s print-version)
export VERSION
make -j2 all
out=$(mktemp -d build/packages.XXXXXX)
for format in deb rpm archlinux; do
    nfpm package -f packaging/nfpm.yaml -p "$format" -t "$out/"
done

# Compare the actual payload of each package against the committed blob.
git show HEAD:wine/afa-touch.bin > "$out/afa-touch.bin"
for package in "$out"/*.deb "$out"/*.rpm "$out"/*.pkg.tar.zst; do
    case "$package" in
        *.deb) bsdtar -xOf "$package" 'data.tar.*' | bsdtar -xOf - '*/afa-touch.bin' ;;
        *) bsdtar -xOf "$package" '*/afa-touch.bin' ;;
    esac | cmp "$out/afa-touch.bin" -
done

cd "$out"
sha256sum *.deb *.rpm *.pkg.tar.zst > SHA256SUMS
sha256sum afa-touch.bin >> SHA256SUMS
echo "Packages verified in $out"
if [[ -n ${GITHUB_OUTPUT:-} ]]; then
    echo "dir=$out" >> "$GITHUB_OUTPUT"
fi
