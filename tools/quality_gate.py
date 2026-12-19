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

from _mdrv_common import (
    BOARD_MATRIX,
    CROSS_DEBUG_PRESETS,
    EXIT_ERROR,
    EXIT_FAIL,
    EXIT_OK,
    resolve_preset_binary_dir,
    resolve_repo_root,
    run_cmd,
)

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
    skip_reason: str | None = None
    configure_preset: str | None = None


@dataclass(frozen=True)
class StepResult:
    """Execution outcome for one gate step."""

    name: str
    gate: str
    exit_code: int
    duration_s: float
    status: str  # "pass" | "fail" | "error" | "skipped_no_skeleton" | "skipped_unconfigured"


def _skeleton_present(root: Path) -> bool:
    return (
        (root / "CMakeLists.txt").is_file()
        and (root / "CMakePresets.json").is_file()
        and (root / "include" / "mdrv").is_dir()
    )


def _discover_generated_family_dirs(root: Path) -> dict[str, Path] | None:
    """Return `{f1, f4, h7}` generated caps dirs if already present in host/cross builds."""
    host_dir = resolve_preset_binary_dir(root, "host-test")
    cross_by_fam = {
        "f1": resolve_preset_binary_dir(root, "bluepill-debug"),
        "f4": resolve_preset_binary_dir(root, "blackpill-debug"),
        "h7": resolve_preset_binary_dir(root, "h743-debug"),
    }
    found: dict[str, Path] = {}
    for fam in ("f1", "f4", "h7"):
        candidates = (
            host_dir / "generated" / fam / "include",
            cross_by_fam[fam] / "generated" / fam / "include",
        )
        matched = next((cand for cand in candidates if (cand / "mdrv" / "caps.h").is_file()), None)
        if matched is None:
            return None
        found[fam] = matched
    return found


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
        GateStep(
            "uart-vectors",
            "G4",
            (py, str(root / "tests" / "models" / "gen_uart_vectors.py"), "--check"),
            fast=True,
        ),
    ]

    if preset == "p0-tooling":
        gen_dirs = _discover_generated_family_dirs(root) if has_skeleton else None
        neg_cmd: list[str] = [py, str(root / "tools" / "check_negative_compile.py")]
        if gen_dirs is not None:
            for fam in ("f1", "f4", "h7"):
                neg_cmd.extend(["--family-include", f"{fam}={gen_dirs[fam]}"])
        else:
            neg_cmd.append("--pre-skeleton")
        steps.append(
            GateStep(
                "negative-compile",
                "G3",
                tuple(neg_cmd),
                fast=True,
            )
        )
        if not has_skeleton:
            steps.append(
                GateStep(
                    "headers",
                    "G3",
                    (py, str(root / "tools" / "check_headers.py"), "--include-dir", "include"),
                    fast=False,
                    requires_skeleton=True,
                )
            )
        elif gen_dirs is not None:
            for fam in ("f1", "f4", "h7"):
                steps.append(
                    GateStep(
                        f"headers-{fam}",
                        "G3",
                        (
                            py,
                            str(root / "tools" / "check_headers.py"),
                            "--include-dir",
                            "include",
                            "-I",
                            str(gen_dirs[fam]),
                            "-D",
                            f"MDRV_FAMILY_{fam.upper()}=1",
                        ),
                        fast=False,
                    )
                )
        else:
            steps.append(
                GateStep(
                    "headers",
                    "G3",
                    (py, str(root / "tools" / "check_headers.py"), "--include-dir", "include"),
                    fast=False,
                    skip_reason=(
                        "generated per-family caps.h not found (configure --preset host-test)"
                    ),
                )
            )
    else:
        # Integrated host-test, static-analysis, and ci presets run CMake configure
        # FIRST so generated per-family caps.h and compile_commands.json exist.
        host_ctest_cmd = [
            "ctest",
            "--preset",
            "host-test",
            "--output-on-failure",
            "--no-tests=error",
        ]
        if preset == "static-analysis":
            host_ctest_cmd.extend(["-R", r"^static_(negative_compile|public_headers_(f1|f4|h7))$"])
        steps.extend(
            [
                GateStep(
                    "cmake-host-configure",
                    "G1",
                    ("cmake", "--preset", "host-test"),
                    fast=preset in {"host-test", "static-analysis"},
                    configure_preset="host-test",
                ),
                GateStep(
                    "cmake-host-build",
                    "G1",
                    ("cmake", "--build", "--preset", "host-test"),
                    fast=preset in {"host-test", "static-analysis"},
                ),
                GateStep(
                    "ctest-host",
                    "G4",
                    tuple(host_ctest_cmd),
                    fast=preset in {"host-test", "static-analysis"},
                ),
            ]
        )

    if preset == "static-analysis":
        for p_name in CROSS_DEBUG_PRESETS:
            steps.append(
                GateStep(
                    f"cmake-build-{p_name}",
                    "G1",
                    ("cmake", "--preset", p_name),
                    fast=True,
                    configure_preset=p_name,
                )
            )
        steps.append(_build_analyzed_files_step(root, fast=True))

    if preset == "ci":
        for board, fam in BOARD_MATRIX:
            for cfg in ("debug", "release"):
                p_name = f"{board}-{cfg}"
                bdir = resolve_preset_binary_dir(root, p_name)
                steps.append(
                    GateStep(
                        f"cmake-build-{p_name}",
                        "G1",
                        ("cmake", "--preset", p_name),
                        fast=False,
                        configure_preset=p_name,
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
                steps.append(
                    GateStep(
                        f"check-symbols-{p_name}",
                        "G3",
                        (
                            py,
                            str(root / "tools" / "check_symbols.py"),
                            "--build-dir",
                            str(bdir),
                            "--family",
                            fam,
                            "--allow-startup-exit",
                        ),
                        fast=False,
                    )
                )
                steps.append(
                    GateStep(
                        f"size-report-{p_name}",
                        "G3",
                        (
                            py,
                            str(root / "tools" / "size_report.py"),
                            "--build-dir",
                            str(bdir),
                            "--board",
                            board,
                            "--build-type",
                            cfg,
                        ),
                        fast=False,
                    )
                )
        steps.append(_build_analyzed_files_step(root, fast=False))

    return steps


def _build_analyzed_files_step(root: Path, fast: bool) -> GateStep:
    py = sys.executable
    cmd: list[str] = [py, str(root / "tools" / "check_analyzed_files.py")]
    for p_name in ("host-test", *CROSS_DEBUG_PRESETS):
        db = resolve_preset_binary_dir(root, p_name) / "compile_commands.json"
        cmd.extend(["--compile-db", str(db)])
    return GateStep("analyzed-files", "G3", tuple(cmd), fast=fast)


def main(argv: list[str] | None = None) -> int:
    """CLI entrypoint."""
    parser = argparse.ArgumentParser(
        description="Run mdrv local quality gates with deterministic reporting."
    )
    parser.add_argument("--root", type=Path, default=None, help="Repository root override")
    parser.add_argument(
        "--preset",
        choices=("p0-tooling", "host-test", "static-analysis", "ci"),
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
    if args.preset in ("host-test", "static-analysis", "ci") and not has_skeleton:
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

    for step in steps:
        if step.requires_skeleton and not has_skeleton:
            results.append(StepResult(step.name, step.gate, 0, 0.0, "skipped_no_skeleton"))
            if not args.json:
                print(f"[SKIP] {step.gate} {step.name}: awaiting A1 CMake/include skeleton")
            continue
        if step.skip_reason is not None:
            results.append(StepResult(step.name, step.gate, 0, 0.0, "skipped_unconfigured"))
            if not args.json:
                print(f"[SKIP] {step.gate} {step.name}: {step.skip_reason}")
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

        if rc == 0 and step.configure_preset is not None:
            bdir = resolve_preset_binary_dir(root, step.configure_preset)
            stale_err = _validate_cmake_cache_not_stale(root, bdir)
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
