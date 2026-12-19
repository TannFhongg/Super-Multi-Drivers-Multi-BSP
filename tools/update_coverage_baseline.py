"""Update ci/coverage-baseline.json from a verified gcovr --json-summary file.

Owned by Agent 3 (Quality). Prevents accidental baseline downgrades unless --force.
"""

from __future__ import annotations

import argparse
import json
import sys
from pathlib import Path

from _mdrv_common import EXIT_ERROR, EXIT_FAIL, EXIT_OK, resolve_repo_root
from coverage_check import summarize_gcovr


def main(argv: list[str] | None = None) -> int:
    """CLI entrypoint."""
    parser = argparse.ArgumentParser(
        description="Update ci/coverage-baseline.json ratcheted values."
    )
    parser.add_argument("--root", type=Path, default=None, help="Repository root override")
    parser.add_argument("--summary", type=Path, required=True, help="gcovr --json-summary file")
    parser.add_argument("--commit", default="local", help="Commit SHA associated with measurement")
    parser.add_argument("--phase", default=None, help="Phase label (P0|P1|P2|P3|P4)")
    parser.add_argument("--check", action="store_true", help="Check if baseline would change")
    parser.add_argument(
        "--force",
        action="store_true",
        help="Allow baseline reduction (requires ADR)",
    )
    args = parser.parse_args(argv)

    root = resolve_repo_root(args.root)
    base_path = root / "ci" / "coverage-baseline.json"
    if not args.summary.is_file() or not base_path.is_file():
        print("error: missing summary or ci/coverage-baseline.json", file=sys.stderr)
        return EXIT_ERROR

    baseline = json.loads(base_path.read_text(encoding="utf-8"))
    summary = summarize_gcovr(json.loads(args.summary.read_text(encoding="utf-8")))
    portable = summary["portable"]

    old_line = float(baseline.get("overall", {}).get("line_pct", 0.0))
    new_line = portable["line_pct"]
    if new_line < old_line and not args.force:
        print(
            f"error: refusing to lower baseline line_pct from {old_line:.2f}% "
            f"to {new_line:.2f}% without --force",
            file=sys.stderr,
        )
        return EXIT_FAIL

    updated = {
        "schema_version": 1,
        "phase": args.phase or baseline.get("phase", "P0"),
        "commit": args.commit,
        "scope": baseline.get(
            "scope", ["src/core", "src/i2c", "src/spi", "src/uart", "src/dma", "src/can"]
        ),
        "overall": {
            "line_pct": portable["line_pct"],
            "branch_pct": portable["branch_pct"],
        },
        "modules": {
            mod: {"line_pct": vals["line_pct"], "branch_pct": vals["branch_pct"]}
            for mod, vals in summary["modules"].items()
        },
    }

    if args.check:
        if updated != baseline:
            print("coverage baseline differs from measured summary")
            return EXIT_FAIL
        print("coverage baseline up to date")
        return EXIT_OK

    base_path.write_text(json.dumps(updated, indent=2) + "\n", encoding="utf-8")
    print(f"Updated {base_path} (line={new_line:.2f}%, branch={portable['branch_pct']}%)")
    return EXIT_OK


if __name__ == "__main__":
    raise SystemExit(main())
