"""Unified local parity quality-gate runner matching CI gates G0-G5.

Owned by Agent 3 (Quality). Implements 03_AGENT_QUALITY.md §6.2:
- Cross-platform Windows/Linux/macOS using Python stdlib only
- Zero shell=True, explicit exit codes (0 pass, 1 gate fail, 2 config/tool error)
- Supports --list, --fast, --preset p0-tooling|host-test|ci, and --json
"""

from __future__ import annotations

import argparse
import json
import os
import re
import sys
import time
from dataclasses import asdict, dataclass
from pathlib import Path

from _mdrv_common import EXIT_ERROR, EXIT_FAIL, EXIT_OK, resolve_repo_root, run_cmd

_NO_TESTS_RE = re.compile(r"No tests were found", re.IGNORECASE)
_CACHE_HOME_RE = re.compile(r"^CMAKE_HOME_DIRECTORY:INTERNAL=(.+)$", re.MULTILINE)


@dataclass(frozen=True)
class GateStep:
    """Single quality-gate step definition."""

    name: str
    gate: str
    cmd: tuple[str, ...]
    fast: bool
    requires_skeleton: bool = False


@dataclass(frozen=True)
class StepResult:
    """Execution outcome for one gate step."""

    name: str
    gate: str
    exit_code: int
    duration_s: float
    status: str  # "pass" | "fail" | "error" | "skipped_no_skeleton"


def _skeleton_present(root: Path) -> bool:
    return (
        (root / "CMakeLists.txt").is_file()
        and (root / "CMakePresets.json").is_file()
        and (root / "include" / "mdrv").is_dir()
    )


def _resolve_preset_binary_dir(root: Path, preset_name: str) -> Path:
    """Resolve `binaryDir` from CMakePresets.json, defaulting to `build/<preset>`."""
    presets_file = root / "CMakePresets.json"
    if presets_file.is_file():
        try:
            data = json.loads(presets_file.read_text(encoding="utf-8"))
            for item in data.get("configurePresets", []):
                if isinstance(item, dict) and item.get("name") == preset_name:
                    raw_bdir = str(item.get("binaryDir", "")).strip()
                    if raw_bdir:
                        expanded = raw_bdir.replace("${sourceDir}", str(root)).replace(
                            "${presetName}", preset_name
                        )
                        return Path(expanded)
        except (json.JSONDecodeError, OSError):
            pass
    return root / "build" / preset_name


def _validate_cmake_cache_not_stale(root: Path, build_dir: Path) -> str | None:
    cache_path = build_dir / "CMakeCache.txt"
    if not cache_path.is_file():
        return f"Missing CMakeCache.txt in {build_dir} after configure"
    m = _CACHE_HOME_RE.search(cache_path.read_text(encoding="utf-8", errors="replace"))
    if not m:
        return f"CMakeCache.txt missing CMAKE_HOME_DIRECTORY in {build_dir}"
    cached_home = Path(m.group(1).strip()).resolve().as_posix()
    expected_home = root.resolve().as_posix()
    if os.name == "nt":
        mismatch = cached_home.lower() != expected_home.lower()
    else:
        mismatch = cached_home != expected_home
    if mismatch:
        return (
            f"Stale CMakeCache.txt in {build_dir}: CMAKE_HOME_DIRECTORY={cached_home} "
            f"!= repo root {expected_home}"
        )
    return None


def build_steps(root: Path, preset: str) -> list[GateStep]:
    """Construct ordered gate step list for the chosen preset."""
    py = sys.executable
    has_skeleton = _skeleton_present(root)

    steps: list[GateStep] = [
        GateStep(
            "tool-versions",
            "G0",
            (py, str(root / "tools" / "check_tool_versions.py"), "--mode", "local"),
            fast=True,
        ),
        GateStep(
            "suppressions",
            "G0",
            (py, str(root / "tools" / "check_suppressions.py")),
            fast=True,
        ),
        GateStep(
            "ruff-tools",
            "G0",
            (
                py,
                "-m",
                "ruff",
                "check",
                "--config",
                str(root / "ci" / "ruff.toml"),
                str(root / "tools"),
                str(root / "tests" / "unit" / "tools"),
            ),
            fast=True,
        ),
        GateStep(
            "mypy-tools",
            "G0",
            (
                py,
                "-m",
                "mypy",
                "--config-file",
                str(root / "ci" / "mypy.ini"),
                str(root / "tools"),
                str(root / "tests" / "unit" / "tools"),
            ),
            fast=True,
        ),
        GateStep(
            "pytest-tools",
            "G4",
            (py, "-m", "pytest", str(root / "tests" / "unit" / "tools"), "-q"),
            fast=True,
        ),
        GateStep(
            "layers",
            "G2",
            (py, str(root / "tools" / "check_layers.py")),
            fast=True,
        ),
        GateStep(
            "forbidden",
            "G2",
            (py, str(root / "tools" / "check_forbidden.py")),
            fast=True,
        ),
        GateStep(
            "complexity",
            "G3",
            (py, str(root / "tools" / "check_complexity.py"), "--backend", "auto"),
            fast=True,
        ),
        GateStep(
            "docs-links",
            "G5",
            (py, str(root / "tools" / "check_docs_links.py")),
            fast=True,
        ),
    ]

    if preset == "p0-tooling":
        neg_cmd: list[str] = [py, str(root / "tools" / "check_negative_compile.py")]
        if not has_skeleton:
            neg_cmd.append("--pre-skeleton")
        steps.append(
            GateStep(
                "negative-compile",
                "G3",
                tuple(neg_cmd),
                fast=True,
            )
        )
        steps.append(
            GateStep(
                "headers",
                "G3",
                (py, str(root / "tools" / "check_headers.py"), "--include-dir", "include"),
                fast=False,
                requires_skeleton=True,
            )
        )
    else:
        # Integrated host-test and ci presets run CMake configure + build FIRST so
        # generated per-family caps.h files exist, then CTest runs configured
        # static_negative_compile and static_public_headers using CMake's compilers.
        steps.extend(
            [
                GateStep(
                    "cmake-host-configure",
                    "G1",
                    ("cmake", "--preset", "host-test"),
                    fast=(preset == "host-test"),
                ),
                GateStep(
                    "cmake-host-build",
                    "G1",
                    ("cmake", "--build", "--preset", "host-test"),
                    fast=(preset == "host-test"),
                ),
                GateStep(
                    "ctest-host",
                    "G4",
                    (
                        "ctest",
                        "--preset",
                        "host-test",
                        "--output-on-failure",
                        "--no-tests=error",
                    ),
                    fast=(preset == "host-test"),
                ),
            ]
        )

    if preset == "ci":
        for b in ("bluepill", "blackpill", "h743"):
            for cfg in ("debug", "release"):
                p_name = f"{b}-{cfg}"
                steps.append(
                    GateStep(
                        f"cmake-build-{p_name}",
                        "G1",
                        ("cmake", "--preset", p_name),
                        fast=False,
                    )
                )
                steps.append(
                    GateStep(
                        f"build-{p_name}",
                        "G1",
                        ("cmake", "--build", "--preset", p_name),
                        fast=False,
                    )
                )

    return steps


