"""Verify local or container tool versions against ci/toolchain-versions.env.

Owned by Agent 3 (Quality).
Exit codes:
  0: all required checks passed
  1: version mismatch or required tool missing
  2: invalid configuration or invocation error
"""

from __future__ import annotations

import argparse
import json
import shutil
import sys
from dataclasses import asdict, dataclass
from pathlib import Path

from _mdrv_common import (
    EXIT_ERROR,
    EXIT_FAIL,
    EXIT_OK,
    parse_env_file,
    parse_version_tuple,
    resolve_repo_root,
    run_cmd,
)


@dataclass(frozen=True)
class ToolSpec:
    """Tool probe specification."""

    name: str
    cmd: tuple[str, ...]
    env_key: str
    comparison: str  # "min" | "major_eq" | "major_ge" | "exact"
    required_local: bool
    python_module: str | None = None


@dataclass(frozen=True)
class ToolResult:
    """Result of checking a single tool."""

    name: str
    status: str  # "ok" | "mismatch" | "missing_required" | "missing_optional"
    expected: str
    actual: str
    message: str


TOOL_SPECS: tuple[ToolSpec, ...] = (
    ToolSpec("python", (sys.executable, "--version"), "PYTHON_MIN_VERSION", "min", True),
    ToolSpec("cmake", ("cmake", "--version"), "CMAKE_MIN_VERSION", "min", True),
    ToolSpec("ninja", ("ninja", "--version"), "NINJA_MIN_VERSION", "min", True),
    ToolSpec(
        "arm-none-eabi-gcc",
        ("arm-none-eabi-gcc", "-dumpfullversion", "-dumpversion"),
        "ARM_GCC_MIN_MAJOR",
        "major_ge",
        True,
    ),
    ToolSpec(
        "gcc",
        ("gcc", "-dumpfullversion", "-dumpversion"),
        "HOST_GCC_MIN_MAJOR",
        "major_ge",
        True,
    ),
    ToolSpec("clang", ("clang", "--version"), "LLVM_MAJOR", "major_eq", False),
    ToolSpec("clang-tidy", ("clang-tidy", "--version"), "LLVM_MAJOR", "major_eq", False),
    ToolSpec("clang-format", ("clang-format", "--version"), "LLVM_MAJOR", "major_eq", False),
    ToolSpec("cppcheck", ("cppcheck", "--version"), "CPPCHECK_MIN_VERSION", "min", False),
    ToolSpec("doxygen", ("doxygen", "--version"), "DOXYGEN_MIN_VERSION", "min", False),
    ToolSpec("pytest", ("pytest", "--version"), "PYTEST_VERSION", "exact", True, "pytest"),
    ToolSpec("ruff", ("ruff", "--version"), "RUFF_VERSION", "exact", True, "ruff"),
    ToolSpec("mypy", ("mypy", "--version"), "MYPY_VERSION", "exact", True, "mypy"),
    ToolSpec("lizard", ("lizard", "--version"), "LIZARD_VERSION", "exact", False, "lizard"),
    ToolSpec("gcovr", ("gcovr", "--version"), "GCOVR_VERSION", "exact", False, "gcovr"),
)


def _probe_command(spec: ToolSpec) -> list[str] | None:
    exe = spec.cmd[0]
    if exe == sys.executable or shutil.which(exe) is not None:
        return list(spec.cmd)
    if spec.python_module is not None:
        return [sys.executable, "-m", spec.python_module, *spec.cmd[1:]]
    return None


def _pad_tuple(ver: tuple[int, ...], length: int) -> tuple[int, ...]:
    return ver + (0,) * max(0, length - len(ver))


def _compare_version(
    actual: tuple[int, ...],
    expected: tuple[int, ...],
    comparison: str,
) -> bool:
    if comparison == "min":
        n = max(len(actual), len(expected))
        return _pad_tuple(actual, n) >= _pad_tuple(expected, n)
    if comparison == "major_ge":
        return actual[0] >= expected[0]
    if comparison == "major_eq":
        return actual[0] == expected[0]
    if comparison == "exact":
        n = max(len(actual), len(expected))
        return _pad_tuple(actual, n) == _pad_tuple(expected, n)
    raise ValueError(f"Unknown comparison mode: {comparison}")


