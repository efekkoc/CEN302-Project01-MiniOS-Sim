#define _POSIX_C_SOURCE 200809L

#include "sync/sync.h"
#include "common.h"

#include <pthread.h>
#include <stdbool.h>
#include <stdio.h>
#include <stdlib.h>
#include <string.h>
#include <time.h>

typedef struct {
    long long iters;
    bool safe;
    long long *shared_counter;
    pthread_mutex_t *mtx;
} CounterArg;

static void *counter_worker(void *arg) {
    CounterArg *ca = (CounterArg *)arg;
    if (ca->safe) {
        for (long long i = 0; i < ca->iters; i++) {
            pthread_mutex_lock(ca->mtx);
            *(ca->shared_counter) += 1;
            pthread_mutex_unlock(ca->mtx);
        }
    } else {
        /* Deliberately unsynchronized read-modify-write to demonstrate race condition. */
        volatile long long *ptr = (volatile long long *)ca->shared_counter;
        for (long long i = 0; i < ca->iters; i++) {
            long long tmp = *ptr;
            *ptr = tmp + 1;
        }
    }
    return NULL;
}

static double elapsed_ms(struct timespec start, struct timespec end) {
    double sec = (double)(end.tv_sec - start.tv_sec);
    double nsec = (double)(end.tv_nsec - start.tv_nsec);
    return sec * 1000.0 + nsec / 1e6;
}

int sync_counter_main(int argc, char **argv) {
    bool safe = true;
    int threads = 4;
    int iters = 100000;

    for (int i = 0; i < argc; i++) {
        const char *arg = argv[i];
        if (strcmp(arg, "--mode") == 0 || strcmp(arg, "-m") == 0) {
            if (i + 1 >= argc) {
                die_msg("error: --mode requires safe or unsafe");
                return 1;
            }
            const char *m = argv[++i];
            if (strcmp(m, "safe") == 0) {
                safe = true;
            } else if (strcmp(m, "unsafe") == 0) {
                safe = false;
            } else {
                die_msg("error: unknown counter mode '%s' (expected safe or unsafe)", m);
                return 1;
            }
        } else if (strcmp(arg, "safe") == 0) {
            safe = true;
        } else if (strcmp(arg, "unsafe") == 0) {
            safe = false;
        } else if (strcmp(arg, "--threads") == 0 || strcmp(arg, "-t") == 0) {
            if (i + 1 >= argc || !parse_int(argv[++i], &threads) ||
                threads < 1 || threads > MINIOS_MAX_THREADS) {
                die_msg("error: threads must be between 1 and %d", MINIOS_MAX_THREADS);
                return 1;
            }
        } else if (strcmp(arg, "--iters") == 0 || strcmp(arg, "-n") == 0) {
            if (i + 1 >= argc || !parse_int(argv[++i], &iters) || iters < 1) {
                die_msg("error: iters must be a positive integer");
                return 1;
            }
        } else {
            die_msg("error: unknown option '%s'", arg);
            return 1;
        }
    }

    long long shared_counter = 0;
    pthread_mutex_t mtx;
    if (pthread_mutex_init(&mtx, NULL) != 0) {
        die_msg("error: failed to initialize mutex");
        return 1;
    }

    pthread_t tids[MINIOS_MAX_THREADS];
    CounterArg args[MINIOS_MAX_THREADS];

    struct timespec t0, t1;
    clock_gettime(CLOCK_MONOTONIC, &t0);

    for (int i = 0; i < threads; i++) {
        args[i].iters = (long long)iters;
        args[i].safe = safe;
        args[i].shared_counter = &shared_counter;
        args[i].mtx = &mtx;
        if (pthread_create(&tids[i], NULL, counter_worker, &args[i]) != 0) {
            die_msg("error: failed to create thread");
            return 1;
        }
    }
    for (int i = 0; i < threads; i++) {
        pthread_join(tids[i], NULL);
    }

    clock_gettime(CLOCK_MONOTONIC, &t1);
    pthread_mutex_destroy(&mtx);

    long long expected = (long long)threads * (long long)iters;
    long long actual = shared_counter;
    double ms = elapsed_ms(t0, t1);

    printf("B1 Shared Counter (%s)\n", safe ? "safe" : "unsafe");
    printf("Threads  : %d\n", threads);
    printf("Iters    : %d\n", iters);
    printf("Expected : %lld\n", expected);
    printf("Actual   : %lld\n", actual);
    printf("Lost     : %lld\n", expected - actual);
    printf("Elapsed  : %.3f ms\n", ms);
    if (safe) {
        if (actual != expected) {
            die_msg("error: safe counter mismatch (%lld != %lld)", actual, expected);
            return 1;
        }
        printf("VERIFIED\n");
    }
    return 0;
}
