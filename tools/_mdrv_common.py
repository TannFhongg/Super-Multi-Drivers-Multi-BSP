"""Shared utilities for mdrv Python quality gate scripts.

Owned by Agent 3 (Quality). Uses Python 3.11+ standard library only.
"""

from __future__ import annotations

import json
import os
import re
import subprocess
from collections.abc import Sequence
from dataclasses import dataclass
from pathlib import Path

EXIT_OK = 0
EXIT_FAIL = 1
EXIT_ERROR = 2

CROSS_DEBUG_PRESETS: tuple[str, ...] = ("bluepill-debug", "blackpill-debug", "h743-debug")
BOARD_MATRIX: tuple[tuple[str, str], ...] = (
    ("bluepill", "f1"),
    ("blackpill", "f4"),
    ("h743", "h7"),
)

_IGNORED_DIRS = frozenset(
    {
        ".git",
        ".mypy_cache",
        ".pytest_cache",
        ".ruff_cache",
        "__pycache__",
        "build",
        "out",
    }
)


@dataclass(frozen=True)
class Finding:
    """Represents a deterministic static-check finding."""

    path: str
    line: int
    rule: str
    detail: str

    def format(self) -> str:
        """Format finding as `file:line: rule: detail`."""
        return f"{self.path}:{self.line}: {self.rule}: {self.detail}"


@dataclass(frozen=True)
class ScannedLine:
    """One source line after comment/string tokenization."""

    line_no: int
    raw: str
    no_comments: str
    code_only: str


def resolve_repo_root(root_arg: str | Path | None = None) -> Path:
    """Resolve repository root relative to this module unless overridden."""
    if root_arg is not None:
        return Path(root_arg).resolve()
    return Path(__file__).resolve().parent.parent


def _find_preset_binary_dir(
    presets_by_name: dict[str, dict[str, object]],
    preset_name: str,
    seen: set[str],
) -> str:
    if preset_name in seen or preset_name not in presets_by_name:
        return ""
    seen.add(preset_name)
    entry = presets_by_name[preset_name]
    raw_bdir = entry.get("binaryDir")
    if isinstance(raw_bdir, str) and raw_bdir.strip():
        return raw_bdir.strip()
    inherits = entry.get("inherits")
    parents: list[str] = []
    if isinstance(inherits, str):
        parents = [inherits]
    elif isinstance(inherits, list):
        parents = [str(item) for item in inherits if isinstance(item, str)]
    for parent in parents:
        resolved = _find_preset_binary_dir(presets_by_name, parent, seen)
        if resolved:
            return resolved
    return ""


def resolve_preset_binary_dir(root: Path, preset_name: str) -> Path:
    """Resolve `binaryDir` from CMakePresets.json (walking `inherits`), else `build/<preset>`."""
    presets_file = root / "CMakePresets.json"
    if presets_file.is_file():
        try:
            data = json.loads(presets_file.read_text(encoding="utf-8"))
            by_name = {
                str(item["name"]): item
                for item in data.get("configurePresets", [])
                if isinstance(item, dict) and "name" in item
            }
            raw_bdir = _find_preset_binary_dir(by_name, preset_name, set())
            if raw_bdir:
                expanded = raw_bdir.replace("${sourceDir}", str(root)).replace(
                    "${presetName}", preset_name
                )
                return Path(expanded)
        except (json.JSONDecodeError, OSError):
            pass
    return root / "build" / preset_name


def to_posix_rel(path: Path, root: Path) -> str:
    """Return POSIX-style relative path string from repo root."""
    try:
        return path.resolve().relative_to(root.resolve()).as_posix()
    except ValueError:
        return path.as_posix()


def iter_repo_files(
    root: Path,
    subdirs: Sequence[str],
    suffixes: tuple[str, ...],
) -> list[Path]:
    """Deterministically collect matching files under specified subdirectories."""
    collected: list[Path] = []
    for sub in subdirs:
        base = root / sub
        if not base.exists():
            continue
        if base.is_file():
            if base.suffix.lower() in suffixes:
                collected.append(base)
            continue
        for dirpath, dirnames, filenames in os.walk(base):
            dirnames[:] = sorted(
                d for d in dirnames if d not in _IGNORED_DIRS and not d.startswith("build-")
            )
            for fname in sorted(filenames):
                if fname.lower().endswith(suffixes):
                    collected.append(Path(dirpath) / fname)
    return sorted(set(collected), key=lambda p: p.as_posix())


