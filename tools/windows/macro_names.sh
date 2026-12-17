#!/usr/bin/env bash
# macro_names.sh: prints header code lines of jgrpp's HEAD that use a name windows.h makes a macro. A header carries it
# into network files, where only MSVC fails, after most of an hour.
set -euo pipefail

JGRPP=$(cd "$(dirname "$0")/../.." && pwd)/jgrpp
names='\b(near|far|NEAR|FAR|WINDING)\b'
git -C "$JGRPP" grep -nE "$names" HEAD -- 'src/*.h' ':!src/3rdparty' \
	| sed -E 's#//.*##; s#"[^"]*"##g' \
	| grep -E "^HEAD:[^:]+:[0-9]+:[[:space:]]*[^*/[:space:]].*$names" || true
