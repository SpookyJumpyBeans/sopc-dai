/* Counting shims for the benchmarks (bin/run-sop-bench.sh), linked with
 * -Wl,--wrap=calloc,--wrap=memcpy into the counting build only; the timed
 * build links without them. Every sequence block is allocated with calloc and
 * every slice copy is a memcpy (variable length, so it stays a call). */
#include <stdio.h>
#include <stdlib.h>

void *__real_calloc(size_t n, size_t size);
void *__real_memcpy(void *dst, const void *src, size_t n);

static unsigned long long allocations, copiedBytes;

static void report(void) {
  fprintf(stderr, "bench: allocations %llu copied-bytes %llu\n", allocations,
          copiedBytes);
}

void *__wrap_calloc(size_t n, size_t size) {
  static int registered;
  if (!registered) {
    registered = 1;
    atexit(report);
  }
  allocations++;
  return __real_calloc(n, size);
}

void *__wrap_memcpy(void *dst, const void *src, size_t n) {
  copiedBytes += n;
  return __real_memcpy(dst, src, n);
}
