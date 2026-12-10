#!/bin/sh
# SPDX-FileCopyrightText: 2026 Erico Mendonca
# SPDX-License-Identifier: CC0-1.0
# Regenerates packaging/debian.tar.xz from packaging/debian/ (OBS builds the Debian and Ubuntu packages from it).
# Run it whenever anything under packaging/debian changes; the packaging_consistency test fails if you forget.
set -eu
here=$(cd "$(dirname "$0")" && pwd)
tar --sort=name --owner=0 --group=0 --numeric-owner --mtime='2026-01-01 00:00:00 UTC' -C "$here" -cJf "$here/debian.tar.xz" debian
echo "wrote $here/debian.tar.xz"
