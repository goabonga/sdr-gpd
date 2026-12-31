#!/bin/sh
# SPDX-License-Identifier: MIT
# Copyright (c) 2026 Chris <goabonga@pm.me>

# Stage `make install` and check that it ships the programs, the service, the
# manual pages, the example configuration and the licence, then that
# `make uninstall` removes them.
set -eu
stage=$(mktemp -d)
trap 'rm -rf "$stage"' EXIT
make --no-print-directory install DESTDIR="$stage" PREFIX=/usr >/dev/null
test -x "$stage/usr/bin/sdr"
test -x "$stage/usr/bin/sdr-daemon"
unit="$stage/usr/lib/systemd/system/sdr-daemon.service"
grep -q '^ExecStart=/usr/bin/sdr-daemon --socket /run/sdr-gpd/sdr-daemon.sock --captures /var/lib/sdr-gpd/captures$' "$unit"
grep -q '^User=sdr-gpd$' "$unit"
grep -q '^CapabilityBoundingSet=$' "$unit"
grep -q '^DeviceAllow=char-usb_device rw$' "$unit"
if grep -q '@[A-Z]*@' "$unit"; then exit 1; fi
users="$stage/usr/lib/sysusers.d/sdr-gpd.conf"
grep -q '^u sdr-gpd ' "$users"
grep -q '^m sdr-gpd rtlsdr$' "$users"
rules="$stage/usr/lib/udev/rules.d/71-sdr-gpd.rules"
test "$(grep -c 'GROUP="sdr-gpd", MODE="0660"$' "$rules")" -eq 3
# Nothing gives a device to everybody.
if grep -q 'MODE="[0-7]*[1-7]"' "$rules"; then exit 1; fi
page="$stage/usr/share/man/man1/sdr.1"
grep -q '^\.TH SDR 1 ' "$page"
grep -q '^\.SH "NAME"' "$page"
page="$stage/usr/share/man/man8/sdr-daemon.8"
grep -q '^\.TH SDR\\-DAEMON 8 ' "$page"
grep -q '^\.SH "NAME"' "$page"
cmp -s examples/config.toml "$stage/usr/share/doc/sdr-gpd/config.toml"
cmp -s LICENSE "$stage/usr/share/licenses/sdr-gpd/LICENSE"
make --no-print-directory uninstall DESTDIR="$stage" PREFIX=/usr >/dev/null
test -z "$(find "$stage" -type f)"
echo "install test passed"