def main(argv: list[str] | None = None) -> int:
    """CLI entrypoint."""
    parser = argparse.ArgumentParser(
        description="Run mdrv local quality gates with deterministic reporting."
    )
    parser.add_argument("--root", type=Path, default=None, help="Repository root override")
    parser.add_argument(
        "--preset",
        choices=("p0-tooling", "host-test", "ci"),
        default="p0-tooling",
        help="Gate scope preset",
    )
    parser.add_argument("--fast", action="store_true", help="Run fast inner-loop checks for preset")
    parser.add_argument("--list", action="store_true", help="List selected steps and exit")
    parser.add_argument("--json", action="store_true", help="Emit JSON summary report")
    args = parser.parse_args(argv)

    root = resolve_repo_root(args.root)
    if not root.is_dir():
        print(f"error: repository root does not exist: {root}", file=sys.stderr)
        return EXIT_ERROR

    steps = build_steps(root, args.preset)
    if args.fast:
        steps = [s for s in steps if s.fast]

    if args.list:
        for s in steps:
            print(f"{s.gate}\t{s.name}\t{' '.join(s.cmd)}")
        return EXIT_OK

    has_skeleton = _skeleton_present(root)
    if args.preset in ("host-test", "ci") and not has_skeleton:
        msg = (
            f"error: preset '{args.preset}' requires root CMakeLists.txt, "
            "CMakePresets.json, and include/mdrv/ (not present yet; "
            "use --preset p0-tooling for pre-skeleton tooling checks)"
        )
        if args.json:
            print(
                json.dumps(
                    {
                        "preset": args.preset,
                        "fast": args.fast,
                        "exit_code": EXIT_ERROR,
                        "error": msg,
                        "steps": [],
                    },
                    indent=2,
                )
            )
        else:
            print(msg, file=sys.stderr)
        return EXIT_ERROR

    results: list[StepResult] = []
    overall_rc = EXIT_OK
    host_build_dir = _resolve_preset_binary_dir(root, "host-test")

    for step in steps:
        if step.requires_skeleton and not has_skeleton:
            results.append(StepResult(step.name, step.gate, 0, 0.0, "skipped_no_skeleton"))
            if not args.json:
                print(f"[SKIP] {step.gate} {step.name}: awaiting A1 CMake/include skeleton")
            continue

        t0 = time.monotonic()
        try:
            proc = run_cmd(step.cmd, cwd=root, timeout_s=300)
            rc = proc.returncode
            out = (proc.stdout + "\n" + proc.stderr).strip()
        except OSError as exc:
            rc = EXIT_ERROR
            out = str(exc)
        dt = round(time.monotonic() - t0, 3)

        if rc == 0 and step.name == "cmake-host-configure":
            stale_err = _validate_cmake_cache_not_stale(root, host_build_dir)
            if stale_err is not None:
                rc = EXIT_ERROR
                out = f"{out}\n{stale_err}".strip()

        if rc == 0 and step.name == "ctest-host" and _NO_TESTS_RE.search(out):
            rc = EXIT_FAIL
            out = f"{out}\nerror: CTest reported zero tests executed".strip()

        if rc == 0:
            status = "pass"
        elif rc == EXIT_ERROR:
            status = "error"
            overall_rc = EXIT_ERROR
        else:
            status = "fail"
            if overall_rc == EXIT_OK:
                overall_rc = EXIT_FAIL

        results.append(StepResult(step.name, step.gate, rc, dt, status))
        if not args.json:
            print(f"[{status.upper()}] {step.gate} {step.name} ({dt:.2f}s) rc={rc}")
            if rc != 0 and out:
                print(out)

    if args.json:
        print(
            json.dumps(
                {
                    "preset": args.preset,
                    "fast": args.fast,
                    "exit_code": overall_rc,
                    "steps": [asdict(r) for r in results],
                },
                indent=2,
            )
        )
    return overall_rc


if __name__ == "__main__":
    raise SystemExit(main())
