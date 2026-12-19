"""Audit compiled static libraries and ELF binaries for forbidden or cross-family symbols.

Owned by Agent 3 (Quality). Implements 03_AGENT_QUALITY.md §4.3.
"""

from __future__ import annotations

import argparse
import json
import re
import shutil
import sys
from dataclasses import asdict, dataclass
from pathlib import Path

from _mdrv_common import EXIT_ERROR, EXIT_FAIL, EXIT_OK, run_cmd

_FORBIDDEN_EXACT = frozenset(
    {
        "malloc",
        "calloc",
        "realloc",
        "free",
        "aligned_alloc",
        "alloca",
        "printf",
        "fprintf",
        "sprintf",
        "snprintf",
        "vprintf",
        "vfprintf",
        "vsprintf",
        "vsnprintf",
        "puts",
        "putchar",
        "_sbrk",
        "_malloc_r",
        "_calloc_r",
        "_realloc_r",
        "_free_r",
        "setjmp",
        "longjmp",
    }
)
_FORBIDDEN_PREFIXES = ("__aeabi_d", "__aeabi_f")
_EXIT_SYMBOLS = frozenset({"exit", "_exit"})
_FAMILIES = ("f1", "f4", "h7")

# Match standard nm output: `[address] <type> <symbol>`
_NM_LINE_RE = re.compile(r"^\s*(?:[0-9a-fA-F]+\s+)?([A-Za-z?])\s+([^\s]+)")
# Match `nm -A` prefixed line (including optional Windows drive letter `C:\...`)
_NM_PREFIXED_RE = re.compile(
    r"^(?P<obj>(?:[A-Za-z]:)?.*?):\s*(?P<rest>(?:[0-9a-fA-F]+\s+)?[A-Za-z?]\s+\S.*)$"
)


@dataclass(frozen=True)
class SymbolViolation:
    """Symbol audit finding."""

    artifact: str
    symbol: str
    sym_type: str
    rule: str
    detail: str


def audit_nm_output(
    nm_text: str,
    artifact_name: str,
    family: str | None = None,
    allow_startup_exit: bool = False,
) -> list[SymbolViolation]:
    """Parse `nm` stdout lines and return symbol audit violations."""
    violations: list[SymbolViolation] = []
    other_families = tuple(f for f in _FAMILIES if family and f != family)
    current_object = ""

    for raw in nm_text.splitlines():
        line = raw.rstrip("\r\n")
        if not line.strip():
            continue
        if line.strip().endswith(":") and not _NM_PREFIXED_RE.match(line):
            current_object = line.strip()[:-1]
            continue

        rest = line
        m_pref = _NM_PREFIXED_RE.match(line)
        if m_pref:
            current_object = m_pref.group("obj")
            rest = m_pref.group("rest")

        m = _NM_LINE_RE.match(rest)
        if not m:
            continue
        sym_type, sym_name = m.group(1), m.group(2)
        base_sym = sym_name.lstrip("_") if not sym_name.startswith("__aeabi_") else sym_name

        if sym_name in _FORBIDDEN_EXACT or base_sym in _FORBIDDEN_EXACT:
            violations.append(
                SymbolViolation(
                    artifact_name,
                    sym_name,
                    sym_type,
                    "symbol-forbidden",
                    f"Forbidden runtime/stdio/heap symbol '{sym_name}' "
                    f"(object: {current_object or 'n/a'})",
                )
            )
            continue

        if sym_name.startswith(_FORBIDDEN_PREFIXES):
            violations.append(
                SymbolViolation(
                    artifact_name,
                    sym_name,
                    sym_type,
                    "symbol-soft-float",
                    f"Software float helper '{sym_name}' forbidden in mdrv firmware",
                )
            )
            continue

        if sym_name in _EXIT_SYMBOLS and not allow_startup_exit:
            violations.append(
                SymbolViolation(
                    artifact_name,
                    sym_name,
                    sym_type,
                    "symbol-exit",
                    f"Unexpected '{sym_name}' symbol outside startup allowlist",
                )
            )

        if family:
            lowered_obj = current_object.lower().replace("\\", "/")
            lowered_sym = sym_name.lower()
            for other in other_families:
                if (
                    f"/{other}/" in lowered_obj
                    or f"_{other}_" in lowered_obj
                    or lowered_sym.endswith(f"_{other}")
                ):
                    violations.append(
                        SymbolViolation(
                            artifact_name,
                            sym_name,
                            sym_type,
                            "symbol-cross-family",
                            f"Family '{family}' build contains '{other}' symbol ({current_object})",
                        )
                    )
            if family == "f4" and (
                "bxcan" in lowered_sym or "fdcan" in lowered_sym or "mdrv_can_" in lowered_sym
            ):
                violations.append(
                    SymbolViolation(
                        artifact_name,
                        sym_name,
                        sym_type,
                        "symbol-blackpill-can",
                        f"BlackPill (f4) build must not contain CAN symbol '{sym_name}'",
                    )
                )

    return violations


