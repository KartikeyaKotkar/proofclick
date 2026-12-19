#!/usr/bin/env bash
set -euo pipefail

VERSION="${1:?usage: make-deb.sh <version>}"
VERSION="${VERSION#v}"
# Debian versions cannot start with non-digits; map e.g. 0.1.0-beta.2 -> 0.1.0~beta.2
DEB_VERSION="${VERSION//-/\~}"
ARCH="$(dpkg --print-architecture)"
STAGE="build/deb-root"
OUT="build/proofclick_${DEB_VERSION}_${ARCH}.deb"

rm -rf "$STAGE"
make install install-ui DESTDIR="$PWD/$STAGE" PREFIX=/usr

mkdir -p "$STAGE/DEBIAN"
cat > "$STAGE/DEBIAN/control" <<EOF
Package: proofclick
Version: $DEB_VERSION
Section: utils
Priority: optional
Architecture: $ARCH
Maintainer: Kartikeya Kotkar <https://github.com/KartikeyaKotkar/proofclick>
Depends: libwayland-client0, libsodium23 | libsodium26, libcanberra0, libcanberra-pulse | libcanberra-gstreamer, libx11-6, libxfixes3
Recommends: libgtk-4-1
Description: Hear when your Wayland clipboard text changes
 ProofClick plays a 45 ms mechanical snap when readable clipboard text
 changes on Wayland compositors supporting ext-data-control-v1.
 Includes both the headless daemon (proofclick) and GTK4 control UI (proofclick-ui).
EOF

dpkg-deb --build --root-owner-group "$STAGE" "$OUT"
echo "Built $OUT"
