/* Leaks are not the bug class fuzzed here; keep ASan + UBSan, turn off LeakSanitizer. */
int __lsan_is_turned_off(void) { return 1; }
