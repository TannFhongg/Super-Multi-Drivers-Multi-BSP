# Negative Compile Tests (`tests/static/negative/`)

Owned by Agent 3 (Quality). Executed via `python tools/check_negative_compile.py`
and registered as the `static_negative_compile` CTest target.

## File Metadata Format

Every `.c` or `.cpp` negative test file under `tests/static/negative/` must start with:

- `// EXPECT_FAIL: <regex>` (required): regex matched ONLY against extracted compiler
  diagnostic message bodies (never file paths, echoed source lines, or `note:` lines).
  Generic alternatives such as bare `error` or `.*` are rejected with exit code 2.
- `// EXPECT_IDENT: <identifier>` (optional/recommended): exact identifier token required
  inside the matching compiler diagnostic message.
- `// FORBID_DIAG: <regex>` (optional): fails if any diagnostic matches an unwanted error.
- `// POSITIVE_CONTROL: <relative path>` (recommended): paired valid control compiled with
  the same compiler and include directories to catch unrelated header breakages.
- `// FAMILY: f1|f4|h7` (optional): selects `MDRV_FAMILY_*` and per-family generated `caps.h`
  include path when `--family-include` is configured.
- `// STD: c11|c++17` (optional): overrides standard inferred from file extension.
- `// FLAGS: <flags>` (optional): extra flags for the case (no forced feature overrides).
- `// REQUIRE_HEADER: <mdrv/header.h>` (optional): skips ONLY when `--pre-skeleton` is
  explicitly passed and `<repo>/include/mdrv` does not yet exist.
