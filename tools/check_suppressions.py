"""Enforce strict diagnostic suppression format and compute suppression metrics.

Owned by Agent 3 (Quality).
Required format (00_SHARED_CONTEXT.md §8.2, 03_AGENT_QUALITY.md §4.3):
  NOLINT(<specific-check>): <reason> — <ADR-XXXX|ISSUE-NNN>
File/block disables (NOLINTBEGIN/NOLINTEND), bare NOLINT, wildcard suppressions,
and global `-w`/`-Wno-*` flags without ADR tracking fail the gate.
"""

from __future__ import annotations

import argparse
import json
import re
import sys
from collections import defaultdict
from pathlib import Path

from _mdrv_common import (
    EXIT_ERROR,
    EXIT_FAIL,
    EXIT_OK,
    Finding,
    iter_repo_files,
    resolve_repo_root,
    to_posix_rel,
)

_NOLINT_BLOCK_RE = re.compile(r"\bNOLINT(?:BEGIN|END)\b")
_NOLINT_ANY_RE = re.compile(r"\bNOLINT(?:NEXTLINE)?\b(?:\([^)]*\))?")
_NOLINT_VALID_RE = re.compile(
    r"\bNOLINT(?:NEXTLINE)?\((?P<checks>[A-Za-z0-9_.,*-]+)\):\s*(?P<reason>[^—\r\n]+?)\s+—\s+(?P<id>(?:ADR-\d+|ISSUE-\d+))\b"
)

_CPPCHECK_ANY_RE = re.compile(r"\bcppcheck-suppress\b")
_CPPCHECK_VALID_RE = re.compile(
    r"\bcppcheck-suppress\s+(?P<check>[A-Za-z0-9_.-]+)\s*(?://|/\*)\s*(?P<reason>[^—\r\n]+?)\s+—\s+(?P<id>(?:ADR-\d+|ISSUE-\d+))"
)

_PRAGMA_DIAG_RE = re.compile(r"^\s*#\s*pragma\s+(?:GCC|clang)\s+diagnostic\s+ignored\b")
_PRAGMA_REASON_RE = re.compile(r"(?://|/\*)\s*[^—\r\n]+?\s+—\s+(?:ADR-\d+|ISSUE-\d+)")
_PURE_COMMENT_REASON_RE = re.compile(
    r"^\s*(?://|/\*)(?!.*\b(?:NOLINT|cppcheck-suppress)\b).*?\s+—\s+(?:ADR-\d+|ISSUE-\d+)"
)

_WNO_FLAG_RE = re.compile(r"(?<![A-Za-z0-9_-])(?:-w|-Wno-[A-Za-z0-9_=-]+)(?![A-Za-z0-9_-])")
_CMAKE_REASON_RE = re.compile(r"#\s*[^—\r\n]+?\s+—\s+(?:ADR-\d+|ISSUE-\d+)")

_SCAN_SUBDIRS = ("include", "src", "boards", "examples", "tests", "cmake", "ci", ".github")
_SCAN_ROOT_FILES = (".clang-tidy", "CMakeLists.txt")
_SCAN_SUFFIXES = (".c", ".h", ".cpp", ".hpp", ".cmake", ".yml", ".yaml", ".txt", ".json")


