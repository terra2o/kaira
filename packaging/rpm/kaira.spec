# SPDX-FileCopyrightText: 2026 Muhammet Taha "terra2o" Kırçalı <terra2o@protonmail.com>
# SPDX-License-Identifier: GPL-3.0-or-later

Name:           kaira
Version:        0.105.0
Release:        1%{?dist}
Summary:        2D game engine with a Qt6 Widgets and KDE Frameworks editor

License:        GPL-3.0-or-later AND MIT
URL:            https://github.com/terra2o/kaira
Source0:        https://github.com/terra2o/kaira/archive/refs/tags/v%{version}.tar.gz

BuildRequires:  cmake >= 3.21
BuildRequires:  extra-cmake-modules
BuildRequires:  gcc-c++
BuildRequires:  ninja-build
BuildRequires:  SDL3-devel
BuildRequires:  vulkan-loader-devel
BuildRequires:  vulkan-headers
BuildRequires:  glslang
BuildRequires:  libxcb-devel
BuildRequires:  wayland-devel
BuildRequires:  glm-devel
BuildRequires:  Box2D-devel
BuildRequires:  freetype-devel
BuildRequires:  qt6-qtbase-devel
BuildRequires:  qt6-qtbase-private-devel
BuildRequires:  kf6-kcoreaddons-devel
BuildRequires:  kf6-ki18n-devel
BuildRequires:  kf6-kxmlgui-devel
BuildRequires:  kf6-kconfig-devel
BuildRequires:  kf6-kconfigwidgets-devel
BuildRequires:  kf6-kwidgetsaddons-devel
BuildRequires:  kf6-kio-devel
BuildRequires:  kf6-kcrash-devel
BuildRequires:  kf6-knotifications-devel
BuildRequires:  kf6-kiconthemes-devel
BuildRequires:  kf6-kcolorscheme-devel
BuildRequires:  kf6-ktexteditor-devel
BuildRequires:  kf6-threadweaver-devel
BuildRequires:  kf6-kfilemetadata-devel
BuildRequires:  kf6-karchive-devel
BuildRequires:  kf6-kdoctools-devel

Requires:       glslang
Requires:       vulkan-loader
Requires:       hicolor-icon-theme

%description
Kaira pairs a native Qt6 Widgets and KDE Frameworks 6 editor with a pure
C++20 SDL3 and Vulkan 2D runtime. Exported games do not depend on Qt or
KDE Frameworks.

%prep
%autosetup -n %{name}-%{version}

%build
cmake -S . -B build -G Ninja \
    -DCMAKE_BUILD_TYPE=Release \
    -DCMAKE_INSTALL_PREFIX=%{_prefix} \
    -DKAIRA_BUILD_EDITOR=ON \
    -DKAIRA_BUILD_TOOLS=ON \
    -DKAIRA_BUILD_RUNTIME_RUNNER=ON \
    -DKAIRA_BUILD_TESTS=OFF
cmake --build build %{?_smp_mflags}

%install
DESTDIR=%{buildroot} cmake --install build

%files
%license LICENSE LICENSES/*
%doc README.md
%{_bindir}/kaira_editor
%{_bindir}/kaira_export
%{_bindir}/kaira_asset_pipeline
%{_bindir}/kaira_runtime_runner
%{_datadir}/applications/io.github.terra2o.kaira.desktop
%{_datadir}/metainfo/io.github.terra2o.kaira.metainfo.xml
%{_datadir}/knotifications6/kaira_editor.notifyrc
%{_datadir}/icons/hicolor/scalable/apps/io.github.terra2o.kaira.svg
%{_datadir}/doc/HTML/en/kaira

%changelog
* Fri Jan 01 2027 M. Taha "terra2o" Kircali <terra2o@protonmail.com> - 0.105.0-1
- Add native RPM packaging and editor update support
