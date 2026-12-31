#!/usr/bin/env bash
# SPDX-License-Identifier: MIT
# Copyright (c) 2026 Chris <goabonga@pm.me>

# Install the pinned ctui source for the Arch Linux CI containers.
set -euo pipefail
work=$(mktemp -d)
trap 'rm -rf "$work"' EXIT
curl --fail --location --silent --show-error \
  https://github.com/goabonga/ctui/archive/refs/tags/v0.2.0.tar.gz \
  --output "$work/ctui.tar.gz"
printf '%s  %s\n' \
  3340572e8dae1771c8af9b4c65495a418c83af63493dfabe63aeb4eb6149ab6e \
  "$work/ctui.tar.gz" | sha256sum --check
tar -xzf "$work/ctui.tar.gz" -C "$work"
make -C "$work/ctui-0.2.0" install PREFIX="${PREFIX:-/usr}"
