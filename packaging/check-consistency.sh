#!/bin/sh
# SPDX-FileCopyrightText: 2026 Erico Mendonca
# SPDX-License-Identifier: CC0-1.0
# Checks that every packaging file agrees with the project version and that debian.tar.xz matches packaging/debian/.
# Usage: check-consistency.sh SOURCE_DIR
set -u
src=${1:?usage: check-consistency.sh SOURCE_DIR}
cd "$src" || exit 2
fail=0
bad() { echo "MISMATCH: $*" >&2; fail=1; }

want=$(sed -n 's/^project(kdeck VERSION \([0-9.]*\).*/\1/p' CMakeLists.txt)
[ -n "$want" ] || { echo "cannot read the project version" >&2; exit 2; }

check() { # description, value found
    [ "$2" = "$want" ] || bad "$1 says '$2', the project version is $want"
}
check "src/kcm/kcm_kdeck.json" "$(sed -n 's/.*"Version": "\([0-9.]*\)".*/\1/p' src/kcm/kcm_kdeck.json)"
check "packaging/kdeck.spec" "$(sed -n 's/^Version: *\([0-9.]*\)$/\1/p' packaging/kdeck.spec)"
check "packaging/kdeck.dsc"          "$(sed -n 's/^Version: \([0-9.]*\)-1$/\1/p' packaging/kdeck.dsc)"
check "packaging/PKGBUILD"           "$(sed -n 's/^pkgver=\([0-9.]*\)$/\1/p' packaging/PKGBUILD)"
check "packaging/debian/changelog"   "$(sed -n '1s/^kdeck (\([0-9.]*\)-1).*/\1/p' packaging/debian/changelog)"
check "the first <release> in the AppStream metadata" "$(sed -n 's/.*<release version="\([0-9.]*\)".*/\1/p' data/org.kde.kdeck.metainfo.xml | head -1)"
check "the revision in packaging/_service (it must name the release tag, or a rebuild would package newer code under this version)" "$(sed -n 's/.*<param name="revision">v\([0-9.]*\)<\/param>.*/\1/p' packaging/_service)"
check "the first release in CHANGELOG.md" "$(sed -n 's/^## \[\([0-9][0-9.]*\)\].*/\1/p' CHANGELOG.md | head -1)"
check "the first entry in packaging/kdeck.changes" "$(sed -n 's/^- Update to \([0-9.]*\):.*/\1/p' packaging/kdeck.changes | head -1)"

# the mute keys run wpctl and listen with pactl: every packaging must at least recommend the packages that have them
grep -q '^Recommends:[[:space:]]*wireplumber' packaging/kdeck.spec || bad "packaging/kdeck.spec does not recommend wireplumber (wpctl)"
grep -q '^Recommends:[[:space:]]*pulseaudio-utils' packaging/kdeck.spec || bad "packaging/kdeck.spec does not recommend pulseaudio-utils (pactl)"
awk '/^Recommends:/{f=1} f{print} /^Description:/{f=0}' packaging/debian/control | grep -q wireplumber || bad "packaging/debian/control does not recommend wireplumber (wpctl)"
awk '/^Recommends:/{f=1} f{print} /^Description:/{f=0}' packaging/debian/control | grep -q pulseaudio-utils || bad "packaging/debian/control does not recommend pulseaudio-utils (pactl)"
grep -q "wireplumber:" packaging/PKGBUILD || bad "packaging/PKGBUILD does not list wireplumber (wpctl) as optional"
grep -q "libpulse:" packaging/PKGBUILD || bad "packaging/PKGBUILD does not list libpulse (pactl) as optional"

# OBS installs what the .dsc lists, then dpkg-checkbuilddeps checks debian/control: they must name the same packages
deps() { tr '\n' ' ' | sed 's/^ *//; s/  */ /g' | tr ',' '\n' | sed 's/^ *//; s/ *$//' | grep -v '^$' | sort; }
ctl=$(awk '/^Build-Depends:/{f=1; sub(/^Build-Depends:/,""); print; next} f&&/^[ \t]/{print; next} {f=0}' packaging/debian/control | deps)
dsc=$(sed -n 's/^Build-Depends://p' packaging/kdeck.dsc | deps)
[ "$ctl" = "$dsc" ] || bad "Build-Depends in packaging/kdeck.dsc and packaging/debian/control differ: $(printf '%s\n%s\n' "$ctl" "$dsc" | sort | uniq -u | tr '\n' ' ')"

# debian.tar.xz must hold exactly what packaging/debian/ holds
tmp=$(mktemp -d)
trap 'rm -rf "$tmp"' EXIT
if tar -C "$tmp" -xJf packaging/debian.tar.xz 2>/dev/null; then
    diff -r "$tmp/debian" packaging/debian >/dev/null 2>&1 || bad "packaging/debian.tar.xz differs from packaging/debian/ (run packaging/make-debian-tarball.sh)"
else
    bad "packaging/debian.tar.xz is missing or unreadable (run packaging/make-debian-tarball.sh)"
fi
[ $fail -eq 0 ] && echo "packaging is consistent at version $want"
exit $fail
