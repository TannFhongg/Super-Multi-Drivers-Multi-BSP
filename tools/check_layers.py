"""Enforce architectural dependency layers and preprocessor guard rules.

Owned by Agent 3 (Quality).
Implements dependency matrix from 01_AGENT_ARCHITECT.md, 02_AGENT_DRIVERS.md,
and 03_AGENT_QUALITY.md §4.2.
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

_INCLUDE_RE = re.compile(r'^\s*#\s*include\s*([<"])([^>"]+)[>"]')
_IFDEF_RE = re.compile(r"^\s*#\s*(?:ifdef|ifndef)\s+([A-Za-z_][A-Za-z0-9_]*)")
_DEFINED_RE = re.compile(r"\bdefined\s*\(\s*([A-Za-z_][A-Za-z0-9_]*)\s*\)")
_DEFINED_BARE_RE = re.compile(r"\bdefined\s+([A-Za-z_][A-Za-z0-9_]*)")
_IF_IDENT_RE = re.compile(r"^\s*#\s*(?:if|elif)\b(.*)")

_PUBLIC_STD_HEADERS = frozenset({"stdint.h", "stddef.h", "stdbool.h"})
_PORTABLE_STD_HEADERS = frozenset(
    {"stdint.h", "stddef.h", "stdbool.h", "limits.h", "string.h", "stdalign.h"}
)
_PERIPHS = frozenset({"i2c", "spi", "uart", "dma", "can"})
_FAMILIES = ("f1", "f4", "h7")
_BOARD_TO_FAMILY = {
    "bluepill": "f1",
    "blackpill": "f4",
    "h743vit6": "h7",
}

_CMSIS_ANY_RE = re.compile(r"(?:^|/)(?:stm32[a-z0-9_]+|core_cm[0-9a-z_]+|cmsis_[a-z0-9_]+)\.h$")
_CMSIS_FAMILY_RE = re.compile(r"(?:^|/)(?:stm32(f1|f4|h7)[a-z0-9_]*|core_cm(3|4|7)[a-z0-9_]*)\.h$")
_CM_TO_FAMILY = {"3": "f1", "4": "f4", "7": "h7"}

_ALLOWED_SRC_GUARDS_RE = re.compile(
    r"^(?:"
    r"MDRV_FAMILY_(?:F1|F4|H7)"
    r"|MDRV_IP_[A-Z0-9_]+"
    r"|MDRV_HAS_[A-Z0-9_]+"
    r"|MDRV_ENABLE_[A-Z0-9_]+"
    r"|MDRV_[A-Z0-9_]+_DEFINE_IRQ_HANDLERS"
    r"|MDRV_HOST_TEST"
    r"|MDRV_ASSERT[A-Z0-9_]*"
    r"|MDRV_USE_[A-Z0-9_]+"
    r"|MDRV_[A-Z0-9_]+_H"
    r"|__cplusplus"
    r"|__GNUC__"
    r"|__clang__"
    r"|__ARMCC_VERSION"
    r"|__STDC_VERSION__"
    r"|NDEBUG"
    r"|DEBUG"
    r")$"
)


def _classify_file(rel_posix: str) -> tuple[str, str]:
    """Return `(zone, subzone)` for a normalized POSIX path."""
    parts = rel_posix.split("/")
    top = parts[0]
    if top == "include" and len(parts) >= 2 and parts[1] == "mdrv":
        return ("public_include", "mdrv")
    if top == "src" and len(parts) >= 2:
        sub = parts[1]
        if sub == "core":
            return ("src_core", "core")
        if sub in _PERIPHS:
            return ("src_periph", sub)
        if sub == "port" and len(parts) >= 3:
            fam = parts[2]
            if fam == "common":
                return ("port_common", "common")
            if fam in _FAMILIES:
                return ("port_family", fam)
        return ("src_other", sub)
    if top == "boards" and len(parts) >= 2:
        return ("boards", parts[1])
    if top == "examples":
        return ("examples", parts[1] if len(parts) >= 2 else "")
    if top == "tests":
        return ("tests", parts[1] if len(parts) >= 2 else "")
    return ("other", "")


def _is_mdrv_public_header(inc: str) -> bool:
    return inc.startswith("mdrv/") or (
        "/" not in inc and inc.endswith(".h") and not inc.startswith("stm32")
    )


def _check_include_target(
    rel_posix: str,
    zone: str,
    subzone: str,
    line_no: int,
    delim: str,
    inc: str,
) -> Finding | None:
    inc_norm = inc.replace("\\", "/")

    if ".." in Path(inc_norm).parts:
        return Finding(
            rel_posix,
            line_no,
            "layer-relative-escape",
            f"Relative parent include '{inc_norm}' is forbidden",
        )

    if inc_norm.startswith("tests/") and zone != "tests":
        return Finding(
            rel_posix,
            line_no,
            "layer-reverse-test-include",
            f"Production/example code cannot include '{inc_norm}'",
        )

    if zone == "public_include":
        if delim == "<":
            if inc_norm in _PUBLIC_STD_HEADERS:
                return None
            if inc_norm.startswith("mdrv/"):
                return None
            return Finding(
                rel_posix,
                line_no,
                "layer-public-header-leak",
                f"Public header may only include stdint/stddef/stdbool or mdrv/*, got <{inc_norm}>",
            )
        if inc_norm.startswith("mdrv/") or "/" not in inc_norm:
            if _CMSIS_ANY_RE.search(inc_norm):
                return Finding(
                    rel_posix,
                    line_no,
                    "layer-public-cmsis",
                    f"CMSIS leak in public header: {inc_norm}",
                )
            return None
        return Finding(
            rel_posix,
            line_no,
            "layer-public-private-include",
            f"Public header cannot include non-public header '{inc_norm}'",
        )

    if zone == "src_core":
        if delim == "<" and inc_norm in _PORTABLE_STD_HEADERS:
            return None
        if inc_norm.startswith("mdrv/") or inc_norm.startswith("core/") or "/" not in inc_norm:
            if _CMSIS_ANY_RE.search(inc_norm):
                return Finding(
                    rel_posix,
                    line_no,
                    "layer-core-cmsis",
                    f"src/core cannot include CMSIS: {inc_norm}",
                )
            return None
        return Finding(
            rel_posix,
            line_no,
            "layer-core-violation",
            f"src/core cannot include '{inc_norm}'",
        )

    if zone == "src_periph":
        if delim == "<" and inc_norm in _PORTABLE_STD_HEADERS:
            return None
        if _CMSIS_ANY_RE.search(inc_norm):
            return Finding(
                rel_posix,
                line_no,
                "layer-portable-cmsis",
                f"Portable driver '{subzone}' cannot include CMSIS header '{inc_norm}'",
            )
        if inc_norm.startswith(("port/", "src/port/", "boards/")):
            return Finding(
                rel_posix,
                line_no,
                "layer-portable-hw",
                f"Portable driver cannot include '{inc_norm}'",
            )
        if inc_norm.startswith("core/") or inc_norm.startswith("src/core/"):
            if inc_norm.endswith(("_priv.h", "_internal.h")):
                return Finding(
                    rel_posix,
                    line_no,
                    "layer-core-private",
                    f"Cannot include private core header '{inc_norm}'",
                )
            return None
        for other in _PERIPHS:
            if other != subzone and (
                inc_norm.startswith(f"{other}/") or inc_norm.startswith(f"src/{other}/")
            ):
                return Finding(
                    rel_posix,
                    line_no,
                    "layer-cross-periph-private",
                    f"Driver '{subzone}' cannot include private header '{inc_norm}'",
                )
        if (
            inc_norm.startswith("mdrv/")
            or inc_norm.startswith(f"{subzone}/")
            or inc_norm.startswith(f"src/{subzone}/")
            or "/" not in inc_norm
        ):
            return None
        return Finding(
            rel_posix,
            line_no,
            "layer-portable-disallowed",
            f"Disallowed include '{inc_norm}' in src/{subzone}/",
        )

    if zone == "port_common":
        if inc_norm.startswith(("boards/", "examples/")):
            return Finding(
                rel_posix, line_no, "layer-port-common-violation", f"Cannot include '{inc_norm}'"
            )
        for p in _PERIPHS:
            if inc_norm.startswith(f"{p}/") or inc_norm.startswith(f"src/{p}/"):
                return Finding(
                    rel_posix,
                    line_no,
                    "layer-port-common-periph",
                    f"port/common cannot include peripheral header '{inc_norm}'",
                )
        return None

    if zone == "port_family":
        if inc_norm.startswith(("boards/", "examples/")):
            return Finding(
                rel_posix,
                line_no,
                "layer-port-boards",
                f"port/{subzone} cannot include '{inc_norm}'",
            )
        for fam in _FAMILIES:
            if fam != subzone and (
                inc_norm.startswith(f"port/{fam}/")
                or inc_norm.startswith(f"src/port/{fam}/")
                or inc_norm.startswith(f"{fam}/")
            ):
                return Finding(
                    rel_posix,
                    line_no,
                    "layer-cross-family",
                    f"port/{subzone} cannot include other family header '{inc_norm}'",
                )
        fam_match = _CMSIS_FAMILY_RE.search(inc_norm)
        if fam_match:
            hdr_fam = fam_match.group(1) or _CM_TO_FAMILY.get(fam_match.group(2) or "", "")
            if hdr_fam and hdr_fam != subzone:
                return Finding(
                    rel_posix,
                    line_no,
                    "layer-cross-family-cmsis",
                    f"port/{subzone} cannot include {hdr_fam} CMSIS header '{inc_norm}'",
                )
        for p in _PERIPHS:
            if (
                inc_norm.startswith((f"{p}/", f"src/{p}/"))
                and not inc_norm.endswith(f"{p}_port.h")
            ):
                return Finding(
                    rel_posix,
                    line_no,
                    "layer-port-nonport-periph",
                    f"port/{subzone} only allows *_port.h from periph dirs, got '{inc_norm}'",
                )
        return None

    if zone == "boards":
        if inc_norm.startswith("examples/"):
            return Finding(
                rel_posix, line_no, "layer-board-example", f"boards/ cannot include '{inc_norm}'"
            )
        for p in _PERIPHS:
            if inc_norm.startswith((f"{p}/", f"src/{p}/")):
                return Finding(
                    rel_posix,
                    line_no,
                    "layer-board-driver",
                    f"boards/ cannot include driver header '{inc_norm}'",
                )
        if inc_norm.startswith(("port/", "src/port/")) and not inc_norm.startswith(
            ("port/common/", "src/port/common/")
        ):
            return Finding(
                rel_posix,
                line_no,
                "layer-board-port-family",
                f"boards/ may only use port/common/, got '{inc_norm}'",
            )
        for other_board in _BOARD_TO_FAMILY:
            if other_board != subzone and (
                inc_norm.startswith(f"boards/{other_board}/")
                or inc_norm.startswith(f"{other_board}/")
            ):
                return Finding(
                    rel_posix,
                    line_no,
                    "layer-cross-board",
                    f"boards/{subzone} cannot include '{inc_norm}'",
                )
        expected_fam = _BOARD_TO_FAMILY.get(subzone, "")
        fam_match = _CMSIS_FAMILY_RE.search(inc_norm)
        if fam_match and expected_fam:
            hdr_fam = fam_match.group(1) or _CM_TO_FAMILY.get(fam_match.group(2) or "", "")
            if hdr_fam and hdr_fam != expected_fam:
                return Finding(
                    rel_posix,
                    line_no,
                    "layer-board-wrong-cmsis",
                    f"boards/{subzone} ({expected_fam}) cannot include {hdr_fam}: '{inc_norm}'",
                )
        return None

    if zone == "examples":
        if inc_norm.startswith(("src/", "boards/", "third_party/", "port/", "core/")):
            return Finding(
                rel_posix,
                line_no,
                "layer-example-private",
                f"examples/ may only include public mdrv/* headers, got '{inc_norm}'",
            )
        if _CMSIS_ANY_RE.search(inc_norm):
            return Finding(
                rel_posix,
                line_no,
                "layer-example-cmsis",
                f"examples/ cannot include CMSIS directly: '{inc_norm}'",
            )
        for p in _PERIPHS:
            if inc_norm.endswith(f"{p}_port.h"):
                return Finding(
                    rel_posix,
                    line_no,
                    "layer-example-port",
                    f"examples/ cannot include private port header '{inc_norm}'",
                )
        if delim == '"' and not _is_mdrv_public_header(inc_norm):
            return Finding(
                rel_posix,
                line_no,
                "layer-example-disallowed",
                f"examples/ cannot include '{inc_norm}'",
            )
    return None


def _check_src_guards(rel_posix: str, zone: str, line_no: int, line: str) -> list[Finding]:
    findings: list[Finding] = []
    if not zone.startswith("src_") and zone not in {"port_common", "port_family"}:
        return findings

    if "BOARD_" in line and re.match(r"^\s*#\s*(?:if|ifdef|ifndef|elif)\b", line):
        findings.append(
            Finding(
                rel_posix,
                line_no,
                "layer-board-ifdef-in-src",
                "Board-specific #ifdef/#if BOARD_* is forbidden inside src/",
            )
        )
        return findings

    if zone == "src_periph":
        macros: list[str] = []
        m_ifdef = _IFDEF_RE.match(line)
        if m_ifdef:
            macros.append(m_ifdef.group(1))
        m_if = _IF_IDENT_RE.match(line)
        if m_if:
            expr = m_if.group(1)
            macros.extend(_DEFINED_RE.findall(expr))
            macros.extend(_DEFINED_BARE_RE.findall(expr))
        for macro in macros:
            if macro.startswith("STM32"):
                findings.append(
                    Finding(
                        rel_posix,
                        line_no,
                        "layer-chip-ifdef-in-portable",
                        f"Chip macro '{macro}' forbidden in portable driver; "
                        "use MDRV_FAMILY_*/MDRV_IP_*/MDRV_HAS_*",
                    )
                )
            elif not _ALLOWED_SRC_GUARDS_RE.match(macro):
                # Allow conventional file header include guards matching filename stem
                stem = Path(rel_posix).stem.upper()
                if macro == f"{stem}_H" or macro.endswith("_PORT_H"):
                    continue
                findings.append(
                    Finding(
                        rel_posix,
                        line_no,
                        "layer-unapproved-guard-in-src",
                        f"Unapproved #if/#ifdef guard '{macro}' in portable src/ "
                        "(use MDRV_FAMILY_*/MDRV_IP_*/MDRV_HAS_*)",
                    )
                )
    return findings


def check_layers(root: Path) -> list[Finding]:
    """Run all architecture layer checks under `root`."""
    files = iter_repo_files(
        root,
        ("include", "src", "boards", "examples", "tests"),
        (".c", ".h", ".cpp", ".hpp"),
    )
    findings: list[Finding] = []
    for fpath in files:
        rel_posix = to_posix_rel(fpath, root)
        zone, subzone = _classify_file(rel_posix)
        if zone == "other":
            continue
        text = fpath.read_text(encoding="utf-8", errors="replace")
        for scanned in scan_c_lines(text):
            line = scanned.no_comments
            m_inc = _INCLUDE_RE.match(line)
            if m_inc:
                delim, inc = m_inc.group(1), m_inc.group(2)
                f = _check_include_target(rel_posix, zone, subzone, scanned.line_no, delim, inc)
                if f is not None:
                    findings.append(f)
            findings.extend(_check_src_guards(rel_posix, zone, scanned.line_no, line))
    return findings


def main(argv: list[str] | None = None) -> int:
    """CLI entrypoint."""
    parser = argparse.ArgumentParser(
        description="Enforce mdrv architectural include layering and src/ guard rules."
    )
    parser.add_argument("--root", type=Path, default=None, help="Repository root override")
    parser.add_argument("--json", action="store_true", help="Emit JSON report")
    args = parser.parse_args(argv)

    root = resolve_repo_root(args.root)
    if not root.is_dir():
        print(f"error: repository root does not exist: {root}", file=sys.stderr)
        return EXIT_ERROR

    findings = check_layers(root)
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
            print("check_layers: OK (0 violations)")

    return EXIT_FAIL if findings else EXIT_OK


if __name__ == "__main__":
    raise SystemExit(main())