def check_symbols(
    artifacts: list[Path],
    nm_bin: str | None = None,
    family: str | None = None,
    allow_startup_exit: bool = False,
) -> tuple[int, list[SymbolViolation]]:
    """Run `nm` on all target binaries/archives and audit symbols."""
    if not artifacts:
        return EXIT_ERROR, [SymbolViolation("", "", "", "config", "No artifact paths provided")]

    resolved_nm = nm_bin
    if not resolved_nm:
        resolved_nm = shutil.which("arm-none-eabi-nm") or shutil.which("nm")
    if not resolved_nm or (not shutil.which(resolved_nm) and not Path(resolved_nm).is_file()):
        missing_nm = nm_bin or "arm-none-eabi-nm/nm"
        return EXIT_ERROR, [
            SymbolViolation("", "", "", "tool-missing", f"nm executable not found: {missing_nm}")
        ]

    all_violations: list[SymbolViolation] = []
    for art in artifacts:
        if not art.is_file():
            return EXIT_ERROR, [
                SymbolViolation(str(art), "", "", "missing-artifact", f"Artifact not found: {art}")
            ]
        proc = run_cmd([resolved_nm, "-A", str(art)], timeout_s=30)
        if proc.returncode != 0:
            # Retry without -A in case host nm rejects it or fallback
            proc = run_cmd([resolved_nm, str(art)], timeout_s=30)
        if proc.returncode != 0:
            return EXIT_ERROR, [
                SymbolViolation(str(art), "", "", "nm-failed", proc.stderr.strip() or "nm failed")
            ]
        all_violations.extend(
            audit_nm_output(
                proc.stdout,
                art.name,
                family=family,
                allow_startup_exit=allow_startup_exit,
            )
        )

    return (EXIT_FAIL if all_violations else EXIT_OK), all_violations


def main(argv: list[str] | None = None) -> int:
    """CLI entrypoint."""
    parser = argparse.ArgumentParser(
        description="Audit static libraries and ELF binaries for forbidden/cross-family symbols."
    )
    parser.add_argument("artifacts", nargs="*", type=Path, help="Paths to .a or .elf files")
    parser.add_argument(
        "--build-dir",
        type=Path,
        default=None,
        help="Scan a CMake build directory recursively for .a and .elf artifacts",
    )
    parser.add_argument("--nm", default=None, help="Path to nm / arm-none-eabi-nm")
    parser.add_argument(
        "--family",
        choices=("f1", "f4", "h7"),
        default=None,
        help="Expected target family",
    )
    parser.add_argument(
        "--allow-startup-exit",
        action="store_true",
        help="Allow exit/_exit symbols from startup/newlib-nano crt0",
    )
    parser.add_argument("--json", action="store_true", help="Emit JSON output")
    args = parser.parse_args(argv)

    artifacts: list[Path] = list(args.artifacts)
    if args.build_dir is not None:
        if not args.build_dir.is_dir():
            print(f"error: build directory not found: {args.build_dir}", file=sys.stderr)
            return EXIT_ERROR
        discovered = sorted(
            (
                p
                for p in args.build_dir.rglob("*")
                if p.is_file() and p.suffix.lower() in {".a", ".elf"}
            ),
            key=lambda p: p.as_posix(),
        )
        artifacts.extend(discovered)

    code, violations = check_symbols(
        artifacts=artifacts,
        nm_bin=args.nm,
        family=args.family,
        allow_startup_exit=args.allow_startup_exit,
    )
    if args.json:
        print(
            json.dumps(
                {"exit_code": code, "violations": [asdict(v) for v in violations]},
                indent=2,
            )
        )
    else:
        for v in violations:
            print(f"{v.artifact}: {v.rule}: {v.detail}")
        if code == EXIT_OK:
            print(f"check_symbols: OK ({len(artifacts)} artifact(s) clean)")
    return code


if __name__ == "__main__":
    raise SystemExit(main())