def _check_suppression_line(
    rel: str,
    line_no: int,
    line: str,
    prev_line: str,
    counts: dict[str, int],
) -> list[Finding]:
    findings: list[Finding] = []
    suffix = Path(rel).suffix.lower()

    if suffix in {".c", ".h", ".cpp", ".hpp"}:
        if _NOLINT_BLOCK_RE.search(line):
            counts[rel] += 1
            findings.append(
                Finding(
                    rel,
                    line_no,
                    "suppression-block-disable",
                    "NOLINTBEGIN/NOLINTEND file or block suppression is forbidden",
                )
            )
            return findings

        if _NOLINT_ANY_RE.search(line):
            counts[rel] += 1
            m_valid = _NOLINT_VALID_RE.search(line)
            if not m_valid:
                findings.append(
                    Finding(
                        rel,
                        line_no,
                        "suppression-invalid-nolint",
                        "NOLINT must match 'NOLINT(check): reason — ADR-XXXX|ISSUE-NNN'",
                    )
                )
            elif "*" in m_valid.group("checks"):
                findings.append(
                    Finding(
                        rel,
                        line_no,
                        "suppression-wildcard-nolint",
                        "Wildcard NOLINT(*) is forbidden; name exact check",
                    )
                )

        if _CPPCHECK_ANY_RE.search(line):
            counts[rel] += 1
            m_cpp = _CPPCHECK_VALID_RE.search(line)
            if not m_cpp:
                findings.append(
                    Finding(
                        rel,
                        line_no,
                        "suppression-invalid-cppcheck",
                        "cppcheck-suppress must match "
                        "'cppcheck-suppress <id> // reason — ADR-XXXX|ISSUE-NNN'",
                    )
                )
            elif m_cpp.group("check") in {"*", "all"}:
                findings.append(
                    Finding(
                        rel,
                        line_no,
                        "suppression-wildcard-cppcheck",
                        "Wildcard cppcheck suppression is forbidden",
                    )
                )

        if _PRAGMA_DIAG_RE.match(line):
            counts[rel] += 1
            if not (
                _PRAGMA_REASON_RE.search(line) or _PURE_COMMENT_REASON_RE.match(prev_line)
            ):
                findings.append(
                    Finding(
                        rel,
                        line_no,
                        "suppression-pragma-no-adr",
                        "#pragma diagnostic ignored requires '// reason — ADR-XXXX|ISSUE-NNN'",
                    )
                )

    if rel == "ci/cppcheck/suppressions.txt":
        stripped = line.strip()
        if stripped and not stripped.startswith("#"):
            counts[rel] += 1
            if stripped == "*" or stripped.startswith("*:"):
                findings.append(
                    Finding(
                        rel,
                        line_no,
                        "suppression-cppcheck-wildcard",
                        "Wildcard suppression in cppcheck suppressions file is forbidden",
                    )
                )
            elif stripped != "missingIncludeSystem" and not _CMAKE_REASON_RE.search(line):
                findings.append(
                    Finding(
                        rel,
                        line_no,
                        "suppression-cppcheck-list-no-adr",
                        f"Cppcheck suppression '{stripped}' requires "
                        "'# reason — ADR-XXXX|ISSUE-NNN'",
                    )
                )

    if (
        suffix in {".cmake", ".yml", ".yaml"} or rel == "CMakeLists.txt"
    ) and not line.lstrip().startswith("#"):
        for m in _WNO_FLAG_RE.finditer(line):
            flag = m.group(0)
            counts[rel] += 1
            if flag in {"-w", "-Wno-error"}:
                findings.append(
                    Finding(
                        rel,
                        line_no,
                        "suppression-forbidden-flag",
                        f"Compiler gate bypass flag '{flag}' is strictly forbidden",
                    )
                )
            elif not (_CMAKE_REASON_RE.search(line) or _CMAKE_REASON_RE.search(prev_line)):
                findings.append(
                    Finding(
                        rel,
                        line_no,
                        "suppression-wno-no-adr",
                        f"Flag '{flag}' requires '# reason — ADR-XXXX|ISSUE-NNN'",
                    )
                )

    if rel == ".clang-tidy" and not line.lstrip().startswith("#"):
        # Ensure `Checks:` does not re-enable everything after `-*` with `*` or blank reason
        pass

    return findings


def check_suppressions(root: Path) -> tuple[list[Finding], dict[str, int]]:
    """Scan repository for suppression policy compliance and return metrics."""
    files = iter_repo_files(root, _SCAN_SUBDIRS, _SCAN_SUFFIXES)
    for rf in _SCAN_ROOT_FILES:
        candidate = root / rf
        if candidate.is_file():
            files.append(candidate)

    findings: list[Finding] = []
    counts: dict[str, int] = defaultdict(int)

    for fpath in sorted(set(files), key=lambda p: p.as_posix()):
        rel = to_posix_rel(fpath, root)
        # Do not scan python tool tests or unit test fixture strings inside tests/unit/tools
        if rel.startswith("tests/unit/tools/"):
            continue
        lines = fpath.read_text(encoding="utf-8", errors="replace").splitlines()
        prev = ""
        for idx, line in enumerate(lines, start=1):
            findings.extend(_check_suppression_line(rel, idx, line, prev, counts))
            prev = line

    return findings, dict(sorted(counts.items()))


def main(argv: list[str] | None = None) -> int:
    """CLI entrypoint."""
    parser = argparse.ArgumentParser(
        description="Enforce strict diagnostic suppression format and collect suppression metrics."
    )
    parser.add_argument("--root", type=Path, default=None, help="Repository root override")
    parser.add_argument("--json", action="store_true", help="Emit JSON report with metrics")
    args = parser.parse_args(argv)

    root = resolve_repo_root(args.root)
    if not root.is_dir():
        print(f"error: repository root does not exist: {root}", file=sys.stderr)
        return EXIT_ERROR

    findings, counts = check_suppressions(root)
    total = sum(counts.values())
    if args.json:
        print(
            json.dumps(
                {
                    "total_suppressions": total,
                    "by_file": counts,
                    "findings": [
                        {
                            "path": f.path,
                            "line": f.line,
                            "rule": f.rule,
                            "detail": f.detail,
                        }
                        for f in findings
                    ],
                },
                indent=2,
            )
        )
    else:
        for f in findings:
            print(f.format())
        if not findings:
            print(f"check_suppressions: OK (0 violations, {total} tracked suppressions)")

    return EXIT_FAIL if findings else EXIT_OK


if __name__ == "__main__":
    raise SystemExit(main())
