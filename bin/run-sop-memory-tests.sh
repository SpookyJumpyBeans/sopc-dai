#!/bin/bash
# Run the SOP memory tests (test/system/memtests, one program per row of the
# memory-safety matrix in REQUIREMENTS4.md) under AddressSanitizer with leak
# detection. A test passes when its program exits 0 and the sanitizer prints
# no report. Each test runs twice: as compiled by default, and with
# --opt=sop (Deliverable 5), whose views must release nothing twice and leak
# nothing. The script fails if any test fails.
#
# Before the tests, controls check that the harness can fail at all: matrix
# programs compiled with a release mechanism switched off
# (TOPC_UNSAFE_DISABLE) must produce a LeakSanitizer report.
#
# Environment: TOPCLANG (required) is the clang used to link, as for
# bin/build.sh.

set -u

ROOT_DIR=${TOPDIR:-$(git rev-parse --show-toplevel)}
TOPC="${ROOT_DIR}/build/src/topc"
RTLIB="${ROOT_DIR}/build/rtlib/top_rtlib.bc"
MEM_DIR="${ROOT_DIR}/test/system/memtests"

if [ -z "${TOPCLANG:-}" ]; then
  echo "error: TOPCLANG env var must be set"
  exit 1
fi
if [ ! -x "${TOPC}" ]; then
  echo "error: topc was not found at ${TOPC}"
  exit 1
fi
if [ ! -f "${RTLIB}" ]; then
  cmake --build "${ROOT_DIR}/build" --target top_rtlib --parallel >/dev/null
fi

WORK=$(mktemp -d)
trap 'rm -rf "${WORK}"' EXIT

# build <source> <exe> [rules to disable] [topc flags]: compile with --san
# and link.
build() {
  local src=$1 exe=$2 disabled=${3:-} flags=${4:-}
  # shellcheck disable=SC2086 # flags is empty or one word
  TOPC_UNSAFE_DISABLE="${disabled}" "${TOPC}" ${flags} --san "${src}" -o "${exe}.bc" \
    2>"${exe}.compile" &&
    "${TOPCLANG}" -w -fsanitize=address "${exe}.bc" "${RTLIB}" -o "${exe}" \
      2>>"${exe}.compile"
}

# run <exe>: run with leak detection; stdout and stderr kept beside it.
run() {
  ASAN_OPTIONS=detect_leaks=1 "$1" >"$1.out" 2>"$1.err"
}

failures=0

# control <program> <rule> <report>: with <rule> disabled, <program> must
# make the sanitizer print <report>.
control() {
  local name=$1 rule=$2 report=$3
  local exe="${WORK}/control-${name}"
  if ! build "${MEM_DIR}/${name}.top" "${exe}" "${rule}"; then
    echo "FAIL control ${name} (${rule} off): did not compile"
    failures=$((failures + 1))
    return
  fi
  run "${exe}"
  if grep -q "${report}" "${exe}.err"; then
    echo "ok   control: ${name} with ${rule} off reports ${report}"
  else
    echo "FAIL control: ${name} with ${rule} off printed no ${report}"
    failures=$((failures + 1))
  fi
}

control returned destroy-at-exit "LeakSanitizer"
control unnamed free-unbound-sequence "LeakSanitizer"
control nested destroy-at-exit "LeakSanitizer"

tests=0
for src in "${MEM_DIR}"/*.top; do
for flags in "" "--opt=sop"; do
  name=$(basename "${src}" .top)${flags:+ (${flags})}
  exe="${WORK}/$(basename "${src}" .top)${flags:+.sop}"
  tests=$((tests + 1))
  if ! build "${src}" "${exe}" "" "${flags}"; then
    echo "FAIL ${name}: compile or link failed"
    sed 's/^/       /' "${exe}.compile"
    failures=$((failures + 1))
    continue
  fi
  run "${exe}"
  status=$?
  if [ ${status} -ne 0 ] || grep -q "Sanitizer" "${exe}.err"; then
    echo "FAIL ${name}: exit ${status}"
    sed 's/^/       /' "${exe}.out" "${exe}.err" | head -40
    failures=$((failures + 1))
  else
    echo "ok   ${name}"
  fi
done
done

if [ ${failures} -ne 0 ]; then
  echo "SOP memory tests: ${failures} failure(s)"
  exit 1
fi
echo "SOP memory tests: ${tests}/${tests} clean, controls detected"
