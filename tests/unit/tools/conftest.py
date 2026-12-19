"""Pytest fixtures for mdrv Python tool tests."""

from __future__ import annotations

import sys
from pathlib import Path

import pytest

TOOLS_DIR = Path(__file__).resolve().parents[3] / "tools"
if str(TOOLS_DIR) not in sys.path:
    sys.path.insert(0, str(TOOLS_DIR))


@pytest.fixture()
def fake_repo(tmp_path: Path) -> Path:
    """Create a minimal temporary repo layout with default CI config files."""
    repo = tmp_path / "repo"
    (repo / "include" / "mdrv").mkdir(parents=True)
    (repo / "src" / "core").mkdir(parents=True)
    (repo / "src" / "uart").mkdir(parents=True)
    (repo / "src" / "port" / "common").mkdir(parents=True)
    (repo / "src" / "port" / "f1").mkdir(parents=True)
    (repo / "src" / "port" / "f4").mkdir(parents=True)
    (repo / "src" / "port" / "h7").mkdir(parents=True)
    (repo / "boards" / "bluepill").mkdir(parents=True)
    (repo / "boards" / "blackpill").mkdir(parents=True)
    (repo / "boards" / "h743vit6").mkdir(parents=True)
    (repo / "examples" / "uart_echo").mkdir(parents=True)
    (repo / "tests" / "static" / "negative").mkdir(parents=True)
    (repo / "ci" / "cppcheck").mkdir(parents=True)
    (repo / "docs").mkdir(parents=True)

    real_root = Path(__file__).resolve().parents[3]
    for rel in (
        "ci/quality-thresholds.json",
        "ci/coverage-baseline.json",
        "ci/size-baseline.json",
        "ci/toolchain-versions.env",
        "ci/cppcheck/suppressions.txt",
    ):
        src = real_root / rel
        if src.is_file():
            dst = repo / rel
            dst.parent.mkdir(parents=True, exist_ok=True)
            dst.write_text(src.read_text(encoding="utf-8"), encoding="utf-8")
    return repo
