#!/usr/bin/env bash
# licences.sh <package dir> <game commit> [commit of this repo]: every licence and credit the package's parts ask to travel with them.
# The game's Help window opens its own from the package's top folder. licences/ keeps the paths CREDITS.md names.
set -euo pipefail

ROOT=$(cd "$(dirname "$0")/.." && pwd)
JGRPP=$ROOT/jgrpp
pkg=$1 commit=$2 own_commit=${3:-HEAD}

mkdir -p "$pkg"
git -C "$JGRPP" archive "$commit" COPYING.md CREDITS.md README.md changelog.md known-bugs.md docs/fonts.md | tar -x -C "$pkg"

licences=$pkg/licences
mkdir -p "$licences"
git -C "$ROOT" archive "$own_commit" -- CREDITS.md COPYING '*/COPYING' 'art/*/CREDITS.txt' 'art/*/LICENSE*.txt' | tar -x -C "$licences"
# md5 and the OpenGL headers carry their licence in the source. Those of the Windows libraries come with the build.
git -C "$JGRPP" archive "$commit" -- 'src/3rdparty/*/LICEN[CS]E*' 'src/3rdparty/*/COPY*' src/3rdparty/md5/md5.h \
	src/3rdparty/opengl/khrplatform.h | tar -x -C "$licences"
# The system's base sets keep their readmes, which name the authors, apart from the sets. OpenSFX's tar holds its own.
bzcat /usr/share/doc/opengfx-*/README.md.bz2 > "$licences/OpenGFX readme.md"
bzcat /usr/share/doc/openmsx-*/readme.txt.bz2 > "$licences/OpenMSX readme.txt"
