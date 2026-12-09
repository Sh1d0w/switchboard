#!/bin/sh
# Tests for scripts/pkgver.sh: the mapping, and (where pacman's vercmp is installed: Arch) that
# pacman orders the packages as SemVer orders the versions.
# Run: scripts/pkgver_test.sh  (prints one line per failure and a total; exit 1 on any failure)
set -eu
script="$(cd "$(dirname "$0")" && pwd)/pkgver.sh"
unset SB_VERSION
runs=0 fails=0

# expect VERSION PKGVER
expect() {
  runs=$((runs + 1))
  got=$(sh "$script" "$1" 2>/dev/null) || { fails=$((fails + 1)); echo "FAIL $1: exit $?"; return 0; }
  [ "$got" = "$2" ] || { fails=$((fails + 1)); echo "FAIL $1: got '$got', want '$2'"; }
}
# refuse VERSION
refuse() {
  runs=$((runs + 1)); rc=0
  out=$(sh "$script" "$1" 2>/dev/null) || rc=$?
  if [ "$rc" = 0 ] || [ -n "$out" ]; then fails=$((fails + 1)); echo "FAIL $1: not refused (exit $rc, '$out')"; fi
}

expect 1.0.0 1.0.0
expect 1.0.0-rc.1 1.0.0rc.1
expect 1.2.10-rc.12 1.2.10rc.12
expect 1.0.0-rc.1.dev.3+gabc1234 1.0.0rc.1.dev.3.gabc1234
expect 1.0.0-rc.1.dev.3+gabc1234.dirty 1.0.0rc.1.dev.3.gabc1234.dirty
expect 1.0.1-dev.5+gabc1234 1.0.1dev.5.gabc1234
expect 1.0.1-dev.5+gabc1234.dirty 1.0.1dev.5.gabc1234.dirty
expect 2.0.0-rc-x.1 2.0.0rc_x.1
refuse 1.0
refuse v1.0.0
refuse 1.0.0-1
refuse 1.0.0-0.rc
refuse ""
runs=$((runs + 1)); rc=0; sh "$script" 1.0.0 1.0.1 >/dev/null 2>&1 || rc=$?
[ "$rc" = 2 ] || { fails=$((fails + 1)); echo "FAIL two arguments: exit $rc, want 2"; }
# no argument: this build's version, SB_VERSION first
runs=$((runs + 1)); got=$(SB_VERSION=3.1.4-rc.2 sh "$script" 2>/dev/null) || got="exit $?"
[ "$got" = 3.1.4rc.2 ] || { fails=$((fails + 1)); echo "FAIL SB_VERSION without an argument: got '$got'"; }

# Ascending in SemVer: each must be older than the next for pacman too. The first is a package
# from before releases (the PKGBUILD's old Arch VCS form), which the first release must replace.
if command -v vercmp >/dev/null 2>&1; then
  prev=0.1.0.r133.g539a7c1
  for v in 0.1.1-dev.134+g1234567 0.1.1-dev.134+g1234567.dirty 1.0.0-rc.1 1.0.0-rc.1.dev.3+gabc1234 \
    1.0.0-rc.1.dev.3+gabc1234.dirty 1.0.0-rc.1.dev.10+g0001234 1.0.0-rc.2 1.0.0-rc.10 1.0.0 \
    1.0.1-dev.1+gfff1234 1.0.1-dev.12+g0001234 1.0.1-rc.1 1.0.1 1.1.0-dev.1+g1111111 1.1.0 2.0.0-rc.1 2.0.0; do
    runs=$((runs + 1))
    p=$(sh "$script" "$v")
    [ "$(vercmp "$prev" "$p")" = -1 ] || { fails=$((fails + 1)); echo "FAIL pacman doesn't order $prev before $p"; }
    prev=$p
  done
else
  echo "pkgver_test.sh: no vercmp (not Arch): pacman's order not checked"
fi

echo "pkgver_test.sh: $((runs - fails))/$runs passed"
[ "$fails" -eq 0 ]
