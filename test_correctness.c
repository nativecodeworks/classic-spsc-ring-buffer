/* Correctness stress test for classic_spsc.
   Build: gcc -std=c11 -O2 -Wall -Wextra -pthread \
            test_correctness.c classic_spsc.c -o test_correctness
   Run:   ./test_correctness [items_per_capacity]
   TSan:  gcc -std=c11 -O1 -g -fsanitize=thread -pthread \
            test_correctness.c classic_spsc.c -o test_correctness_tsan
          ./test_correctness_tsan 200000
*/
#define _POSIX_C_SOURCE 200809L
#include "classic_spsc.h"

#include <pthread.h>
#include <sched.h>
#include <stdatomic.h>
#include <stdint.h>
#include <stdio.h>
#include <stdlib.h>
#include <string.h>

/* Static storage keeps the queue object 64-byte aligned. */
static classic_spsc_t q;
static uint64_t total_items = 10000000ULL;
static _Atomic int failed;

static int expect(int cond, const char *what)
{
    if (!cond) {
        fprintf(stderr, "FAIL: %s\n", what);
        return 0;
    }
    printf("ok: %s\n", what);
    return 1;
}

static int boundary_tests(void)
{
    uint64_t v = 0;
    int ok = 1;

    ok &= expect(!classic_spsc_init(NULL, 8), "init NULL rejected");
    ok &= expect(!classic_spsc_init(&q, 0), "init capacity 0 rejected");
    ok &= expect(!classic_spsc_init(&q, 1), "init capacity 1 rejected");
    ok &= expect(!classic_spsc_init(&q, 3), "init capacity 3 rejected");
    ok &= expect(!classic_spsc_init(&q, 6), "init capacity 6 rejected");
    ok &= expect(!classic_spsc_init(&q, (size_t)1 << 62),
                 "init capacity 2^62 rejected without overflow");

    if (!classic_spsc_init(&q, 4)) {
        fprintf(stderr, "FAIL: init capacity 4\n");
        return 0;
    }
    ok &= expect(classic_spsc_capacity(&q) == 4, "capacity query");
    ok &= expect(!classic_spsc_pop(&q, &v), "pop empty returns false");
    /* Capacity is fully usable: 4 slots hold 4 values. */
    ok &= expect(classic_spsc_push(&q, 10) && classic_spsc_push(&q, 11) &&
                 classic_spsc_push(&q, 12) && classic_spsc_push(&q, 13),
                 "fill all 4 slots");
    ok &= expect(!classic_spsc_push(&q, 14), "push full returns false");
    ok &= expect(classic_spsc_pop(&q, &v) && v == 10, "pop oldest first");
    ok &= expect(classic_spsc_push(&q, 14), "push after one pop");
    ok &= expect(classic_spsc_pop(&q, &v) && v == 11 &&
                 classic_spsc_pop(&q, &v) && v == 12 &&
                 classic_spsc_pop(&q, &v) && v == 13 &&
                 classic_spsc_pop(&q, &v) && v == 14,
                 "remaining values in order");
    ok &= expect(!classic_spsc_pop(&q, &v), "pop drained returns false");
    classic_spsc_destroy(&q);
    return ok;
}

typedef struct {
    uint64_t count;
    int slow_every; /* pause briefly every N items; 0 = never */
} worker_arg_t;

static void maybe_pause(uint64_t i, int slow_every)
{
    if (slow_every > 0 && i % (uint64_t)slow_every == 0) {
        sched_yield();
    }
}

static void *producer(void *p)
{
    worker_arg_t *a = (worker_arg_t *)p;
    for (uint64_t i = 0; i < a->count; i++) {
        while (!classic_spsc_push(&q, i)) {
            if (atomic_load(&failed)) return NULL;
        }
        maybe_pause(i, a->slow_every);
    }
    return NULL;
}

static void *consumer(void *p)
{
    worker_arg_t *a = (worker_arg_t *)p;
    for (uint64_t want = 0; want < a->count; want++) {
        uint64_t v;
        while (!classic_spsc_pop(&q, &v)) {
            if (atomic_load(&failed)) return NULL;
        }
        if (v != want) {
            fprintf(stderr,
                    "FAIL: sequence break, want %llu got %llu\n",
                    (unsigned long long)want, (unsigned long long)v);
            atomic_store(&failed, 1);
            return NULL;
        }
        maybe_pause(want, a->slow_every);
    }
    return NULL;
}

static int threaded_run(size_t capacity, uint64_t count,
                        int slow_producer, int slow_consumer,
                        const char *label)
{
    pthread_t pt, ct;
    worker_arg_t pa = { count, slow_producer };
    worker_arg_t ca = { count, slow_consumer };

    atomic_store(&failed, 0);
    if (!classic_spsc_init(&q, capacity)) {
        fprintf(stderr, "FAIL: init capacity %zu (%s)\n", capacity, label);
        return 0;
    }
    pthread_create(&ct, NULL, consumer, &ca);
    pthread_create(&pt, NULL, producer, &pa);
    pthread_join(pt, NULL);
    pthread_join(ct, NULL);
    classic_spsc_destroy(&q);

    if (atomic_load(&failed)) return 0;
    printf("ok: %s capacity=%zu items=%llu strict sequence\n",
           label, capacity, (unsigned long long)count);
    return 1;
}

/* White-box: preset both indices just below UINT64_MAX so the run
   crosses the wraparound point. Unsigned subtraction must keep
   full/empty arithmetic correct across the wrap. */
static int wraparound_test(void)
{
    pthread_t pt, ct;
    uint64_t count = total_items / 10;
    if (count < 100000) count = 100000;
    worker_arg_t pa = { count, 0 };
    worker_arg_t ca = { count, 0 };
    const uint64_t start = UINT64_MAX - 5ULL;

    atomic_store(&failed, 0);
    if (!classic_spsc_init(&q, 8)) return 0;
    atomic_store(&q.consumer.head, start);
    atomic_store(&q.producer.tail, start);
    q.consumer.tail_shadow = start;
    q.producer.head_shadow = start;

    pthread_create(&ct, NULL, consumer, &ca);
    pthread_create(&pt, NULL, producer, &pa);
    pthread_join(pt, NULL);
    pthread_join(ct, NULL);
    classic_spsc_destroy(&q);

    if (atomic_load(&failed)) return 0;
    printf("ok: wraparound capacity=8 items=%llu crossing UINT64_MAX\n",
           (unsigned long long)count);
    return 1;
}

int main(int argc, char **argv)
{
    static const size_t caps[] = { 2, 8, 128, 1024, 8192, 65536 };
    int ok = 1;

    if (argc > 1) {
        total_items = strtoull(argv[1], NULL, 10);
        if (total_items == 0) total_items = 1000000ULL;
    }

    ok &= boundary_tests();
    for (size_t i = 0; i < sizeof(caps) / sizeof(caps[0]); i++) {
        ok &= threaded_run(caps[i], total_items, 0, 0, "sequence");
    }
    /* Asymmetric timing: one side repeatedly yields. */
    ok &= threaded_run(8, total_items / 5 + 100000, 0, 1024,
                       "slow consumer");
    ok &= threaded_run(8, total_items / 5 + 100000, 1024, 0,
                       "slow producer");
    ok &= wraparound_test();

    printf("%s\n", ok ? "ALL CORRECTNESS TESTS PASSED" : "FAILURES ABOVE");
    return ok ? 0 : 1;
}
