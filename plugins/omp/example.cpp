// MIT License, see LICENSE
// Copyright (c) 2026 Rysana, Inc.

#include <cstdio>
#include <omp.h>

int main() {
    long long sum = 0;
    #pragma omp parallel for schedule(static) reduction(+:sum)
    for (int i = 0; i < 100000; ++i) sum += i;

    long long total = 0;
    #pragma omp parallel num_threads(4)
    {
        #pragma omp single
        std::printf("team size: %d\n", omp_get_num_threads());
        #pragma omp for schedule(dynamic, 1000)
        for (int i = 0; i < 10000; ++i) {
            #pragma omp atomic
            total += i;
        }
    }
    std::printf("sum=%lld total=%lld\n", sum, total);
    return sum == 4999950000LL && total == 49995000LL ? 0 : 1;
}
