#!/bin/sh
# This build's version, the same for the app, the control plane, machines and the package:
# <VERSION>.r<commits>.g<commit>, with .dirty for uncommitted changes. A higher r is newer.
set -eu
cd "$(dirname "$0")/.."
v="$(cat VERSION)"
if n="$(git rev-list --count HEAD 2>/dev/null)"; then
  v="$v.r$n.g$(git rev-parse --short=7 HEAD)"
  [ -z "$(git status --porcelain --untracked-files=no 2>/dev/null)" ] || v="$v.dirty"
fi
echo "$v"
