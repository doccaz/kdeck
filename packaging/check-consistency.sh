#!/bin/sh
# SPDX-FileCopyrightText: 2026 Erico Mendonca
# SPDX-License-Identifier: CC0-1.0
# Checks that every packaging file agrees with the project version.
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
check "the first <release> in the AppStream metadata" "$(sed -n 's/.*<release version="\([0-9.]*\)".*/\1/p' data/org.kde.kdeck.metainfo.xml | head -1)"
check "the first entry in packaging/kdeck.changes" "$(sed -n 's/^- Update to \([0-9.]*\):.*/\1/p' packaging/kdeck.changes | head -1)"
[ $fail -eq 0 ] && echo "packaging is consistent at version $want"
exit $fail
