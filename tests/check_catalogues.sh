#!/bin/sh
# SPDX-FileCopyrightText: 2026 KDeck contributors
# SPDX-License-Identifier: BSD-3-Clause
#
# Every language under po/ must have a translation for every message in the sources: the template is extracted afresh and compared
# (msgcmp), and a translation left "fuzzy" (a guess by msgmerge that nobody checked) or untranslated is a failure too.
#
#   sh tests/check_catalogues.sh <source dir> <scratch dir>
#
# A new text in the sources fails this test until the catalogues are brought up to date (docs/translating.md). Skipped (exit 77) when
# the gettext tools are not installed.
set -e
src="$1"
tmp="$2"
for tool in xgettext msgcmp msgfmt msgattrib; do
    command -v "$tool" >/dev/null 2>&1 || { echo "SKIP: $tool is not installed"; exit 77; }
done
mkdir -p "$tmp"
sh "$src/po/extract-messages.sh" "$tmp/kdeck.pot" 2>/dev/null
status=0
for po in "$src"/po/*/kdeck.po; do
    [ -e "$po" ] || continue
    lang=$(basename "$(dirname "$po")")
    if ! msgcmp --use-untranslated "$po" "$tmp/kdeck.pot" 2>"$tmp/$lang.cmp"; then
        echo "FAIL: $lang is behind the sources: a message is missing or still a guess (run msgmerge, see docs/translating.md):"
        head -n 20 "$tmp/$lang.cmp"
        status=1
    fi
    if ! msgfmt --check --check-format -o /dev/null "$po" 2>"$tmp/$lang.fmt"; then
        echo "FAIL: $lang is not a valid catalogue:"
        head -n 20 "$tmp/$lang.fmt"
        status=1
    fi
    fuzzy=$(msgattrib --only-fuzzy "$po" | grep -c '^msgid ' || true)
    untranslated=$(msgattrib --untranslated "$po" | grep -c '^msgid ' || true)
    # msgattrib counts the header entry (msgid "") as one when it has no translation; it has, so it is not counted
    if [ "$fuzzy" -ne 0 ] || [ "$untranslated" -ne 0 ]; then
        echo "FAIL: $lang has $fuzzy fuzzy and $untranslated untranslated messages"
        status=1
    fi
    obsolete=$(msgattrib --only-obsolete "$po" | grep -c '^#~ msgid' || true)
    if [ "$obsolete" -ne 0 ]; then
        echo "FAIL: $lang keeps $obsolete messages that the sources no longer have (msgattrib --no-obsolete)"
        status=1
    fi
done
[ "$status" -eq 0 ] && echo "PASS: every catalogue is complete"
exit $status
