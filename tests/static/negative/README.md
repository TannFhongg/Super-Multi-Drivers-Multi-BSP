# Negative Compile Tests (`tests/static/negative/`)

Owned by Agent 3 (Quality). Executed via `python tools/check_negative_compile.py`
and registered as the `static_negative_compile` CTest target.

## File Metadata Format

Every `.c` or `.cpp` file must start with:

- `// EXPECT_FAIL: <regex>` (required): case-insensitive regex matching compiler diagnostic.
- `// STD: c11|c++17` (optional): overrides standard inferred from file extension.
- `// FLAGS: <flags>` (optional): extra `-D` or warning flags for the case.
- `// REQUIRE_HEADER: <mdrv/header.h>` (optional): skips only if `--allow-missing-headers`
  is explicitly passed during P0 pre-skeleton validation.
