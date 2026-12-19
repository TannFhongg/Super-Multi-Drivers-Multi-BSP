#!/usr/bin/env sh
# ci/run_ci.sh — POSIX wrapper invoking unified Python quality gate runner.
# Owned by Agent 3 (Quality).
set -eu

SCRIPT_DIR="$(CDPATH='' cd -- "$(dirname -- "$0")" && pwd)"
REPO_ROOT="$(CDPATH='' cd -- "${SCRIPT_DIR}/.." && pwd)"

if command -v python3 >/dev/null 2>&1; then
    PYTHON_BIN="python3"
elif command -v python >/dev/null 2>&1; then
    PYTHON_BIN="python"
else
    echo "error: python3/python not found in PATH" >&2
    exit 2
fi

exec "${PYTHON_BIN}" "${REPO_ROOT}/tools/quality_gate.py" "$@"
