"""Enforce embedded C11 forbidden constructs in include/, src/, boards/, and examples/.

Owned by Agent 3 (Quality).
Checks dynamic allocation, stdio, float/double literals & types, banned <string.h>
calls, setjmp/alloca, vendor HAL/LL/StdPeriph includes, CMSIS in public headers,
and TODO/FIXME or #warning/#error without ADR/ISSUE tracking.
"""

from __future__ import annotations

import argparse
import json
import re
import sys
from pathlib import Path

from _mdrv_common import (
    EXIT_ERROR,
    EXIT_FAIL,
    EXIT_OK,
    Finding,
    iter_repo_files,
    resolve_repo_root,
    scan_c_lines,
    to_posix_rel,
)

_FORBIDDEN_ALLOC_RE = re.compile(
    r"\b(malloc|calloc|realloc|free|aligned_alloc|alloca|setjmp|longjmp)\b"
)
_FORBIDDEN_STDIO_RE = re.compile(
    r"\b(printf|fprintf|sprintf|snprintf|vprintf|vfprintf|vsprintf|vsnprintf|puts|putchar|getchar|scanf|sscanf)\b"
)
_FORBIDDEN_STRING_FN_RE = re.compile(
    r"\b(strcpy|strncpy|strcat|strncat|strcmp|strncmp|strlen|strdup|strtok|strerror|strchr|strstr)\b"
)
_FLOAT_TYPE_RE = re.compile(r"\b(float|double)\b")
# Decimal float literal (1.0, .5, 1e-3, 1.5f) or hex float literal (0x1.0p2)
_FLOAT_LIT_RE = re.compile(
    r"(?<![A-Za-z0-9_.])(?:\d+\.\d*(?:[eE][+-]?\d+)?[fFlL]?|\.\d+(?:[eE][+-]?\d+)?[fFlL]?|\d+[eE][+-]?\d+[fFlL]?|0[xX][0-9a-fA-F]*\.[0-9a-fA-F]+[pP][+-]?\d+[fFlL]?)(?![A-Za-z0-9_])"
)
_STDIO_INCLUDE_RE = re.compile(r"^\s*#\s*include\s*[<\"](?:stdio\.h|stdlib\.h)[>\"]")
_VENDOR_HAL_RE = re.compile(
    r"^\s*#\s*include\s*[<\"]([^>\"]*(?:stm32[a-z0-9_]*_(?:hal|ll)|stdperiph|hal_conf)[^>\"]*)[>\"]",
    re.IGNORECASE,
)
_PUBLIC_CMSIS_RE = re.compile(
    r"^\s*#\s*include\s*[<\"]([^>\"]*(?:core_cm|stm32[a-z0-9_]*\.h)[^>\"]*)[>\"]",
    re.IGNORECASE,
)
_WARN_DIRECTIVE_RE = re.compile(r"^\s*#\s*(warning|warn)\b")
_ERROR_DIRECTIVE_RE = re.compile(r"^\s*#\s*error\b")
_TODO_RE = re.compile(r"\b(TODO|FIXME)\b")
_ISSUE_REF_RE = re.compile(r"\b(?:ADR-\d+|ISSUE-\d+|#[0-9]+)\b")
_ALLOW_ADR_RE = re.compile(
    r"(?:FORBIDDEN-ALLOW|NOLINT\([^)]+\)):.+?(?:—|--)\s*(?:ADR-\d+|ISSUE-\d+)"
)


