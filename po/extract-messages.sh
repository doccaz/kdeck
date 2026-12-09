#!/bin/sh
# SPDX-FileCopyrightText: 2026 KDeck contributors
# SPDX-License-Identifier: BSD-3-Clause
#
# Writes the message template (default po/kdeck.pot) from every i18n() call in the C++ and QML sources.
#
#   sh po/extract-messages.sh [output.pot]
#
# A translator starts a language with   msginit -i po/kdeck.pot -l pt_BR -o po/pt_BR/kdeck.po   and an existing one is brought up to
# date with   msgmerge -U po/pt_BR/kdeck.po po/kdeck.pot . Every po/<language>/kdeck.po is compiled and installed by the build
# (ki18n_install), so nothing else has to be done to ship a translation. See docs/translating.md.
set -e
cd "$(dirname "$0")/.."
out="${1:-po/kdeck.pot}"

# the sources, in a fixed order so that the template does not change when nothing was translated differently
files=$(find src \( -name '*.cpp' -o -name '*.h' -o -name '*.qml' \) | LC_ALL=C sort)

# KDE's keywords: i18n, i18nc (a context), i18np (a plural), i18ncp (both), and their ki18n forms for strings that are filled in later
# shellcheck disable=SC2086
xgettext --from-code=UTF-8 -C -kde -ci18n \
    -ki18n:1 -ki18nc:1c,2 -ki18np:1,2 -ki18ncp:1c,2,3 \
    -kki18n:1 -kki18nc:1c,2 -kki18np:1,2 -kki18ncp:1c,2,3 \
    -kI18N_NOOP:1 -kI18N_NOOP2:1c,2 \
    --package-name=kdeck --msgid-bugs-address="https://github.com/doccaz/kdeck/issues" \
    -o "$out" $files
