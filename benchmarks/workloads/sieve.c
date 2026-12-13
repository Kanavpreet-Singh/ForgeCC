#include <stdbool.h>
#include <stdint.h>
#include <stdio.h>
#include <string.h>
int main(void) {
    static bool composite[200000];
    int64_t total = 0;
    for (int round = 0; round < 40; ++round) {
        memset(composite, 0, sizeof composite);
        for (int64_t i = 2; i < 200000; ++i) {
            if (composite[i]) continue;
            ++total;
            for (int64_t j = i * i; j < 200000; j += i) composite[j] = true;
        }
    }
    printf("%lld\n", (long long)total);
    return 0;
}
