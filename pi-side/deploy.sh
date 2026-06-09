#!/usr/bin/env bash
# deploy.sh — install face_state and alice_push_status onto a Pi.
#
# Usage:
#   ./deploy.sh                     # install into ~/bin (default)
#   PREFIX=/usr/local/bin ./deploy.sh   # install system-wide (needs sudo)
#
# Idempotent. Overwrites existing copies.

set -euo pipefail

HERE="$(cd "$(dirname "$0")" && pwd)"
PREFIX="${PREFIX:-$HOME/bin}"

mkdir -p "$PREFIX"

install -m 0755 "$HERE/face_state"        "$PREFIX/face_state"
install -m 0755 "$HERE/alice_push_status" "$PREFIX/alice_push_status"

echo "installed face_state and alice_push_status into $PREFIX"
echo "make sure $PREFIX is on your PATH"
