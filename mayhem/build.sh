#!/usr/bin/env bash
# mayhem/build.sh — builds HeadsetControl's fuzz harnesses (sanitized + SanCov-instrumented library,
# linked against a fuzz-input-backed fake hidapi) and the upstream unit-test suite (normal flags).
set -euo pipefail
[ -n "${SOURCE_DATE_EPOCH:-}" ] || unset SOURCE_DATE_EPOCH
: "${SANITIZER_FLAGS=-fsanitize=address,undefined -fno-sanitize-recover=all -fno-omit-frame-pointer}"
: "${DEBUG_FLAGS:=-g -gdwarf-3}"
: "${CC:=clang}" ; : "${CXX:=clang++}" ; : "${LIB_FUZZING_ENGINE:=-fsanitize=fuzzer}"
: "${MAYHEM_JOBS:=$(nproc)}"
: "${COVERAGE_FLAGS=}"
: "${STANDALONE_FUZZ_MAIN:=/opt/mayhem/StandaloneFuzzTargetMain.c}"
export SANITIZER_FLAGS DEBUG_FLAGS CC CXX LIB_FUZZING_ENGINE MAYHEM_JOBS COVERAGE_FLAGS

cd "$SRC"
HIDAPI_INC=/usr/include/hidapi
# build/ is gitignored upstream, so `git clean -ffdX` removes both trees.
FUZZ_BUILD=build/mayhem-fuzz
TEST_BUILD=build/mayhem-tests

# 1) The library, sanitized + coverage-instrumented (SanCov via fuzzer-no-link), DWARF 3.
FUZZ_CXXFLAGS="$SANITIZER_FLAGS -fsanitize=fuzzer-no-link $DEBUG_FLAGS"
cmake -S . -B "$FUZZ_BUILD" -DCMAKE_BUILD_TYPE=Debug -DBUILD_UNIT_TESTS=OFF \
      -DHEADSETCONTROL_VERSION=0.0.0-mayhem \
      -DCMAKE_C_FLAGS="$FUZZ_CXXFLAGS" -DCMAKE_CXX_FLAGS="$FUZZ_CXXFLAGS" \
      -DCMAKE_CXX_FLAGS_DEBUG="-O1"
cmake --build "$FUZZ_BUILD" -j"$MAYHEM_JOBS" --target headsetcontrol_lib
LIB="$FUZZ_BUILD/libheadsetcontrol.a"

# 2) Harness objects (shared fake hidapi, CLI sources renamed main -> hc_main).
OBJ="$FUZZ_BUILD/mayhem-obj"
mkdir -p "$OBJ"
INC=(-std=c++20 -I"$SRC/lib" -I"$SRC/lib/devices" -I"$SRC/cli" -I"$HIDAPI_INC" -I"$SRC/mayhem/harness")
cxx() { $CXX $FUZZ_CXXFLAGS -O1 "${INC[@]}" "$@"; }
cxx -c mayhem/harness/fake_hidapi.cpp -o "$OBJ/fake_hidapi.o"
$CXX $SANITIZER_FLAGS $DEBUG_FLAGS -c mayhem/lsan_off.cc -o "$OBJ/lsan_off.o"
$CC $SANITIZER_FLAGS $DEBUG_FLAGS -c "$STANDALONE_FUZZ_MAIN" -o "$OBJ/standalone_main.o"
cxx -Dmain=hc_main -c cli/main.cpp -o "$OBJ/cli_main.o"
cxx -c cli/dev.cpp -o "$OBJ/cli_dev.o"
cxx -c cli/output/output.cpp -o "$OBJ/cli_output.o"

# -Wl,-z,now: bind every dynamic symbol (glibc IFUNCs, libstdc++ helpers) at load time, so no lazy
# PLT resolution runs inside an input; Mayhem's symbolic executor died mid-input without it.
LDNOW=-Wl,-z,now
link_both() { # name objs...
  local name="$1"; shift
  $CXX $SANITIZER_FLAGS $DEBUG_FLAGS $LDNOW $LIB_FUZZING_ENGINE "$@" "$OBJ/fake_hidapi.o" "$OBJ/lsan_off.o" \
       "$LIB" -lm -o "$SRC/$name"
  $CXX $SANITIZER_FLAGS $DEBUG_FLAGS $LDNOW "$OBJ/standalone_main.o" "$@" "$OBJ/fake_hidapi.o" "$OBJ/lsan_off.o" \
       "$LIB" -lm -o "$SRC/$name-standalone"
}

# C API target, generic and vendor-pinned (protocol families) variants.
build_capi() { # name [pinned vid list]
  local name="$1" pins="${2:-}"
  if [ -n "$pins" ]; then
    cxx "-DHSC_FUZZ_PINNED_VIDS=$pins" -c mayhem/harness/fuzz_c_api.cpp -o "$OBJ/$name.o"
  else
    cxx -c mayhem/harness/fuzz_c_api.cpp -o "$OBJ/$name.o"
  fi
  link_both "$name" "$OBJ/$name.o"
}
build_capi fuzz_c_api
build_capi fuzz_steelseries 0x1038
build_capi fuzz_logitech 0x046d,0x9886
build_capi fuzz_sony 0x054c
build_capi fuzz_jabra_poly 0x0b0e,0x047f

cxx -c mayhem/harness/fuzz_cli.cpp -o "$OBJ/fuzz_cli.o"
link_both fuzz_cli "$OBJ/fuzz_cli.o" "$OBJ/cli_main.o" "$OBJ/cli_dev.o" "$OBJ/cli_output.o"

# 3) Upstream unit tests + CLI with normal flags (real hidapi), for mayhem/test.sh.
cmake -S . -B "$TEST_BUILD" -DCMAKE_BUILD_TYPE=Release -DBUILD_UNIT_TESTS=ON \
      -DHEADSETCONTROL_VERSION=0.0.0-mayhem \
      -DCMAKE_C_FLAGS="$COVERAGE_FLAGS" -DCMAKE_CXX_FLAGS="$COVERAGE_FLAGS"
cmake --build "$TEST_BUILD" -j"$MAYHEM_JOBS" --target headsetcontrol_tests headsetcontrol
