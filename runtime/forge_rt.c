/* Runtime support linked into every compiled Forge program. */
#include <stdint.h>
#include <stdio.h>
#include <stdlib.h>

/* Exit status of a program stopped by a runtime error. */
#define FORGE_TRAP_STATUS 101

int64_t fg_main(void);

void forge_print_i64(int64_t value) { printf("%lld\n", (long long)value); }

void forge_print_bool(int64_t value) { puts(value ? "true" : "false"); }

void forge_print_f64(double value) {
    if (value != value) {
        puts("nan"); /* The sign of a NaN is not meaningful. */
    } else {
        printf("%.15g\n", value);
    }
}

static _Noreturn void trap(const char *message) {
    fflush(stdout);
    fprintf(stderr, "forge runtime error: %s\n", message);
    exit(FORGE_TRAP_STATUS);
}

_Noreturn void forge_trap_divide_by_zero(void) { trap("integer division by zero"); }
_Noreturn void forge_trap_overflow(void) { trap("integer division overflow"); }
_Noreturn void forge_trap_bounds(void) { trap("array index out of bounds"); }

int main(void) { return (int)(fg_main() & 0xff); }
