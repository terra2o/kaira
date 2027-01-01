#!/usr/bin/env bash
# SPDX-FileCopyrightText: 2026 Muhammet Taha "terra2o" Kırçalı <terra2o@protonmail.com>
# SPDX-License-Identifier: GPL-3.0-or-later

set -euo pipefail

if [[ $# -lt 3 ]]; then
    echo "Usage: $0 <staging-root> <version> <output-deb> [arch]" >&2
    exit 1
fi

STAGING_ROOT="$(realpath "$1")"
VERSION="$2"
OUTPUT_DEB="$3"
ARCH="${4:-$(dpkg --print-architecture)}"

if [[ ! -d "${STAGING_ROOT}/usr/bin" ]]; then
    echo "error: expected staged binaries under ${STAGING_ROOT}/usr/bin" >&2
    exit 1
fi

WORK_DIR="$(mktemp -d)"
trap 'rm -rf "${WORK_DIR}"' EXIT

PKG_ROOT="${WORK_DIR}/pkg"
cp -a "${STAGING_ROOT}" "${PKG_ROOT}"
mkdir -p "${PKG_ROOT}/DEBIAN"

# dpkg-shlibdeps expects a debian/control file in the current directory
SHLIB_WORK="${WORK_DIR}/shlibdeps"
mkdir -p "${SHLIB_WORK}/debian"
cat > "${SHLIB_WORK}/debian/control" <<'EOF'
Source: kaira
Section: devel
Priority: optional
Maintainer: M. Taha "terra2o" Kircali <terra2o@protonmail.com>

Package: kaira
Architecture: any
EOF

BINARIES=()
for bin_name in kaira_editor kaira_export kaira_asset_pipeline kaira_runtime_runner; do
    if [[ -f "${PKG_ROOT}/usr/bin/${bin_name}" ]]; then
        BINARIES+=("${PKG_ROOT}/usr/bin/${bin_name}")
    fi
done

if [[ ${#BINARIES[@]} -eq 0 ]]; then
    echo "error: no kaira executables found in ${PKG_ROOT}/usr/bin" >&2
    exit 1
fi

SHLIB_DEPS="$(
    cd "${SHLIB_WORK}"
    dpkg-shlibdeps -O "${BINARIES[@]}" | sed -n 's/^shlibs:Depends=//p'
)"

EXTRA_DEPS="glslang-tools"
if [[ -n "${SHLIB_DEPS}" ]]; then
    DEPENDS="${SHLIB_DEPS}, ${EXTRA_DEPS}"
else
    DEPENDS="${EXTRA_DEPS}"
fi

# compute installed size in KiB as required by Debian control format
INSTALLED_SIZE="$(du -sk --exclude=DEBIAN "${PKG_ROOT}" | cut -f1)"

cat > "${PKG_ROOT}/DEBIAN/control" <<EOF
Package: kaira
Version: ${VERSION}-1
Section: devel
Priority: optional
Architecture: ${ARCH}
Installed-Size: ${INSTALLED_SIZE}
Maintainer: M. Taha "terra2o" Kircali <terra2o@protonmail.com>
Homepage: https://github.com/terra2o/kaira
Depends: ${DEPENDS}
Recommends: breeze-icon-theme
Description: 2D game engine with a Qt6 Widgets and KDE Frameworks editor
 Kaira pairs a native Qt Widgets and KDE Frameworks 6 editor with a pure
 C++20 SDL3 and Vulkan 2D runtime so exported games have no Qt or KDE
 dependencies.
EOF

# clean out top-level docs copied for tarballs if present; place under /usr/share/doc/kaira
mkdir -p "${PKG_ROOT}/usr/share/doc/kaira"
for doc_file in LICENSE README.md; do
    if [[ -f "${PKG_ROOT}/${doc_file}" ]]; then
        mv "${PKG_ROOT}/${doc_file}" "${PKG_ROOT}/usr/share/doc/kaira/${doc_file}"
    fi
done
if [[ -d "${PKG_ROOT}/LICENSES" ]]; then
    rm -rf "${PKG_ROOT}/usr/share/doc/kaira/LICENSES"
    mv "${PKG_ROOT}/LICENSES" "${PKG_ROOT}/usr/share/doc/kaira/LICENSES"
fi

mkdir -p "$(dirname "${OUTPUT_DEB}")"
dpkg-deb --build --root-owner-group "${PKG_ROOT}" "${OUTPUT_DEB}"
echo "Built ${OUTPUT_DEB}"
