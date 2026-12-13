#include <stdint.h>
#include <stdio.h>
int main(void) {
    uint64_t v0 = 1;
    uint64_t v1 = 2;
    uint64_t v2 = 3;
    uint64_t v3 = 4;
    uint64_t v4 = 5;
    uint64_t v5 = 6;
    uint64_t v6 = 7;
    uint64_t v7 = 8;
    uint64_t v8 = 9;
    uint64_t v9 = 10;
    uint64_t v10 = 11;
    uint64_t v11 = 12;
    uint64_t v12 = 13;
    uint64_t v13 = 14;
    uint64_t v14 = 15;
    uint64_t v15 = 16;
    uint64_t v16 = 17;
    uint64_t v17 = 18;
    for (uint64_t round = 0; round < 3000000; ++round) {
        v0 = v0 + (v1 ^ v7) + round;
        v1 = v1 + (v2 ^ v8) + round;
        v2 = v2 + (v3 ^ v9) + round;
        v3 = v3 + (v4 ^ v10) + round;
        v4 = v4 + (v5 ^ v11) + round;
        v5 = v5 + (v6 ^ v12) + round;
        v6 = v6 + (v7 ^ v13) + round;
        v7 = v7 + (v8 ^ v14) + round;
        v8 = v8 + (v9 ^ v15) + round;
        v9 = v9 + (v10 ^ v16) + round;
        v10 = v10 + (v11 ^ v17) + round;
        v11 = v11 + (v12 ^ v0) + round;
        v12 = v12 + (v13 ^ v1) + round;
        v13 = v13 + (v14 ^ v2) + round;
        v14 = v14 + (v15 ^ v3) + round;
        v15 = v15 + (v16 ^ v4) + round;
        v16 = v16 + (v17 ^ v5) + round;
        v17 = v17 + (v0 ^ v6) + round;
    }
    printf("%lld\n", (long long)(v0 + v1 + v2 + v3 + v4 + v5 + v6 + v7 + v8 + v9 + v10 + v11 + v12 + v13 + v14 + v15 + v16 + v17));
    return 0;
}
