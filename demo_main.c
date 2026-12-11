#include <stdio.h>
#include <pthread.h>
#include "classic_spsc.h"
#define QUEUE_CAP 8U
classic_spsc_t q;  /* static storage keeps 64-byte alignment */

void* producer_thread(void* arg)
{
    (void)arg;
    for (uint64_t i = 1; i <= 10; i++) {
        while (!classic_spsc_push(&q, i)) {
        }
        printf("push: %llu\n", (unsigned long long)i);
    }
    return NULL;
}

void* consumer_thread(void* arg)
{
    (void)arg;
    uint64_t v;
    int cnt = 0;
    while (cnt < 10) {
        if (classic_spsc_pop(&q, &v)) {
            printf("pop : %llu\n", (unsigned long long)v);
            cnt++;
        }
    }
    return NULL;
}

int main(void)
{
    if (!classic_spsc_init(&q, QUEUE_CAP)) {
        printf("init fail\n");
        return -1;
    }
    pthread_t prod, cons;
    pthread_create(&prod, NULL, producer_thread, NULL);
    pthread_create(&cons, NULL, consumer_thread, NULL);
    pthread_join(prod, NULL);
    pthread_join(cons, NULL);
    classic_spsc_destroy(&q);
    return 0;
}
