# Static ABI & Layout Checks (`tests/static/abi/`)

Owned by Agent 3 (Quality).

In P1+ (after A1 freezes `include/mdrv/*.h` handle layouts), host ABI checks verify:
- `sizeof` and `alignof` invariants of caller-owned handle storage (`priv` arrays)
  and public configuration structs.
- Public headers depend only on `<stdint.h>`, `<stddef.h>`, and `<stdbool.h>`.
- Cross-build `_Static_assert` checks in `src/port/` enforce `sizeof(port_state) <= sizeof(pub_priv)`.
