#include <stdio.h>
#include "dummy_main.h"

// CPU-bound test job; -DN=30 makes a short one
#ifndef N
#define N 40
#endif

int fib(int n) {
    if (n < 2) return n;
    return fib(n - 1) + fib(n - 2);
}

int main(int argc, char **argv) {
    printf("fib(%d) = %d\n", N, fib(N));
    return 0;
}
