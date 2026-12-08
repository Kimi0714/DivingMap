#!/usr/bin/env bash
# @file bootstrap.sh
# @brief Sets up vcpkg and installs the backend's C++ dependencies (manifest mode).
#
# If VCPKG_ROOT is set, that vcpkg is reused; otherwise vcpkg is cloned into backend/.vcpkg (ignored by git).
#
#   ./scripts/bootstrap.sh               set up vcpkg and install the dependencies with the system default
#                                        compiler
#   ./scripts/bootstrap.sh --vcpkg-only  only set up vcpkg itself
#
# @param $@ Either --vcpkg-only, or extra arguments that are passed through to `vcpkg install`.
#
# There is normally no need to run this directly: before every build scons checks and installs the
# dependencies itself (including after a change of compiler), and it calls this script with --vcpkg-only
# when vcpkg has not been set up yet.
set -euo pipefail
cd "$(dirname "$0")/.."

VCPKG_ROOT="${VCPKG_ROOT:-$PWD/.vcpkg}"
if [ ! -x "$VCPKG_ROOT/vcpkg" ]; then
  [ -d "$VCPKG_ROOT/.git" ] || git clone https://github.com/microsoft/vcpkg.git "$VCPKG_ROOT"
  "$VCPKG_ROOT/bootstrap-vcpkg.sh" -disableMetrics
fi

if [ "${1:-}" = "--vcpkg-only" ]; then
  exit 0
fi

"$VCPKG_ROOT/vcpkg" install --x-install-root=vcpkg_installed "$@"
