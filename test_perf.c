/* Throughput benchmark for classic_spsc, CSV on stdout.
   Build: gcc -std=c11 -O2 -Wall -Wextra -pthread \
            test_perf.c classic_spsc.c -o test_perf
   Run:   ./test_perf [items_per_run] [rounds]
   Notes: warmup run first, median of rounds reported. Numbers are
   only meaningful on a quiet machine; pinning is attempted and
   reported on stderr. Latency is measured separately, never in
   the same run as sequence checking.
*/
#define _GNU_SOURCE
#include "classic_spsc.h"

#include <pthread.h>
#include <sched.h>
#include <stdint.h>
#include <stdio.h>
#include <stdlib.h>
#include <time.h>

static classic_spsc_t q; /* static: 64-byte aligned */
static uint64_t items = 20000000ULL;
static int rounds = 3;

static double now_sec(void)
{
    struct timespec ts;
    clock_gettime(CLOCK_MONOTONIC, &ts);
    return (double)ts.tv_sec + (double)ts.tv_nsec / 1e9;
}

static void pin(int cpu)
{
#ifdef __linux__
    cpu_set_t set;
    CPU_ZERO(&set);
    CPU_SET(cpu, &set);
    if (pthread_setaffinity_np(pthread_self(), sizeof(set), &set) != 0) {
        fprintf(stderr, "note: could not pin thread to cpu %d\n", cpu);
    }
#else
    (void)cpu;
#endif
}

static void *producer(void *unused)
{
    (void)unused;
    pin(0);
    for (uint64_t i = 0; i < items; i++) {
        while (!classic_spsc_push(&q, i)) { }
    }
    return NULL;
}

static void *consumer(void *unused)
{
    (void)unused;
    pin(1);
    uint64_t v, got = 0;
    while (got < items) {
        if (classic_spsc_pop(&q, &v)) got++;
    }
    return NULL;
}

static double one_run(size_t capacity)
{
    pthread_t pt, ct;
    if (!classic_spsc_init(&q, capacity)) return -1.0;
    double t0 = now_sec();
    pthread_create(&ct, NULL, consumer, NULL);
    pthread_create(&pt, NULL, producer, NULL);
    pthread_join(pt, NULL);
    pthread_join(ct, NULL);
    double dt = now_sec() - t0;
    classic_spsc_destroy(&q);
    return dt;
}

static int cmp_double(const void *a, const void *b)
{
    double x = *(const double *)a, y = *(const double *)b;
    return (x > y) - (x < y);
}

int main(int argc, char **argv)
{
    static const size_t caps[] = { 8, 128, 1024, 8192, 65536 };
    if (argc > 1) items = strtoull(argv[1], NULL, 10);
    if (argc > 2) rounds = atoi(argv[2]);
    if (items == 0) items = 1000000ULL;
    if (rounds < 1) rounds = 1;

    fprintf(stderr, "warmup + %d rounds, %llu items each\n",
            rounds, (unsigned long long)items);
    printf("capacity,total_items,median_time_sec,median_throughput_items_per_sec\n");
    for (size_t c = 0; c < sizeof(caps) / sizeof(caps[0]); c++) {
        double *times = malloc(sizeof(double) * (size_t)rounds);
        if (!times) return 1;
        (void)one_run(caps[c]); /* warmup, discarded */
        for (int r = 0; r < rounds; r++) times[r] = one_run(caps[c]);
        qsort(times, (size_t)rounds, sizeof(double), cmp_double);
        double med = times[rounds / 2];
        printf("%zu,%llu,%.6f,%.0f\n", caps[c],
               (unsigned long long)items, med, (double)items / med);
        fflush(stdout);
        free(times);
    }
    return 0;
}
