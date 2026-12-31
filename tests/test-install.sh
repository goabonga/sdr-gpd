#!/bin/sh
# SPDX-License-Identifier: MIT
# Copyright (c) 2026 Chris <goabonga@pm.me>

# Stage `make install` and check that it ships the binary and the manual page.
set -eu
stage=$(mktemp -d)
trap 'rm -rf "$stage"' EXIT
make --no-print-directory install DESTDIR="$stage" PREFIX=/usr >/dev/null
test -x "$stage/usr/bin/sdr"
page="$stage/usr/share/man/man1/sdr.1"
grep -q '^\.TH SDR 1 ' "$page"
grep -q '^\.SH "NAME"' "$page"
echo "install test passed"
