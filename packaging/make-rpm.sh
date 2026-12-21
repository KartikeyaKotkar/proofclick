#!/usr/bin/env bash
set -euo pipefail

VERSION="${1:?usage: make-rpm.sh <version>}"
VERSION="${VERSION#v}"
RPM_VERSION="${VERSION%%-*}"
RPM_RELEASE="1"
if [[ "$VERSION" == *-* ]]; then
  RPM_RELEASE="0.${VERSION#*-}"
  RPM_RELEASE="${RPM_RELEASE//-/.}"
fi

TOPDIR="$PWD/build/rpmbuild"
rm -rf "$TOPDIR"
mkdir -p "$TOPDIR"/{BUILD,RPMS,SOURCES,SPECS,SRPMS,BUILDROOT}

STAGE="$TOPDIR/STAGE"
make install-portable install-ui DESTDIR="$STAGE" PREFIX=/usr

cat > "$TOPDIR/SPECS/proofclick.spec" <<EOF
Name:           proofclick
Version:        $RPM_VERSION
Release:        $RPM_RELEASE%{?dist}
Summary:        Hear when your clipboard text changes
License:        MIT
URL:            https://github.com/KartikeyaKotkar/proofclick
Requires:       librsvg2, libcanberra-pulse

%description
ProofClick plays a 45 ms mechanical snap when readable clipboard text
changes on X11 or Wayland compositors with a data control protocol.

%install
cp -a "$STAGE"/* %{buildroot}/

%files
/usr/bin/proofclick
/usr/bin/proofclick-ui
/usr/bin/proofclick-ui-gtk
/usr/share/systemd/user/proofclick.service
/usr/share/applications/proofclick.desktop
/usr/share/icons/hicolor/scalable/apps/proofclick.svg
/usr/share/licenses/proofclick/LICENSE
/usr/share/licenses/proofclick/xdg-shell.xml
/usr/share/licenses/proofclick/ext-data-control-v1.xml
/usr/share/licenses/proofclick/wlr-data-control-unstable-v1.xml
EOF

rpmbuild --define "_topdir $TOPDIR" -bb "$TOPDIR/SPECS/proofclick.spec"
cp "$TOPDIR/RPMS"/*/*.rpm build/
echo "Built RPM(s) in build/:"
ls -lh build/*.rpm
