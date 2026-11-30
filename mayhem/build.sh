#!/usr/bin/env bash
#
# mayhem/build.sh — vimb: build upstream's unit tests (normal flags) and the
# libFuzzer harnesses in mayhem/harnesses/, linked against vimb's own objects
# compiled with $SANITIZER_FLAGS $DEBUG_FLAGS.
#
# Upstream builds src/*.o with plain make (config.mk: `override CFLAGS +=`, so a
# command-line CFLAGS adds to the pkg-config flags). The tree is shared between the
# two builds, so the objects are removed before each one; outputs go to
# mayhem/out/ (gitignored) and the fuzzers to /mayhem/<name>.
set -euo pipefail
[ -n "${SOURCE_DATE_EPOCH:-}" ] || unset SOURCE_DATE_EPOCH

: "${SANITIZER_FLAGS=-fsanitize=address,undefined -fno-sanitize-recover=all -fno-omit-frame-pointer}"
: "${DEBUG_FLAGS:=-g -gdwarf-3}"
: "${CC:=clang}" ; : "${CXX:=clang++}" ; : "${LIB_FUZZING_ENGINE:=-fsanitize=fuzzer}"
: "${MAYHEM_JOBS:=$(nproc)}"
: "${COVERAGE_FLAGS=}"
: "${SRC:=/mayhem}"
export SANITIZER_FLAGS DEBUG_FLAGS CC CXX LIB_FUZZING_ENGINE MAYHEM_JOBS COVERAGE_FLAGS

cd "$SRC"
OUT="$SRC/mayhem/out"
mkdir -p "$OUT/tests" "$OUT/obj"
LIBS="$(pkg-config --libs gtk4 webkitgtk-6.0)"
HARNESSES="fuzz_wildmatch fuzz_util_strings fuzz_shortcut fuzz_map fuzz_file_storage fuzz_ex_autocmd"

# generated headers (version.h is gitignored; config.h + scripts/scripts.h come from make)
make version.h
clean_objs() { rm -f src/*.o src/vimb.so src/vimb; }

# 1) upstream unit tests (tests/Makefile shape, NORMAL flags) linked against vimb.so
clean_objs
make -C src -j"$MAYHEM_JOBS" CC="$CC" CFLAGS="-O1 $COVERAGE_FLAGS" LDFLAGS="$COVERAGE_FLAGS" vimb.so
cp src/vimb.so "$OUT/tests/vimb.so"
for t in test-util test-shortcut test-handler test-file-storage test-util-file \
         test-util-completion test-shortcut-completion test-map; do
    # shellcheck disable=SC2046
    $CC -I. -std=c99 -O1 $COVERAGE_FLAGS $(pkg-config --cflags gtk4 webkitgtk-6.0) \
        -D_XOPEN_SOURCE=500 -D__BSD_VISIBLE -DPROJECT=\"vimb\" -DPROJECT_UCFIRST=\"Vimb\" \
        -o "$OUT/tests/$t" "tests/$t.c" -L"$OUT/tests" -l:vimb.so -Wl,-rpath,'$ORIGIN' \
        $LIBS $COVERAGE_FLAGS
done

# 2) the project again, sanitized + DWARF 3, for the fuzzers
clean_objs
# -fsanitize=fuzzer-no-link: SanCov edge instrumentation on the project code (the
# libFuzzer runtime itself is linked only into the fuzz binaries below).
# -fno-sanitize=function: the ONE relaxed UBSan check. bookmark.c/history.c pass
# line_to_bookmark/line_to_history (returning Bookmark*/History*) to
# util_strv_to_unique_list as (Util_Content_Func), a void *(*)(const char*, const char*);
# clang's -fsanitize=function flags that call (util.c:536) on every bookmark/history line.
# The cast is benign on every ABI vimb runs on; ASan and the rest of UBSan stay halting.
FUZZ_CFLAGS="$SANITIZER_FLAGS -fno-sanitize=function $DEBUG_FLAGS -fsanitize=fuzzer-no-link"
make -C src -j"$MAYHEM_JOBS" CC="$CC" CFLAGS="$FUZZ_CFLAGS" vimb.so
rm -f "$OUT"/obj/*.o
for o in src/*.o; do cp "$o" "$OUT/obj/"; done
# main.o carries `struct Vimb vb` and vb_* used everywhere; keep it but rename its
# main() so libFuzzer's / the standalone driver's main() is the entry point.
objcopy --redefine-sym main=vimb_upstream_main "$OUT/obj/main.o"

$CC $SANITIZER_FLAGS $DEBUG_FLAGS -c mayhem/lsan_off.c -o "$OUT/lsan_off.o"
$CC $SANITIZER_FLAGS $DEBUG_FLAGS -c "$STANDALONE_FUZZ_MAIN" -o "$OUT/standalone_main.o"
CFL="-I. -std=c99 $(pkg-config --cflags gtk4 webkitgtk-6.0) -D_XOPEN_SOURCE=500 -D__BSD_VISIBLE -DPROJECT=\"vimb\" -DPROJECT_UCFIRST=\"Vimb\""
for h in $HARNESSES; do
    # shellcheck disable=SC2086
    $CC $FUZZ_CFLAGS $CFL -c "mayhem/harnesses/$h.c" -o "$OUT/$h.o"
    # shellcheck disable=SC2086
    $CC $SANITIZER_FLAGS $DEBUG_FLAGS $LIB_FUZZING_ENGINE "$OUT/$h.o" "$OUT"/obj/*.o \
        "$OUT/lsan_off.o" $LIBS -lm -o "$SRC/$h"
    # shellcheck disable=SC2086
    $CC $SANITIZER_FLAGS $DEBUG_FLAGS "$OUT/standalone_main.o" "$OUT/$h.o" "$OUT"/obj/*.o \
        "$OUT/lsan_off.o" $LIBS -lm -o "$SRC/$h-standalone"
done
