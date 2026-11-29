#!/bin/sh
# Gera dist/miccast_<versão>_amd64.deb
# Uso: packaging/build-deb.sh [REVISION=N]
set -e
cd "$(dirname "$0")/.."
REVISION=${REVISION:-1}
VERSION="$(sed -n 's/^project(miccast VERSION \([0-9.]*\).*/\1/p' CMakeLists.txt)-$REVISION"

cmake -S . -B build -DCMAKE_BUILD_TYPE=Release >/dev/null
cmake --build build -j"$(nproc)"

PKG=build/pkg
rm -rf "$PKG"
mkdir -p "$PKG/DEBIAN" "$PKG/usr/bin" "$PKG/usr/share/applications" \
         "$PKG/usr/share/icons/hicolor/scalable/apps"
install -m755 -s build/miccast "$PKG/usr/bin/"
install -m644 miccast.desktop "$PKG/usr/share/applications/"
install -m644 resources/miccast.svg "$PKG/usr/share/icons/hicolor/scalable/apps/miccast.svg"

SIZE=$(du -sk "$PKG" | cut -f1)
cat > "$PKG/DEBIAN/control" <<CTRL
Package: miccast
Version: $VERSION
Architecture: amd64
Maintainer: Alexandre <alexanndre@gmail.com>
Installed-Size: $SIZE
Depends: libqt6widgets6, libqt6network6, libqt6svg6, pulseaudio-utils, libopus0, libogg0
Section: sound
Priority: optional
Description: Transmite o microfone para o celular (MicCast)
 Servidor de áudio com ícone na bandeja. O app MicCast do celular ouve o
 microfone deste computador pela rede local ou pelo Tailscale, ajusta a
 potência do microfone e grava o áudio.
CTRL

mkdir -p dist
dpkg-deb --root-owner-group --build "$PKG" "dist/miccast_${VERSION}_amd64.deb" >/dev/null
echo ">> pronto: dist/miccast_${VERSION}_amd64.deb"
