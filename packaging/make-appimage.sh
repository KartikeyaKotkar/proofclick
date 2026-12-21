#!/usr/bin/env bash
set -euo pipefail

APPDIR="$PWD/build/AppDir"
OUT="$PWD/build/proofclick-linux-x86_64.AppImage"
rm -rf "$APPDIR"

make install-portable install-ui DESTDIR="$APPDIR" PREFIX=/usr
cp packaging/proofclick.desktop "$APPDIR/proofclick.desktop"
rsvg-convert -w 256 -h 256 assets/proofclick.svg -o "$APPDIR/proofclick.png"
ln -s proofclick.png "$APPDIR/.DirIcon"

cat > "$APPDIR/AppRun" <<'EOF'
#!/usr/bin/env sh
HERE="$(dirname "$(readlink -f "$0")")"
export PATH="$HERE/usr/bin:$PATH"
if [ "${1:-}" = "--gtk" ]; then
  shift
  exec "$HERE/usr/bin/proofclick-ui-gtk" "$@"
fi
if [ "${1:-}" = "--cli" ]; then
  shift
  exec "$HERE/usr/bin/proofclick" "$@"
fi
exec "$HERE/usr/bin/proofclick-ui" "$@"
EOF
chmod +x "$APPDIR/AppRun"

TOOL="${APPIMAGETOOL:-appimagetool}"
ARCH=x86_64 "$TOOL" --no-appstream "$APPDIR" "$OUT"
echo "Built $OUT"
