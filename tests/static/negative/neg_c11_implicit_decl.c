// EXPECT_FAIL: implicit\s+declaration\s+of\s+function\s+'mdrv_nonexistent_helper'|undeclared\s+function\s+'mdrv_nonexistent_helper'|use\s+of\s+undeclared\s+identifier\s+'mdrv_nonexistent_helper'
// EXPECT_IDENT: mdrv_nonexistent_helper
// POSITIVE_CONTROL: positive/pos_c11_explicit_decl.c
// STD: c11
void call_undeclared(void);
void call_undeclared(void) {
    mdrv_nonexistent_helper();
}
