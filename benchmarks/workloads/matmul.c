#include <stdint.h>
#include <stdio.h>
static void multiply(const double *a, const double *b, double *c) {
    for (int64_t i = 0; i < 200; ++i) {
        for (int64_t j = 0; j < 200; ++j) {
            double sum = 0.0;
            for (int64_t k = 0; k < 200; ++k) sum += a[i * 200 + k] * b[k * 200 + j];
            c[i * 200 + j] = sum;
        }
    }
}
int main(void) {
    static double a[40000], b[40000], c[40000];
    for (int64_t i = 0; i < 40000; ++i) { a[i] = (double)(i % 100); b[i] = (double)(i % 7); }
    multiply(a, b, c);
    double trace = 0.0;
    for (int64_t i = 0; i < 200; ++i) trace += c[i * 200 + i];
    printf("%.15g\n", trace);
    return 0;
}
