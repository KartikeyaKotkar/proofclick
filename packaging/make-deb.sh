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
make install-portable install-ui DESTDIR="$PWD/$STAGE" PREFIX=/usr

mkdir -p "$STAGE/DEBIAN"
cat > "$STAGE/DEBIAN/control" <<EOF
Package: proofclick
Version: $DEB_VERSION
Section: utils
Priority: optional
Architecture: $ARCH
Maintainer: Kartikeya Kotkar <https://github.com/KartikeyaKotkar/proofclick>
Depends: libwayland-client0, libwayland-cursor0, libpng16-16t64 | libpng16-16, libxkbcommon0, libglib2.0-0t64 | libglib2.0-0, libcanberra0, libcanberra-pulse | libcanberra-gstreamer, libx11-6, libxfixes3, libgtk-3-0t64 | libgtk-3-0, librsvg2-common
Description: Hear when your clipboard text changes
 ProofClick plays a 45 ms mechanical snap when readable clipboard text
 changes on X11 or Wayland compositors with a data control protocol.
 Includes both the headless daemon (proofclick) and native controls with a GTK 3 accessibility option.
EOF

dpkg-deb --build --root-owner-group "$STAGE" "$OUT"
echo "Built $OUT"
