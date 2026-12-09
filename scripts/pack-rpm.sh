#!/usr/bin/env bash
# Build a portable Nordstjernen RPM by repackaging the bundle that
# pack-linux.sh produces. The binary is already statically linked
# against the in-tree engine (Rust HTML and URL parsers, quickjs, wuffs); the RPM only
# needs to declare the dynamic GTK / curl / rsvg system deps, and rpm's
# auto-Requires picks those up from the binary's SONAMEs.
set -euo pipefail

ROOT=$(cd "$(dirname "$0")/.." && pwd)
VERSION=${VERSION:-$(grep -E "^[[:space:]]*version" "$ROOT/meson.build" | head -1 \
          | sed -E "s/.*version: '([^']+)'.*/\1/")}
ARCH=$(uname -m)
FSVERSION=${VERSION//\~/-}
FSVERSION=${FSVERSION//\//-}
RPMVERSION=${VERSION//[!A-Za-z0-9.]/.}
SLUG="nordstjernen-${FSVERSION}-linux-${ARCH}"
STAGE="$ROOT/dist/${SLUG}"

if ! command -v rpmbuild >/dev/null 2>&1; then
    echo "rpmbuild not found. Install it first:" >&2
    echo "    sudo zypper install rpm-build       # openSUSE" >&2
    echo "    sudo dnf install rpm-build          # Fedora/RHEL" >&2
    echo "    sudo apt install rpm                # Debian/Ubuntu (provides rpmbuild)" >&2
    exit 1
fi

if [ ! -x "$STAGE/nordstjernen" ]; then
    echo "Bundle not staged yet — running pack-linux.sh first."
    "$ROOT/scripts/pack-linux.sh"
fi

RPMTOP="$ROOT/dist/rpmbuild"
rm -rf "$RPMTOP"
mkdir -p "$RPMTOP"/{BUILD,BUILDROOT,RPMS,SOURCES,SPECS,SRPMS}

cp "$STAGE/nordstjernen" "$RPMTOP/SOURCES/"
cp "$STAGE/nordstjernen-renderer" "$RPMTOP/SOURCES/"
cp "$STAGE/nordstjernen-watchdog" "$RPMTOP/SOURCES/"
# All app + toolbar icons the UI and about: pages look up by name
# (nordstjernen-back, nordstjernen-reload, …) — not just the app icon.
( cd "$ROOT/data/icons/hicolor/scalable/apps" && \
  tar -czf "$RPMTOP/SOURCES/nordstjernen-icons.tar.gz" \
      nordstjernen*.svg nordstjernen.gif )
cp "$ROOT/data/nordstjernen.desktop" "$RPMTOP/SOURCES/"
cp "$ROOT/README.md" "$RPMTOP/SOURCES/"
cp "$ROOT/THIRD-PARTY-LICENSES.md" "$RPMTOP/SOURCES/"
cp "$ROOT/License.md" "$ROOT/COPYING" "$RPMTOP/SOURCES/"

# WebGPU: when pack-linux staged libwgpu_native.so, the binaries link it by its
# bare soname (DT_NEEDED=libwgpu_native.so), so the RPM must ship it under
# %{_libdir}/nordstjernen with an $ORIGIN rpath, exclude the auto-Requires on it
# (it is bundled, not a system package), and rely on rpm's auto-Provides from
# the bundled copy to satisfy the in-package reference.
WGPU_SOURCE=""
WGPU_EXCLUDE=""
WGPU_INSTALL=""
WGPU_FILES=""
if [ -e "$STAGE/libwgpu_native.so" ]; then
    cp -L "$STAGE/libwgpu_native.so" "$RPMTOP/SOURCES/libwgpu_native.so"
    WGPU_SOURCE="Source6:        libwgpu_native.so"
    WGPU_EXCLUDE='%global __requires_exclude ^libwgpu_native\.so.*$'
    WGPU_INSTALL='install -dm755 %{buildroot}%{_libdir}/nordstjernen
install -m644 %{SOURCE6} %{buildroot}%{_libdir}/nordstjernen/libwgpu_native.so
patchelf --set-rpath '\''$ORIGIN/../%{_lib}/nordstjernen'\'' %{buildroot}%{_bindir}/nordstjernen
patchelf --set-rpath '\''$ORIGIN/../%{_lib}/nordstjernen'\'' %{buildroot}%{_bindir}/nordstjernen-renderer'
    WGPU_FILES='%{_libdir}/nordstjernen/'
fi

# Audio playback helper, when SDL3 was available at build time. AutoReqProv
# picks up its libSDL3 SONAME as a Requires automatically.
AUDIO_SOURCE=""
AUDIO_INSTALL=""
AUDIO_FILES=""
if [ -x "$STAGE/nordstjernen-audio" ]; then
    cp "$STAGE/nordstjernen-audio" "$RPMTOP/SOURCES/"
    AUDIO_SOURCE="Source7:        nordstjernen-audio"
    AUDIO_INSTALL='install -m755 %{SOURCE7} %{buildroot}%{_bindir}/nordstjernen-audio'
    AUDIO_FILES='%{_bindir}/nordstjernen-audio'
fi

DATA_SOURCE=""
DATA_INSTALL=""
DATA_FILES=""
DATA_DIRS=""
for d in i18n pdfjs; do
    [ -d "$STAGE/share/nordstjernen/$d" ] && DATA_DIRS="$DATA_DIRS $d"
done
if [ -n "$DATA_DIRS" ]; then
    tar -C "$STAGE/share/nordstjernen" -czf "$RPMTOP/SOURCES/nordstjernen-data.tar.gz" $DATA_DIRS
    DATA_SOURCE="Source10:       nordstjernen-data.tar.gz"
    DATA_INSTALL='tar -xzf %{SOURCE10} -C %{buildroot}%{_datadir}/nordstjernen'
    for d in $DATA_DIRS; do
        DATA_FILES="${DATA_FILES:+$DATA_FILES
}%{_datadir}/nordstjernen/$d/"
    done
fi

SPEC="$RPMTOP/SPECS/nordstjernen.spec"
cat > "$SPEC" <<SPEC_EOF
Name:           nordstjernen
Version:        ${RPMVERSION}
Release:        1%{?dist}
Summary:        Nordstjernen Web Browser — a small, hand-written web browser

License:        LicenseRef-NSL-1.0 OR GPL-3.0-or-later
URL:            https://nordstjernen.org
BuildArch:      ${ARCH}

Source0:        nordstjernen
Source1:        nordstjernen-icons.tar.gz
Source2:        nordstjernen.desktop
Source3:        README.md
Source4:        THIRD-PARTY-LICENSES.md
Source5:        nordstjernen-renderer
Source10:       nordstjernen-watchdog
Source8:        License.md
Source9:        COPYING
${AUDIO_SOURCE}
${WGPU_SOURCE}
${DATA_SOURCE}

AutoReqProv:    yes
${WGPU_EXCLUDE}

%define debug_package %{nil}
%global __strip /bin/true
%global __os_install_post %{nil}

%description
Nordstjernen is a small, free software web browser written in C with
GTK 4 and libcurl. The HTML parser, CSS engine, layout, paint and
JavaScript glue are the project's own — no third-party browser
engine is used. SVG images are rendered in-engine.

%prep
# nothing to prep; binary is prebuilt

%build
# nothing to build; binary is prebuilt

%install
rm -rf %{buildroot}
install -dm755 %{buildroot}%{_bindir}
install -dm755 %{buildroot}%{_datadir}/icons/hicolor/scalable/apps
install -dm755 %{buildroot}%{_datadir}/applications
install -dm755 %{buildroot}%{_docdir}/nordstjernen
install -dm755 %{buildroot}%{_datadir}/nordstjernen

install -m755 %{SOURCE0} %{buildroot}%{_bindir}/nordstjernen
install -m755 %{SOURCE5} %{buildroot}%{_bindir}/nordstjernen-renderer
install -m755 %{SOURCE10} %{buildroot}%{_bindir}/nordstjernen-watchdog
tar -xzf %{SOURCE1} -C %{buildroot}%{_datadir}/icons/hicolor/scalable/apps
chmod 644 %{buildroot}%{_datadir}/icons/hicolor/scalable/apps/nordstjernen*
# Install under the app-id name so Wayland compositors can match the
# window (StartupWMClass=org.nordstjernen.WebBrowser) to its desktop file.
install -m644 %{SOURCE2} %{buildroot}%{_datadir}/applications/org.nordstjernen.WebBrowser.desktop
install -m644 %{SOURCE3} %{buildroot}%{_docdir}/nordstjernen/
install -m644 %{SOURCE4} %{buildroot}%{_docdir}/nordstjernen/
install -m644 %{SOURCE8} %{buildroot}%{_datadir}/nordstjernen/
install -m644 %{SOURCE9} %{buildroot}%{_datadir}/nordstjernen/
${AUDIO_INSTALL}
${WGPU_INSTALL}
${DATA_INSTALL}

%files
%license %{_datadir}/nordstjernen/License.md
%license %{_datadir}/nordstjernen/COPYING
%{_bindir}/nordstjernen
%{_bindir}/nordstjernen-renderer
%{_bindir}/nordstjernen-watchdog
%{_datadir}/icons/hicolor/scalable/apps/nordstjernen*
%{_datadir}/applications/org.nordstjernen.WebBrowser.desktop
%{_docdir}/nordstjernen/
${AUDIO_FILES}
${WGPU_FILES}
${DATA_FILES}

%post
if command -v gtk-update-icon-cache >/dev/null 2>&1; then
    gtk-update-icon-cache -q -t %{_datadir}/icons/hicolor || :
fi
if command -v update-desktop-database >/dev/null 2>&1; then
    update-desktop-database -q %{_datadir}/applications || :
fi
if command -v update-alternatives >/dev/null 2>&1; then
    update-alternatives --remove internet-browser %{_bindir}/nordstjernen \\
        >/dev/null 2>&1 || :
    update-alternatives --install %{_bindir}/open-browser-nordstjernen open-browser-nordstjernen \\
        %{_bindir}/nordstjernen 60 || :
fi

%postun
if [ "\$1" = 0 ] && command -v update-alternatives >/dev/null 2>&1; then
    update-alternatives --remove open-browser-nordstjernen %{_bindir}/nordstjernen || :
fi
if command -v gtk-update-icon-cache >/dev/null 2>&1; then
    gtk-update-icon-cache -q -t %{_datadir}/icons/hicolor || :
fi
if command -v update-desktop-database >/dev/null 2>&1; then
    update-desktop-database -q %{_datadir}/applications || :
fi

%changelog
* $(date "+%a %b %d %Y") ${NS_PACKAGER:-Andreas Røsdal} - ${RPMVERSION}-1
- Prebuilt binary repackaged as an RPM.
SPEC_EOF

"$ROOT/scripts/check-no-profile-data.sh" "$STAGE"
rpmbuild --define "_topdir $RPMTOP" -bb "$SPEC"

RPMFILE=$(find "$RPMTOP/RPMS" -name "nordstjernen-${RPMVERSION}-*.rpm" -print -quit)
if [ -z "$RPMFILE" ]; then
    echo "rpmbuild produced no .rpm — see $RPMTOP/BUILD for details." >&2
    exit 1
fi

cp "$RPMFILE" "$ROOT/dist/"
FINAL="$ROOT/dist/$(basename "$RPMFILE")"

echo
echo "Built: $FINAL ($(du -h "$FINAL" | cut -f1))"
echo
echo "Inspect: rpm -qpi $FINAL"
echo "Deps:    rpm -qpR $FINAL"
echo "Install: sudo rpm -i $FINAL    (or: sudo dnf install $FINAL)"