def check_versions(
    env: dict[str, str],
    mode: str = "local",
    override_outputs: dict[str, str | None] | None = None,
) -> tuple[int, list[ToolResult]]:
    """Verify tool versions against parsed env map."""
    results: list[ToolResult] = []
    has_failure = False

    for spec in TOOL_SPECS:
        expected_key = spec.env_key
        comparison = spec.comparison
        if mode == "container":
            if spec.name == "cmake":
                expected_key = "CMAKE_VERSION"
                comparison = "exact"
            elif spec.name == "arm-none-eabi-gcc":
                expected_key = "ARM_GCC_VERSION"
                comparison = "exact"
            elif spec.name == "gcc":
                expected_key = "HOST_GCC_CONTAINER_MAJOR"
                comparison = "major_ge"

        expected_raw = env.get(expected_key)
        if not expected_raw:
            return EXIT_ERROR, [
                ToolResult(spec.name, "mismatch", "", "", f"Missing env key {expected_key}")
            ]

        expected_ver = parse_version_tuple(expected_raw)
        if expected_ver is None:
            return EXIT_ERROR, [
                ToolResult(
                    spec.name,
                    "mismatch",
                    expected_raw,
                    "",
                    f"Unparseable expected version in {expected_key}={expected_raw!r}",
                )
            ]

        output: str | None = None
        if override_outputs is not None and spec.name in override_outputs:
            output = override_outputs[spec.name]
        else:
            cmd = _probe_command(spec)
            if cmd is not None:
                try:
                    proc = run_cmd(cmd, timeout_s=15)
                except OSError:
                    output = None
                else:
                    combined = (proc.stdout + "\n" + proc.stderr).strip()
                    output = combined if proc.returncode == 0 and combined else None

        required = spec.required_local or (mode == "container")
        if output is None:
            status = "missing_required" if required else "missing_optional"
            if required:
                has_failure = True
            hint = " (use ci/docker/Dockerfile for pinned container)" if required else ""
            results.append(
                ToolResult(
                    name=spec.name,
                    status=status,
                    expected=f"{comparison}:{expected_raw}",
                    actual="missing",
                    message=f"{spec.name} not found{hint}",
                )
            )
            continue

        actual_ver = parse_version_tuple(output)
        if actual_ver is None:
            has_failure = True
            results.append(
                ToolResult(
                    name=spec.name,
                    status="mismatch",
                    expected=f"{comparison}:{expected_raw}",
                    actual=output.splitlines()[0],
                    message=f"Could not parse version from {spec.name} output",
                )
            )
            continue

        actual_str = ".".join(str(x) for x in actual_ver)
        if _compare_version(actual_ver, expected_ver, comparison):
            results.append(
                ToolResult(
                    name=spec.name,
                    status="ok",
                    expected=f"{comparison}:{expected_raw}",
                    actual=actual_str,
                    message="OK",
                )
            )
        else:
            has_failure = True
            results.append(
                ToolResult(
                    name=spec.name,
                    status="mismatch",
                    expected=f"{comparison}:{expected_raw}",
                    actual=actual_str,
                    message=(
                        f"Version drift: expected {comparison} {expected_raw}, got {actual_str}. "
                        "Use ci/docker/Dockerfile to align toolchain."
                    ),
                )
            )

    return (EXIT_FAIL if has_failure else EXIT_OK), results


def main(argv: list[str] | None = None) -> int:
    """CLI entrypoint."""
    parser = argparse.ArgumentParser(
        description="Verify local or container tool versions against ci/toolchain-versions.env."
    )
    parser.add_argument("--root", type=Path, default=None, help="Repository root override")
    parser.add_argument(
        "--env-file",
        type=Path,
        default=None,
        help="Path to toolchain-versions.env (default: <root>/ci/toolchain-versions.env)",
    )
    parser.add_argument(
        "--mode",
        choices=("local", "container"),
        default="local",
        help="local: minimum floors + required local tools; container: require all exact pins",
    )
    parser.add_argument("--json", action="store_true", help="Emit JSON report")
    args = parser.parse_args(argv)

    root = resolve_repo_root(args.root)
    env_path = (
        args.env_file if args.env_file is not None else root / "ci" / "toolchain-versions.env"
    )
    if not env_path.is_file():
        print(f"error: env file not found: {env_path}", file=sys.stderr)
        return EXIT_ERROR

    try:
        env = parse_env_file(env_path)
    except ValueError as exc:
        print(f"error: {exc}", file=sys.stderr)
        return EXIT_ERROR

    code, results = check_versions(env, mode=args.mode)
    if args.json:
        print(
            json.dumps(
                {"exit_code": code, "mode": args.mode, "tools": [asdict(r) for r in results]},
                indent=2,
            )
        )
    else:
        for res in results:
            print(
                f"[{res.status.upper()}] {res.name}: {res.actual} "
                f"({res.expected}) - {res.message}"
            )
    return code


if __name__ == "__main__":
    raise SystemExit(main())
