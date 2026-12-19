"""Verify shadow CMSIS headers stay synchronized with vendored third_party headers."""

from __future__ import annotations

import re
import shutil
import subprocess
from pathlib import Path

import pytest
from _mdrv_common import resolve_repo_root


def _extract_struct_fields(struct_body: str) -> list[str]:
    fields: list[str] = []
    for line in struct_body.splitlines():
        clean = re.sub(r"/\*.*?\*/", "", line).strip()
        if not clean:
            continue
        match = re.search(r"\b([A-Za-z_][A-Za-z0-9_]*)\s*(?:\[\d+\])?\s*;", clean)
        if match:
            fields.append(match.group(1))
    return fields


@pytest.mark.parametrize(
    ("fam", "umbrella", "dev_hdr", "cmsis_rel", "structs"),
    [
        (
            "f1",
            "stm32f1xx.h",
            "stm32f103xb.h",
            "third_party/cmsis_device_f1/Include/stm32f103xb.h",
            ("RCC_TypeDef", "DMA_TypeDef", "DMA_Channel_TypeDef", "USART_TypeDef"),
        ),
        (
            "f4",
            "stm32f4xx.h",
            "stm32f411xe.h",
            "third_party/cmsis_device_f4/Include/stm32f411xe.h",
            ("RCC_TypeDef", "DMA_TypeDef", "DMA_Stream_TypeDef", "USART_TypeDef"),
        ),
        (
            "h7",
            "stm32h7xx.h",
            "stm32h743xx.h",
            "third_party/cmsis_device_h7/Include/stm32h743xx.h",
            (
                "RCC_TypeDef",
                "DMA_TypeDef",
                "DMA_Stream_TypeDef",
                "DMAMUX_Channel_TypeDef",
                "DMAMUX_ChannelStatus_TypeDef",
                "USART_TypeDef",
            ),
        ),
    ],
)
def test_shadow_headers_match_vendored_cmsis(
    tmp_path: Path,
    fam: str,
    umbrella: str,
    dev_hdr: str,
    cmsis_rel: str,
    structs: tuple[str, ...],
) -> None:
    root = resolve_repo_root()
    sh_hdr = root / "tests" / "mocks" / "regs" / "shadow" / fam / dev_hdr
    cm_hdr = root / cmsis_rel
    assert sh_hdr.is_file()
    assert cm_hdr.is_file()

    sh_txt = sh_hdr.read_text(encoding="utf-8")
    cm_txt = cm_hdr.read_text(encoding="utf-8", errors="replace")

    for match in re.finditer(
        r"^#define\s+((?:RCC|DMA|DMAMUX|USART)_[A-Za-z0-9_]+_Pos)\s+\((\d+U)\)",
        sh_txt,
        re.M,
    ):
        name, val = match.group(1), match.group(2)
        cm_match = re.search(rf"^#define\s+{name}\s+\((\d+U)\)", cm_txt, re.M)
        assert cm_match is not None, f"{fam}: missing {name} in vendored CMSIS"
        assert cm_match.group(1) == val, f"{fam}: {name} shadow={val} cmsis={cm_match.group(1)}"

    # Every shadow peripheral macro (masks, bare aliases, field values such as
    # STOP_1/DIR_0/FTH_0) must match the vendored definition exactly after
    # comment/whitespace normalisation. Shadow-only convenience aliases are
    # checked against their vendored target instead.
    allowed_shadow_aliases = {
        "h7": {
            "USART_CR1_RXNEIE": "USART_CR1_RXNEIE_RXFNEIE",
            "USART_CR1_TXEIE": "USART_CR1_TXEIE_TXFNFIE",
        }
    }.get(fam, {})

    def _norm(value: str) -> str:
        return re.sub(r"\s+", "", re.sub(r"/\*.*?\*/", "", value).strip())

    cm_defs_map: dict[str, str] = {}
    for m in re.finditer(r"^#define\s+([A-Za-z0-9_]+)\s+(.*)$", cm_txt, re.M):
        cm_defs_map.setdefault(m.group(1), _norm(m.group(2)))
    sh_count = 0
    for m in re.finditer(r"^#define\s+([A-Za-z0-9_]+)\s+(.*)$", sh_txt, re.M):
        name, raw = m.group(1), m.group(2)
        if not re.match(r"^(?:RCC|DMA|DMAMUX|USART)_", name):
            continue
        if name.endswith("_BASE"):
            continue
        sh_val = _norm(raw)
        sh_count += 1
        if name in cm_defs_map:
            assert sh_val == cm_defs_map[name], (
                f"{fam}: {name} shadow={sh_val!r} cmsis={cm_defs_map[name]!r}"
            )
        else:
            target = allowed_shadow_aliases.get(name)
            assert target is not None, f"{fam}: {name} not present in vendored CMSIS"
            assert target in cm_defs_map, f"{fam}: vendored target {target} missing"
            assert sh_val == cm_defs_map[target], (
                f"{fam}: {name} shadow={sh_val!r} vendored {target}={cm_defs_map[target]!r}"
            )
    assert sh_count > 100, f"{fam}: suspiciously few shadow macros checked ({sh_count})"

    for match in re.finditer(r"^\s+([A-Za-z0-9_]+_IRQn)\s*=\s*(\d+)", sh_txt, re.M):
        name, val = match.group(1), match.group(2)
        cm_match = re.search(rf"^\s*{name}\s*=\s*(\d+)\s*,", cm_txt, re.M)
        assert cm_match is not None, f"{fam}: missing {name} in vendored CMSIS"
        assert cm_match.group(1) == val, f"{fam}: {name} shadow={val} cmsis={cm_match.group(1)}"

    prints: list[str] = []
    cm_defs: list[str] = []
    for st in structs:
        ms = re.search(rf"typedef struct\s*\{{([^{{}}]*)\}}\s*{st}\s*;", sh_txt, re.S)
        mc = re.search(rf"typedef struct\s*\{{([^{{}}]*)\}}\s*{st}\s*;", cm_txt, re.S)
        assert ms is not None, f"{fam}: shadow missing {st}"
        assert mc is not None, f"{fam}: cmsis missing {st}"
        cm_defs.append(mc.group(0))
        fs_sh = _extract_struct_fields(ms.group(1))
        fs_cm = _extract_struct_fields(mc.group(1))
        assert fs_sh == fs_cm, f"{fam}: {st} field mismatch"
        for field in fs_sh:
            prints.append(
                f'printf("{fam}.{st}.{field}=%lu\\n", (unsigned long)offsetof({st}, {field}));'
            )
        prints.append(f'printf("{fam}.{st}.SIZE=%lu\\n", (unsigned long)sizeof({st}));')

    # Verify F1 intentionally omits OVER8 while F4/H7 define it.
    if fam == "f1":
        assert "USART_CR1_OVER8" not in sh_txt
    else:
        assert "USART_CR1_OVER8_Pos" in sh_txt

    gcc_bin = shutil.which("gcc")
    if gcc_bin is None:
        pytest.skip("gcc not available on PATH")

    outputs: dict[str, str] = {}
    shadow_inc = root / "tests" / "mocks" / "regs" / "shadow" / fam
    for tag, hdr_code, inc_args in (
        ("shadow", f'#include "{umbrella}"', ["-I", str(shadow_inc)]),
        (
            "cmsis",
            "#include <stdint.h>\n#define __IO volatile\n" + "\n".join(cm_defs),
            [],
        ),
    ):
        src = tmp_path / f"{fam}_{tag}.c"
        exe = tmp_path / f"{fam}_{tag}.exe"
        src.write_text(
            "\n".join(
                [
                    "#include <stddef.h>",
                    "#include <stdio.h>",
                    "#include <stdint.h>",
                    hdr_code,
                    "int main(void) {",
                    *prints,
                    "return 0; }",
                    "",
                ]
            ),
            encoding="utf-8",
        )
        subprocess.run([gcc_bin, "-std=c11", *inc_args, str(src), "-o", str(exe)], check=True)
        outputs[tag] = subprocess.run([str(exe)], check=True, capture_output=True, text=True).stdout

    assert outputs["shadow"] == outputs["cmsis"]
