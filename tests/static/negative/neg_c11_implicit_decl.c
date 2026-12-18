// EXPECT_FAIL: implicit declaration|was not declared
// STD: c11
void call_undeclared(void) {
    mdrv_nonexistent_helper();
}
