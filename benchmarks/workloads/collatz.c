#include <stdint.h>
#include <stdio.h>
int main(void) {
    int64_t best = 0, best_start = 0;
    for (int64_t start = 1; start < 2000000; ++start) {
        int64_t n = start, steps = 0;
        while (n != 1) {
            n = n % 2 == 0 ? n / 2 : 3 * n + 1;
            ++steps;
        }
        if (steps > best) { best = steps; best_start = start; }
    }
    printf("%lld\n%lld\n", (long long)best_start, (long long)best);
    return 0;
}
