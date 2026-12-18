# Hardware-in-the-Loop (HIL) Suite (`tests/hil/`)

Owned by Agent 3 (Quality).

HIL scripts (`pytest` + OpenOCD/pyOCD) are executed only manually or on dedicated
self-hosted runners (never default GitHub-hosted CI). Peripheral state remains
`UNTESTED-HW` until real hardware execution logs for a matching commit SHA are
archived under `tests/hil/reports/` and reported to A2 for `docs/hw/status.md`.
