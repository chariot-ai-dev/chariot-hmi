#!/usr/bin/env bash
# gen_code.sh: the code artheia generates from system/display/package.art (display/lib, proto/).
#   tools/gen_code.sh <chariot-contracts checkout> [--check]
# The generated files are tracked: consumers fetch this repository at a commit and cannot run code generation.
# --check: compare with what is in the tree. Needs `artheia` on the PATH (ARTHEIA overrides it).
set -euo pipefail
[ $# -ge 1 ] || { sed -n 2,5p "$0"; exit 2; }
CONTRACTS="$(cd "$1" && pwd)"; CHECK="${2:-}"
PKG="$(cd "$(dirname "$0")/.." && pwd)"
T="$(mktemp -d)"; trap 'rm -rf "$T"' EXIT
mkdir -p "$T/system" "$T/display/impl"
cp -r "$PKG/system/display" "$T/system/display"
cp "$PKG/MODULE.bazel" "$T/"          # the generator reads from it which labels are another module's
ln -s "$CONTRACTS/system/drive" "$T/system/drive"
# the generator writes workspace-relative labels, so it runs in the root
(cd "$T" && ${ARTHEIA:-artheia} gen-fc-lib system/display/package.art --out display --proto-out proto --ns ara::display)
if [ "$CHECK" = --check ]; then diff -r "$T/display/lib" "$PKG/display/lib"; diff -r "$T/proto/system/display" "$PKG/proto/system/display"; echo "generated code is current"
else rm -rf "$PKG/display/lib" "$PKG/proto/system/display"; mkdir -p "$PKG/proto/system"; cp -r "$T/display/lib" "$PKG/display/lib"; cp -r "$T/proto/system/display" "$PKG/proto/system/display"; fi
if [ ! -e "$PKG/display/impl/ChairDisplay_handlers.cc" ]; then cp "$T"/display/impl/* "$PKG/display/impl/"; fi
