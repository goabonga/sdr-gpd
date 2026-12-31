#!/bin/sh
# SPDX-License-Identifier: MIT
# Copyright (c) 2026 Chris <goabonga@pm.me>

# Stage `make install` and check that it ships the binary and the manual page,
# then that `make uninstall` removes them.
set -eu
stage=$(mktemp -d)
trap 'rm -rf "$stage"' EXIT
make --no-print-directory install DESTDIR="$stage" PREFIX=/usr >/dev/null
test -x "$stage/usr/bin/sdr"
page="$stage/usr/share/man/man1/sdr.1"
grep -q '^\.TH SDR 1 ' "$page"
grep -q '^\.SH "NAME"' "$page"
make --no-print-directory uninstall DESTDIR="$stage" PREFIX=/usr >/dev/null
test ! -e "$stage/usr/bin/sdr"
test ! -e "$page"
echo "install test passed"
