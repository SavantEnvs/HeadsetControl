#!/usr/bin/env bash
# mayhem/test.sh — runs HeadsetControl's own unit-test suite (tests/, mock-HID device replays,
# built by mayhem/build.sh) plus known-answer checks of the CLI against its built-in test device.
set -uo pipefail
[ -n "${SOURCE_DATE_EPOCH:-}" ] || unset SOURCE_DATE_EPOCH
cd "$SRC"

emit_ctrf() {
  local tool="$1" passed="$2" failed="$3" skipped="${4:-0}" pending="${5:-0}" other="${6:-0}"
  local tests=$(( passed + failed + skipped + pending + other ))
  cat > "${CTRF_REPORT:-$SRC/ctrf-report.json}" <<JSON
{
  "results": {
    "tool": { "name": "$tool" },
    "summary": {
      "tests": $tests,
      "passed": $passed,
      "failed": $failed,
      "pending": $pending,
      "skipped": $skipped,
      "other": $other
    }
  }
}
JSON
  printf 'CTRF {"results":{"tool":{"name":"%s"},"summary":{"tests":%d,"passed":%d,"failed":%d,"pending":%d,"skipped":%d,"other":%d}}}\n' \
    "$tool" "$tests" "$passed" "$failed" "$pending" "$skipped" "$other"
  [ "$failed" -eq 0 ]
}

B=build/mayhem-tests
for f in "$B/headsetcontrol_tests" "$B/headsetcontrol"; do
  [ -x "$f" ] || { echo "missing $f — mayhem/build.sh did not build it" >&2; emit_ctrf headsetcontrol-tests 0 1; exit 1; }
done

passed=0 failed=0
check() { # name expected-substring cmd...
  local name="$1" want="$2"; shift 2
  local out; out=$("$@" 2>&1)
  if grep -qF -- "$want" <<<"$out"; then passed=$((passed+1)); echo "PASS $name";
  else failed=$((failed+1)); echo "FAIL $name"; echo "$out" | tail -20; fi
}

# The upstream runner throws on the first failed assertion and prints this line only when all pass.
# Run from the build dir: the CLI-output tests popen("./headsetcontrol").
check unit_tests "All tests passed successfully!" bash -c "cd $B && ./headsetcontrol_tests"
# Known answers from the built-in test device (lib/devices/headsetcontrol_test.hpp).
check cli_version "HeadsetControl 0.0.0-mayhem" "$B/headsetcontrol" --version
check cli_battery_json '"level": 42' "$B/headsetcontrol" --test-device -b -o json

emit_ctrf headsetcontrol-tests "$passed" "$failed"