def _check_file(fpath: Path, root: Path) -> list[Finding]:
    rel = to_posix_rel(fpath, root)
    is_public = rel.startswith("include/mdrv/")
    is_example = rel.startswith("examples/")
    text = fpath.read_text(encoding="utf-8", errors="replace")
    findings: list[Finding] = []

    for scanned in scan_c_lines(text):
        raw = scanned.raw
        no_comments = scanned.no_comments
        code_only = scanned.code_only
        line_no = scanned.line_no

        if _ALLOW_ADR_RE.search(raw):
            continue

        # Check TODO/FIXME without ADR/ISSUE tracking in raw line (including comments)
        m_todo = _TODO_RE.search(raw)
        if m_todo and not _ISSUE_REF_RE.search(raw):
            findings.append(
                Finding(
                    rel,
                    line_no,
                    "forbidden-untracked-todo",
                    f"{m_todo.group(1)} must reference an ADR-XXXX or ISSUE-NNN",
                )
            )

        if _VENDOR_HAL_RE.match(no_comments):
            findings.append(
                Finding(
                    rel,
                    line_no,
                    "forbidden-vendor-hal",
                    "STM32 HAL/LL/StdPeriph/CubeMX headers are strictly forbidden",
                )
            )

        if is_public and _PUBLIC_CMSIS_RE.match(no_comments):
            findings.append(
                Finding(
                    rel,
                    line_no,
                    "forbidden-public-cmsis",
                    "Public API headers under include/mdrv/ must not expose CMSIS",
                )
            )

        if _WARN_DIRECTIVE_RE.match(no_comments):
            findings.append(
                Finding(
                    rel,
                    line_no,
                    "forbidden-pragma-warning",
                    "#warning/#warn without ADR/ISSUE tracking is forbidden",
                )
            )

        if (
            _ERROR_DIRECTIVE_RE.match(no_comments)
            and _TODO_RE.search(raw)
            and not _ISSUE_REF_RE.search(raw)
        ):
            findings.append(
                Finding(
                    rel,
                    line_no,
                    "forbidden-temp-error",
                    "Temporary #error must reference an ADR/ISSUE",
                )
            )

        # Skip include lines for token/float literal checks
        if re.match(r"^\s*#\s*include\b", no_comments):
            if _STDIO_INCLUDE_RE.match(no_comments) and not is_example:
                findings.append(
                    Finding(
                        rel,
                        line_no,
                        "forbidden-stdio-header",
                        "<stdio.h>/<stdlib.h> forbidden in include/, src/, and boards/",
                    )
                )
            continue

        # Examples may use public API only; core embedded rules below apply to include/src/boards
        if is_example:
            continue

        for m in _FORBIDDEN_ALLOC_RE.finditer(code_only):
            findings.append(
                Finding(
                    rel,
                    line_no,
                    "forbidden-alloc-jump",
                    f"Forbidden identifier '{m.group(1)}'",
                )
            )
        for m in _FORBIDDEN_STDIO_RE.finditer(code_only):
            findings.append(
                Finding(rel, line_no, "forbidden-stdio", f"Forbidden stdio function '{m.group(1)}'")
            )
        for m in _FORBIDDEN_STRING_FN_RE.finditer(code_only):
            findings.append(
                Finding(
                    rel,
                    line_no,
                    "forbidden-str-fn",
                    f"Forbidden <string.h> function '{m.group(1)}' (only mem* allowed)",
                )
            )
        for m in _FLOAT_TYPE_RE.finditer(code_only):
            findings.append(
                Finding(
                    rel,
                    line_no,
                    "forbidden-float-type",
                    f"Floating-point type '{m.group(1)}' forbidden",
                )
            )
        # Do not scan preprocessor #line / #define version tokens unless actual expression
        if not re.match(r"^\s*#\s*line\b", code_only):
            for m in _FLOAT_LIT_RE.finditer(code_only):
                findings.append(
                    Finding(
                        rel,
                        line_no,
                        "forbidden-float-literal",
                        f"Floating-point literal '{m.group(0)}' forbidden in embedded code",
                    )
                )

    return findings


def check_forbidden(root: Path) -> list[Finding]:
    """Scan repo C/H files for forbidden constructs."""
    files = iter_repo_files(
        root,
        ("include", "src", "boards", "examples"),
        (".c", ".h", ".cpp", ".hpp"),
    )
    findings: list[Finding] = []
    for fpath in files:
        findings.extend(_check_file(fpath, root))
    return findings


def main(argv: list[str] | None = None) -> int:
    """CLI entrypoint."""
    parser = argparse.ArgumentParser(
        description="Enforce forbidden C11 constructs and vendor HAL/LL bans in mdrv."
    )
    parser.add_argument("--root", type=Path, default=None, help="Repository root override")
    parser.add_argument("--json", action="store_true", help="Emit JSON report")
    args = parser.parse_args(argv)

    root = resolve_repo_root(args.root)
    if not root.is_dir():
        print(f"error: repository root does not exist: {root}", file=sys.stderr)
        return EXIT_ERROR

    findings = check_forbidden(root)
    if args.json:
        print(
            json.dumps(
                {
                    "findings": [
                        {
                            "path": f.path,
                            "line": f.line,
                            "rule": f.rule,
                            "detail": f.detail,
                        }
                        for f in findings
                    ]
                },
                indent=2,
            )
        )
    else:
        for f in findings:
            print(f.format())
        if not findings:
            print("check_forbidden: OK (0 violations)")

    return EXIT_FAIL if findings else EXIT_OK


if __name__ == "__main__":
    raise SystemExit(main())
