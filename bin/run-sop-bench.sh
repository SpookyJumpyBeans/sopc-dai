#!/bin/bash
# Deliverable 5 benchmarks: every program in bench/ built at --opt=none, std
# and sop, reported as one markdown table row per program and level.
#
#   median ms     wall-clock time of the run, median of BENCH_RUNS (default 11)
#   min ms        the fastest of those runs, the least disturbed by the machine
#   allocations   calloc calls during the run (every sequence block)
#   copied bytes  bytes passed to memcpy during the run (every slice copy)
#   checks        index checks left in the optimized IR (calls to
#                 _top_index_error), a static count
#   IR insts      instructions in the optimized IR, a static count
#
# The counts come from a second build linked with bench/alloc_count.c
# (-Wl,--wrap=calloc,--wrap=memcpy); the timed build has no shims. The three
# levels must print the same output, or the script fails.
#
# Environment: TOPCLANG (required) is the clang used to link.

set -u

ROOT_DIR=${TOPDIR:-$(git rev-parse --show-toplevel)}
TOPC="${ROOT_DIR}/build/src/topc"
RTLIB="${ROOT_DIR}/build/rtlib/top_rtlib.bc"
BENCH="${ROOT_DIR}/bench"
RUNS=${BENCH_RUNS:-11}

if [ -z "${TOPCLANG:-}" ]; then
  echo "error: TOPCLANG env var must be set"
  exit 1
fi

# Arguments per program: the repetition count, then any program input.
declare -A ARGS=(
  [fold]="300000 1"
  [windows]="60000"
  [rows]="600000"
  [prefix]="600000"
  [bsearch]="2000000"
)
PROGRAMS=(fold windows rows prefix bsearch)

WORK=$(mktemp -d)
trap 'rm -rf "${WORK}"' EXIT

echo "| program | level | median ms | min ms | allocations | copied bytes | checks | IR insts |"
echo "|---|---|---:|---:|---:|---:|---:|---:|"
status=0
for prog in "${PROGRAMS[@]}"; do
  read -r -a args <<< "${ARGS[${prog}]}"
  for level in none std sop; do
    base="${WORK}/${prog}.${level}"
    if ! "${TOPC}" --opt=${level} --asm "${BENCH}/${prog}.top" -o "${base}.ll" ||
       ! "${TOPC}" --opt=${level} "${BENCH}/${prog}.top" -o "${base}.bc" ||
       ! "${TOPCLANG}" -w "${base}.bc" "${RTLIB}" -o "${base}" ||
       ! "${TOPCLANG}" -w "${base}.bc" "${RTLIB}" "${BENCH}/alloc_count.c" \
           -Wl,--wrap=calloc,--wrap=memcpy -o "${base}.count"; then
      echo "error: building ${prog} at ${level} failed"
      exit 1
    fi
    checks=$(grep -c 'call void @_top_index_error' "${base}.ll")
    insts=$(grep -cE '^  [%a-z]' "${base}.ll")
    counts=$("${base}.count" "${args[@]}" 2>&1 >/dev/null | sed -n 's/^bench: //p')
    allocations=$(echo "${counts}" | awk '{print $2}')
    copied=$(echo "${counts}" | awk '{print $4}')

    times=()
    for _ in $(seq "${RUNS}"); do
      start=$(date +%s%N)
      "${base}" "${args[@]}" > "${base}.out"
      end=$(date +%s%N)
      times+=($(( (end - start) / 1000000 )))
    done
    median=$(printf '%s\n' "${times[@]}" | sort -n |
             awk '{v[NR] = $1} END {print v[int((NR + 1) / 2)]}')
    minimum=$(printf '%s\n' "${times[@]}" | sort -n | head -1)

    if [ "${level}" != none ] && ! cmp -s "${base}.out" "${WORK}/${prog}.none.out"; then
      echo "error: ${prog} prints different output at ${level} than at none"
      status=1
    fi
    echo "| ${prog} | ${level} | ${median} | ${minimum} | ${allocations} | ${copied} | ${checks} | ${insts} |"
  done
done
exit ${status}
