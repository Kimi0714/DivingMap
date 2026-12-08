#!/usr/bin/env bash
# @file static_check.sh
# @brief Static analysis for the whole repository. CI runs it on every push; it runs the same way locally.
#
# Usage:
#   ci/static_check.sh            run every check
#   ci/static_check.sh backend    clang-tidy over the C++ sources and tests (configuration: backend/.clang-tidy)
#   ci/static_check.sh frontend   TypeScript type check in strict mode, then ESLint (frontend/eslint.config.js)
#   ci/static_check.sh scripts    syntax of the shell and Python scripts, plus shellcheck
#
# Environment:
#   CXX, CC      compiler the backend is configured with (passed on to scons; see backend/README.md)
#   CLANG_TIDY   clang-tidy binary to use (default: clang-tidy from PATH, then Homebrew's LLVM)
#   JOBS         number of parallel clang-tidy processes (default: number of CPUs)
#   CI           when set, a missing tool is an error instead of a skipped check
#
# All output is ASCII so that it stays readable in any terminal or CI log.

set -euo pipefail
cd "$(dirname "$0")/.."

# @brief Prints a step heading.
# @param $* Text of the heading.
step() { printf '\n==> %s\n' "$*"; }

# @brief Prints an error message to stderr and exits with status 1.
# @param $* Text of the message.
die() {
  printf 'ERROR: %s\n' "$*" >&2
  exit 1
}

# @brief Handles a tool that is not installed: an error in CI, a skipped check on a developer machine.
# @param $1 Name of the tool.
# @param $2 Hint on how to install it.
missing_tool() {
  if [ -n "${CI:-}" ]; then
    die "$1 not found ($2)"
  fi
  echo "SKIPPED: $1 not found ($2)"
}

# @brief Runs clang-tidy over every translation unit of the backend.
#
# The compilation database comes from scons, so clang-tidy sees exactly the flags of a real build. The
# video module is switched on to have its sources analysed too. scons installs the third-party
# dependencies first (their headers are needed); nothing of our own code is compiled.
check_backend() {
  step "backend: clang-tidy"
  local tidy="${CLANG_TIDY:-}"
  if [ -z "$tidy" ]; then
    tidy="$(command -v clang-tidy || true)"
  fi
  if [ -z "$tidy" ] && [ -x /opt/homebrew/opt/llvm/bin/clang-tidy ]; then
    tidy=/opt/homebrew/opt/llvm/bin/clang-tidy
  fi
  if [ -z "$tidy" ]; then
    missing_tool clang-tidy "macOS: brew install llvm; Debian/Ubuntu: apt install clang-tidy"
    return 0
  fi
  "$tidy" --version | sed -n '1,2p'

  scons -C backend -Q video=1 compile_commands.json

  local jobs="${JOBS:-$(getconf _NPROCESSORS_ONLN)}"
  # One clang-tidy process per source file, $jobs at a time. xargs exits non-zero when any of them does.
  python3 -c '
import json
for entry in json.load(open("backend/compile_commands.json")):
    print(entry["file"])
' | sort -u > backend/build/static-check-files.txt
  echo "analysing $(wc -l < backend/build/static-check-files.txt | tr -d ' ') files with $jobs jobs"
  (cd backend && xargs -P "$jobs" -n 1 "$tidy" -p . --quiet < build/static-check-files.txt) \
    || die "clang-tidy reported problems (see above)"
  echo "clang-tidy: no findings"
}

# @brief Type-checks and lints the frontend.
#
# tsconfig.json enables strict mode and the unused-code checks. ESLint adds the type-aware rules and the
# React hooks rules; a warning fails the check just like an error.
check_frontend() {
  step "frontend: tsc --noEmit"
  command -v npm > /dev/null || { missing_tool npm "install Node.js"; return 0; }
  # CI always installs from the lock file; locally an existing node_modules is reused.
  if [ -n "${CI:-}" ] || [ ! -d frontend/node_modules ]; then
    npm --prefix frontend ci
  fi
  npm --prefix frontend run --silent typecheck || die "the TypeScript check failed (see above)"
  echo "tsc: no errors"

  step "frontend: eslint"
  npm --prefix frontend run --silent lint -- --max-warnings 0 || die "ESLint reported problems (see above)"
  echo "eslint: no findings"
}

# @brief Checks the shell and Python scripts.
check_scripts() {
  local shell_scripts=(start.sh ci/static_check.sh backend/scripts/bootstrap.sh)
  local python_scripts=(backend/SConstruct backend/scripts/seed_photos.py)

  step "scripts: shell syntax"
  local script
  for script in "${shell_scripts[@]}"; do
    bash -n "$script" || die "syntax error in $script"
  done
  echo "bash -n: ok"

  step "scripts: shellcheck"
  if command -v shellcheck > /dev/null; then
    shellcheck "${shell_scripts[@]}" || die "shellcheck reported problems (see above)"
    echo "shellcheck: no findings"
  else
    missing_tool shellcheck "macOS: brew install shellcheck; Debian/Ubuntu: apt install shellcheck"
  fi

  step "scripts: Python syntax"
  # ast.parse instead of py_compile: it leaves no __pycache__ behind and also accepts the SConstruct.
  python3 -c '
import ast, sys
for path in sys.argv[1:]:
    ast.parse(open(path, encoding="utf-8").read(), filename=path)
    print("ok:", path)
' "${python_scripts[@]}" || die "Python syntax error (see above)"
}

case "${1:-all}" in
  backend) check_backend ;;
  frontend) check_frontend ;;
  scripts) check_scripts ;;
  all)
    check_scripts
    check_frontend
    check_backend
    ;;
  -h | --help)
    sed -n '2,16p' "$0" | sed 's/^# \{0,1\}//'
    exit 0
    ;;
  *) die "unknown check: $1 (expected backend, frontend, scripts or all)" ;;
esac

step "all requested checks passed"