def scan_c_lines(text: str) -> list[ScannedLine]:
    """Tokenize C/C++ source line-by-line preserving line numbers.

    `no_comments` strips `//` and `/* ... */` comments (replacing comment text
    with single spaces to preserve token separation) while retaining string and
    character literals as well as `#include` directives.
    `code_only` additionally blanks out string and character literal contents.
    """
    raw_lines = text.splitlines()
    results: list[ScannedLine] = []
    in_block_comment = False

    for idx, raw in enumerate(raw_lines, start=1):
        nc_chars: list[str] = []
        co_chars: list[str] = []
        i = 0
        n = len(raw)
        in_string = False
        in_char = False
        escaped = False

        while i < n:
            ch = raw[i]
            nxt = raw[i + 1] if i + 1 < n else ""

            if in_block_comment:
                if ch == "*" and nxt == "/":
                    in_block_comment = False
                    nc_chars.append(" ")
                    co_chars.append(" ")
                    i += 2
                    continue
                i += 1
                continue

            if in_string:
                nc_chars.append(ch)
                if escaped:
                    escaped = False
                    co_chars.append(" ")
                elif ch == "\\":
                    escaped = True
                    co_chars.append(" ")
                elif ch == '"':
                    in_string = False
                    co_chars.append('"')
                else:
                    co_chars.append(" ")
                i += 1
                continue

            if in_char:
                nc_chars.append(ch)
                if escaped:
                    escaped = False
                    co_chars.append(" ")
                elif ch == "\\":
                    escaped = True
                    co_chars.append(" ")
                elif ch == "'":
                    in_char = False
                    co_chars.append("'")
                else:
                    co_chars.append(" ")
                i += 1
                continue

            if ch == "/" and nxt == "*":
                in_block_comment = True
                nc_chars.append(" ")
                co_chars.append(" ")
                i += 2
                continue
            if ch == "/" and nxt == "/":
                break
            if ch == '"':
                in_string = True
                nc_chars.append(ch)
                co_chars.append(ch)
                i += 1
                continue
            if ch == "'":
                in_char = True
                nc_chars.append(ch)
                co_chars.append(ch)
                i += 1
                continue

            nc_chars.append(ch)
            co_chars.append(ch)
            i += 1

        results.append(
            ScannedLine(
                line_no=idx,
                raw=raw,
                no_comments="".join(nc_chars),
                code_only="".join(co_chars),
            )
        )
    return results


def parse_env_file(path: Path) -> dict[str, str]:
    """Parse KEY=VALUE pairs from an env file (ignoring blanks and `#` comments)."""
    values: dict[str, str] = {}
    for raw_line in path.read_text(encoding="utf-8").splitlines():
        line = raw_line.strip()
        if not line or line.startswith("#"):
            continue
        if "=" not in line:
            raise ValueError(f"Invalid env line in {path}: {raw_line!r}")
        key, val = line.split("=", 1)
        values[key.strip()] = val.strip().strip('"').strip("'")
    return values


def parse_version_tuple(version_text: str) -> tuple[int, ...] | None:
    """Extract numeric version tuple like `(15, 2, 1)` from a string."""
    match = re.search(r"(\d+(?:\.\d+)*)", version_text)
    if not match:
        return None
    return tuple(int(part) for part in match.group(1).split("."))


def run_cmd(
    cmd: Sequence[str],
    cwd: Path | None = None,
    timeout_s: int = 120,
) -> subprocess.CompletedProcess[str]:
    """Execute subprocess without shell, forcing UTF-8 text decoding."""
    return subprocess.run(
        list(cmd),
        cwd=str(cwd) if cwd is not None else None,
        shell=False,
        capture_output=True,
        text=True,
        encoding="utf-8",
        errors="replace",
        timeout=timeout_s,
        check=False,
    )
