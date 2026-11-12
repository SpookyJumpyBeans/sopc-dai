#include <inttypes.h>
#include <stdint.h>
#include <stdio.h>
#include <stdlib.h>

/*
 * These are defined for each TIP program in the compiled code.
 */
int64_t _top_main();
extern int64_t _top_num_inputs;
extern int64_t _top_input_array[];

/*
 * runtime library functions for TIP IO expressions and statements
 *    x = input;
 *    output y;
 *    error y;
 */
int64_t _top_input() {
  int64_t x;
  printf("Enter input: ");
  scanf("%" SCNd64, &x);
  return x;
}

void _top_output(int64_t x) { printf("Program output: %" PRId64 "\n", x); }

void _top_error(int64_t x) {
  printf("[error] Error: Execution error, code: %" PRId64 "\n", x);
  exit(-1);
}

/*
 * Integer division by zero, and INT64_MIN / -1, are runtime errors in TOP.
 * Generated code checks the operands and calls this before dividing.
 */
void _top_division_error(int64_t line, int64_t overflow) {
  printf("[error] Error: %s on line %" PRId64 "\n",
         overflow ? "integer division overflow" : "division by zero", line);
  exit(-1);
}

/*
 * SOP run-time checks. Generated code tests an index, slice bounds, or a
 * range step before using it and calls one of these when the test fails. Each
 * reports the operation and the source line and exits with status 255, so
 * the program does nothing after the failing operation.
 */
void _top_index_error(int64_t line, int64_t index, int64_t length) {
  printf("[error] Error: index %" PRId64
         " is out of bounds for a sequence of length %" PRId64
         " on line %" PRId64 "\n",
         index, length, line);
  exit(-1);
}

void _top_slice_error(int64_t line, int64_t lower, int64_t upper,
                      int64_t length) {
  printf("[error] Error: slice [%" PRId64 ":%" PRId64
         "] is out of bounds for a sequence of length %" PRId64
         " on line %" PRId64 "\n",
         lower, upper, length, line);
  exit(-1);
}

void _top_step_error(int64_t line) {
  printf("[error] Error: range step is zero on line %" PRId64 "\n", line);
  exit(-1);
}

/*
 * SOP closures. A lambda that captures a parameter of an enclosing lambda is
 * a record of `words` i64 words: its function-table index, then the captured
 * values. A function value is Copy, so nothing in the program owns a record;
 * the runtime keeps every record it hands out and releases them all, once,
 * when the program exits.
 */
struct top_closure {
  struct top_closure *next;
  int64_t words[];
};

static struct top_closure *top_closures = NULL;

static void top_release_closures(void) {
  while (top_closures != NULL) {
    struct top_closure *next = top_closures->next;
    free(top_closures);
    top_closures = next;
  }
}

int64_t *_top_closure_new(int64_t words) {
  static int registered = 0;
  if (!registered) {
    atexit(top_release_closures);
    registered = 1;
  }
  struct top_closure *c =
      calloc(1, sizeof(struct top_closure) + (size_t)words * sizeof(int64_t));
  if (c == NULL) {
    printf("[error] Error: out of memory\n");
    exit(-1);
  }
  c->next = top_closures;
  top_closures = c;
  return c->words;
}

/*
 * If the compiled program has no "main" function then one is created
 * that calls this function.
 */
void _top_main_undefined() {
  printf("Error: missing main function\n");
  exit(-1);
}

/*
 * Set up the arguments to be read by the TIP "main" function.
 * The number of arguments is defined by the compiled TIP code
 * and read here to perform error checking.  All arguments to
 * the TIP "main" are passed through the "_top_input_array".
 * Finally, the TIP "main" is renamed during compilation to "_top_main",
 * its arguments are removed, and code to read them from "_top_input_array"
 * is generated.
 */
int main(int argc, char *argv[]) {
  // Throw an error if the wrong number of arguments are passed
  if (argc != _top_num_inputs + 1) {
    printf("expected %" PRId64 " integer arguments\n", _top_num_inputs);
    exit(-1);
  }

  // required by strtoll, but discarded
  char *eptr;

  for (size_t i = 0; i < _top_num_inputs; i++) {
    _top_input_array[i] = strtoll(argv[i + 1], &eptr, 10);
  }

  printf("Program output: %" PRId64 "\n", _top_main());

  return 0;
}
