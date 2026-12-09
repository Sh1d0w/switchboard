#!/bin/sh
# pkgver.sh [VERSION]: the Arch package's pkgver for VERSION (default: this build's version,
# scripts/version.sh, which honours SB_VERSION). Used by the PKGBUILD and by the release workflow
# (the package's file name), so the two always agree.
#
# pkgver can't hold "-" or "+", and pacman orders versions its own way (vercmp). The mapping keeps
# pacman's order the same as SemVer's, so a release candidate sorts before its release, and a
# build from a checkout between two releases sorts between them:
#   1.0.0                          1.0.0
#   1.0.0-rc.1                     1.0.0rc.1          (letters after a number: older than 1.0.0)
#   1.0.0-rc.1.dev.3+gabc1234      1.0.0rc.1.dev.3.gabc1234
#   1.0.1-dev.5+gabc1234.dirty     1.0.1dev.5.gabc1234.dirty
# The first "-" is dropped, "+" becomes ".", any other "-" becomes "_". A pre-release must start
# with a letter (rc, dev): "1.0.0-1" would read as patch 01.
set -eu
dir=$(dirname "$0")
if [ $# -gt 1 ]; then
  echo "usage: pkgver.sh [VERSION]" >&2
  exit 2
elif [ $# = 1 ]; then
  [ -n "$1" ] || { echo "pkgver.sh: the version is empty" >&2; exit 2; }
  v=$(SB_VERSION=$1 "$dir/version.sh") # (refuses a version that isn't SemVer)
else
  v=$("$dir/version.sh")
fi
case $v in
  *-*)
    case ${v#*-} in
      [a-z]*) ;;
      *) echo "pkgver.sh: $v: a pre-release must start with a letter (like -rc.1)" >&2; exit 1 ;;
    esac
    ;;
esac
printf '%s\n' "$v" | sed 's/-//; s/+/./; s/-/_/g'
