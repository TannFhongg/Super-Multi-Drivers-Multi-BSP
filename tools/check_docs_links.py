"""Check internal relative Markdown links across docs/, examples/, and root guides.

Owned by Agent 3 (Quality). Implements CI docs gate helper (03_AGENT_QUALITY.md §6.1).
"""

from __future__ import annotations

import argparse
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
    to_posix_rel,
)

_LINK_RE = re.compile(r"!?\[[^\]]*\]\(([^)\s]+)(?:\s+\"[^\"]*\")?\)")
_HEADING_RE = re.compile(r"^\s{0,3}#{1,6}\s+(.+?)\s*$")
_FENCE_RE = re.compile(r"^\s*(?:```|~~~)")
_EXTERNAL_SCHEMES = ("http://", "https://", "mailto:", "file://", "tel:")


def _slugify_heading(title: str) -> str:
    cleaned = re.sub(r"[`*_~]", "", title.strip().lower())
    cleaned = re.sub(r"[^\w\s-]", "", cleaned)
    return re.sub(r"\s+", "-", cleaned).strip("-")


def _collect_anchors(md_path: Path) -> set[str]:
    anchors: set[str] = set()
    in_fence = False
    for line in md_path.read_text(encoding="utf-8", errors="replace").splitlines():
        if _FENCE_RE.match(line):
            in_fence = not in_fence
            continue
        if in_fence:
            continue
        m = _HEADING_RE.match(line)
        if m:
            anchors.add(_slugify_heading(m.group(1)))
    return anchors


def check_docs_links(root: Path) -> list[Finding]:
    """Validate relative file links in repository Markdown files."""
    files = iter_repo_files(root, ("docs", "examples", "tests"), (".md",))
    for name in ("README.md", "AGENTS.md", "CHANGELOG.md"):
        p = root / name
        if p.is_file():
            files.append(p)

    findings: list[Finding] = []
    anchor_cache: dict[Path, set[str]] = {}

    for md_path in sorted(set(files), key=lambda p: p.as_posix()):
        rel = to_posix_rel(md_path, root)
        in_fence = False
        lines = md_path.read_text(encoding="utf-8", errors="replace").splitlines()
        for line_no, raw in enumerate(lines, start=1):
            if _FENCE_RE.match(raw):
                in_fence = not in_fence
                continue
            if in_fence:
                continue
            # Strip inline code spans so example markdown syntax doesn't false-trigger
            cleaned = re.sub(r"`[^`]*`", "", raw)
            for m in _LINK_RE.finditer(cleaned):
                target = m.group(1).strip()
                if not target or target.startswith(_EXTERNAL_SCHEMES) or target.startswith("#"):
                    continue
                target_path_str, _, anchor = target.partition("#")
                resolved = (md_path.parent / target_path_str).resolve()
                if not resolved.exists():
                    findings.append(
                        Finding(
                            rel,
                            line_no,
                            "docs-broken-link",
                            f"Target '{target_path_str}' does not exist",
                        )
                    )
                elif anchor and resolved.is_file() and resolved.suffix.lower() == ".md":
                    if resolved not in anchor_cache:
                        anchor_cache[resolved] = _collect_anchors(resolved)
                    if anchor.lower() not in anchor_cache[resolved]:
                        findings.append(
                            Finding(
                                rel,
                                line_no,
                                "docs-broken-anchor",
                                f"Anchor '#{anchor}' not found in '{target_path_str}'",
                            )
                        )
    return findings


def main(argv: list[str] | None = None) -> int:
    """CLI entrypoint."""
    parser = argparse.ArgumentParser(
        description="Check relative links in repository Markdown docs."
    )
    parser.add_argument("--root", type=Path, default=None, help="Repository root override")
    args = parser.parse_args(argv)

    root = resolve_repo_root(args.root)
    if not root.is_dir():
        print(f"error: repository root not found: {root}", file=sys.stderr)
        return EXIT_ERROR

    findings = check_docs_links(root)
    for f in findings:
        print(f.format())
    if not findings:
        print("check_docs_links: OK (0 broken links)")
    return EXIT_FAIL if findings else EXIT_OK


if __name__ == "__main__":
    raise SystemExit(main())
