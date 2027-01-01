// MIT License, see LICENSE
// Copyright (c) 2026 Rysana, Inc.

#include <stdio.h>
#include <stdbool.h>
#include <omp.h>

int main(void) {
    long long sum = 0;
    #pragma omp parallel for schedule(static) reduction(+:sum)
    for (int i = 0; i < 100000; ++i) sum += i;

    long long total = 0;
    int count = 0;
    #pragma omp parallel num_threads(4)
    {
        #pragma omp single
        printf("team=%d\n", omp_get_num_threads());
        #pragma omp for schedule(dynamic, 1000)
        for (int i = 0; i < 10000; ++i) {
            #pragma omp atomic
            total += i;
        }
        #pragma omp sections
        {
            #pragma omp section
            {
                #pragma omp critical(a)
                count += 1;
            }
            #pragma omp section
            {
                #pragma omp critical(b)
                count += 2;
            }
        }
    }

    long long flat = 0;
    #pragma omp parallel for collapse(2) reduction(+:flat)
    for (int i = 0; i < 100; ++i)
        for (int j = 0; j < 100; ++j)
            flat += i * 100 + j;

    int order[32], next = 0;
    #pragma omp parallel for schedule(static, 1) ordered
    for (int i = 0; i < 32; ++i) {
        #pragma omp ordered
        order[next++] = i;
    }
    bool ordered_ok = next == 32;
    for (int i = 0; i < 32; ++i) ordered_ok &= order[i] == i;

    printf("sum=%lld total=%lld count=%d flat=%lld ordered=%d\n", sum, total, count, flat, (int)ordered_ok);
    return sum == 4999950000LL && total == 49995000LL && count == 3 && flat == 49995000LL && ordered_ok ? 0 : 1;
}
