#!/usr/bin/env bash
#
# build-deb.sh - gera o pacote Debian do MicCast (servidor do microfone + gravação no PC)
#
# Instala em /usr (binário, entrada .desktop, ícone e manuais em inglês e português).
# Não mexe nas configurações do usuário (~/.config/MicCast/).
#
# Uso:  packaging/build-deb.sh            -> dist/miccast_<versão>-<revisão>_<arq>.deb
#       REVISION=2 packaging/build-deb.sh
#
# Instalar:    sudo apt install ./dist/miccast_<versão>-<revisão>_<arq>.deb
# Desinstalar: sudo apt remove miccast

set -euo pipefail
umask 022   # o dpkg-deb exige 0755 nas pastas do pacote

ROOT="$(cd "$(dirname "${BASH_SOURCE[0]}")/.." && pwd)"
BUILD="${ROOT}/build-deb"
STAGE="${BUILD}/stage"
DIST="${ROOT}/dist"
PKG="miccast"
VERSION="$(sed -n 's/^project(miccast VERSION \([^ ]*\) .*/\1/p' "${ROOT}/CMakeLists.txt")"
REVISION="${REVISION:-1}"
ARCH="$(dpkg --print-architecture)"
DEBVERSION="${VERSION}-${REVISION}"
DEBFILE="${DIST}/${PKG}_${DEBVERSION}_${ARCH}.deb"

echo "-- Traduções"
python3 "${ROOT}/tools/gerar_traducao.py"

echo "-- Compilando ${PKG} ${DEBVERSION} (${ARCH})"
cmake -S "${ROOT}" -B "${BUILD}" -DCMAKE_BUILD_TYPE=Release -DCMAKE_INSTALL_PREFIX=/usr > /dev/null
cmake --build "${BUILD}" -j "$(nproc)"
# teste rápido: a ajuda nas duas línguas (sem tela)
env -u DISPLAY -u WAYLAND_DISPLAY MICCAST_IDIOMA=en "${BUILD}/miccast" --help | grep -q -- "--record" \
    || { echo "erro: teste da ajuda em inglês falhou"; exit 1; }
env -u DISPLAY -u WAYLAND_DISPLAY MICCAST_IDIOMA=pt "${BUILD}/miccast" --help | grep -q -- "--gravar" \
    || { echo "erro: teste da ajuda em português falhou"; exit 1; }

echo "-- Montando"
rm -rf "${STAGE}"
DESTDIR="${STAGE}" cmake --install "${BUILD}" > /dev/null
strip --strip-unneeded "${STAGE}/usr/bin/miccast"
gzip -9n "${STAGE}/usr/share/man/man1/miccast.1" "${STAGE}/usr/share/man/pt_BR/man1/miccast.1"

DOC="${STAGE}/usr/share/doc/${PKG}"
mkdir -p "${DOC}"
cp "${ROOT}/../README.md" "${DOC}/"
cat > "${DOC}/copyright" << EOF2
Format: https://www.debian.org/doc/packaging-manuals/copyright-format/1.0/
Upstream-Name: MicCast
Source: https://github.com/alexandreafz/MicCast

Files: *
Copyright: $(date +%Y) Alexandre Ferreira <alexandreafz@users.noreply.github.com>
License: MIT

License: MIT
 Permission is hereby granted, free of charge, to any person obtaining a copy
 of this software and associated documentation files (the "Software"), to deal
 in the Software without restriction, including without limitation the rights
 to use, copy, modify, merge, publish, distribute, sublicense, and/or sell
 copies of the Software, and to permit persons to whom the Software is
 furnished to do so, subject to the following conditions:
 .
 The above copyright notice and this permission notice shall be included in all
 copies or substantial portions of the Software.
 .
 THE SOFTWARE IS PROVIDED "AS IS", WITHOUT WARRANTY OF ANY KIND, EXPRESS OR
 IMPLIED, INCLUDING BUT NOT LIMITED TO THE WARRANTIES OF MERCHANTABILITY,
 FITNESS FOR A PARTICULAR PURPOSE AND NONINFRINGEMENT.
EOF2
gzip -9n -c > "${DOC}/changelog.gz" << EOF2
${PKG} (${DEBVERSION}) unstable; urgency=low

  * Pacote gerado por packaging/build-deb.sh.

 -- Alexandre Ferreira <alexandreafz@users.noreply.github.com>  $(date -R)
EOF2

# dependências das bibliotecas compartilhadas
SHLIBDIR="$(mktemp -d)"
mkdir -p "${SHLIBDIR}/debian"
printf "Source: %s\n\nPackage: %s\nArchitecture: any\n" "${PKG}" "${PKG}" > "${SHLIBDIR}/debian/control"
DEPENDS="$(cd "${SHLIBDIR}" && dpkg-shlibdeps -O "${STAGE}/usr/bin/miccast" 2>/dev/null | \
             sed -n 's/^shlibs:Depends=//p')"
rm -rf "${SHLIBDIR}"
[[ -n "${DEPENDS}" ]] || { echo "erro: dpkg-shlibdeps não achou as dependências"; exit 1; }

INSTALLED_SIZE="$(du -sk --exclude=DEBIAN "${STAGE}" | cut -f1)"
mkdir -p "${STAGE}/DEBIAN"
cat > "${STAGE}/DEBIAN/control" << EOF2
Package: ${PKG}
Version: ${DEBVERSION}
Architecture: ${ARCH}
Maintainer: Alexandre Ferreira <alexandreafz@users.noreply.github.com>
Section: sound
Priority: optional
Installed-Size: ${INSTALLED_SIZE}
Depends: ${DEPENDS}, pulseaudio-utils
Recommends: qt6-translations-l10n
Homepage: https://github.com/alexandreafz/MicCast
Description: Stream the PC microphone to your phone and record it
 MicCast runs in the system tray and streams this computer's microphone to
 the MicCast Android app over the local network or Tailscale. From the phone
 you can listen, change the microphone gain and record (WAV or Opus).
 .
 It also records on the PC, with an optional low-noise filter (wind, air,
 rumble) and hiss reducer, and can be controlled from the command line
 (--record, --status, --gain, --filter, --denoise).
 .
 Interface in English or Brazilian Portuguese, following the system language.
EOF2

mkdir -p "${DIST}"
dpkg-deb --root-owner-group -Zxz --build "${STAGE}" "${DEBFILE}" > /dev/null
echo "-- Pacote: ${DEBFILE}"
dpkg-deb --info "${DEBFILE}" | sed -n '/Package:/,/Description:/p'
echo
echo "Instalar:    sudo apt install ${DEBFILE}"
echo "Desinstalar: sudo apt remove ${PKG}"
