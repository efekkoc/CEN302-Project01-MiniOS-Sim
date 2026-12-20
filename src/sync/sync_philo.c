#define _POSIX_C_SOURCE 200809L

#include "sync/sync.h"
#include "sync/csem.h"
#include "common.h"

#include <assert.h>
#include <pthread.h>
#include <stdbool.h>
#include <stdint.h>
#include <stdio.h>
#include <stdlib.h>
#include <string.h>
#include <time.h>
#include <unistd.h>

typedef enum {
    PHILO_NAIVE = 0,
    PHILO_ORDERED,
    PHILO_WAITER
} PhiloMode;

typedef struct {
    int n;
    int meals;
    uint32_t seed;
    PhiloMode mode;

    pthread_mutex_t forks[MINIOS_MAX_THREADS];
    csem_t waiter;

    pthread_mutex_t state_mtx;
    int held_left[MINIOS_MAX_THREADS];
    int held_right[MINIOS_MAX_THREADS];
    int waiting_fork[MINIOS_MAX_THREADS];
    int meals_done[MINIOS_MAX_THREADS];
    double max_wait_ms[MINIOS_MAX_THREADS];
    struct timespec last_progress;
    bool all_done;
} PhiloCtx;

typedef struct {
    int id;
    PhiloCtx *ctx;
} PhiloArg;

static uint32_t xorshift32(uint32_t *state) {
    uint32_t x = *state;
    if (x == 0) {
        x = 0x9E3779B9u;
    }
    x ^= x << 13;
    x ^= x >> 17;
    x ^= x << 5;
    *state = x;
    return x;
}

static void sleep_us(long us) {
    struct timespec ts;
    ts.tv_sec = us / 1000000L;
    ts.tv_nsec = (us % 1000000L) * 1000L;
    nanosleep(&ts, NULL);
}

static double diff_ms(struct timespec a, struct timespec b) {
    return (double)(b.tv_sec - a.tv_sec) * 1000.0 +
           (double)(b.tv_nsec - a.tv_nsec) / 1e6;
}

static void *watchdog_fn(void *arg) {
    PhiloCtx *ctx = (PhiloCtx *)arg;
    for (;;) {
        sleep_us(100000L); /* 100 ms */
        struct timespec now;
        clock_gettime(CLOCK_MONOTONIC, &now);

        pthread_mutex_lock(&ctx->state_mtx);
        if (ctx->all_done) {
            pthread_mutex_unlock(&ctx->state_mtx);
            return NULL;
        }
        double stalled_ms = diff_ms(ctx->last_progress, now);
        if (stalled_ms >= 2000.0) {
            printf("DEADLOCK DETECTED (stalled %.0f ms)\n", stalled_ms);
            for (int i = 0; i < ctx->n; i++) {
                int left = i;
                int right = (i + 1) % ctx->n;
                printf("  P%d: held=[", i);
                bool any = false;
                if (ctx->held_left[i]) {
                    printf("F%d", left);
                    any = true;
                }
                if (ctx->held_right[i]) {
                    printf("%sF%d", any ? "," : "", right);
                }
                if (ctx->waiting_fork[i] >= 0) {
                    printf("] waiting=F%d\n", ctx->waiting_fork[i]);
                } else {
                    printf("] waiting=none\n");
                }
            }
            fflush(stdout);
            pthread_mutex_unlock(&ctx->state_mtx);
            _exit(2);
        }
        pthread_mutex_unlock(&ctx->state_mtx);
    }
}

static void *philo_fn(void *arg) {
    PhiloArg *pa = (PhiloArg *)arg;
    PhiloCtx *ctx = pa->ctx;
    int id = pa->id;
    int left = id;
    int right = (id + 1) % ctx->n;
    uint32_t rng = ctx->seed ^ (uint32_t)(id * 2654435761u + 17u);

    for (int m = 0; m < ctx->meals; m++) {
        /* Think briefly. */
        if (ctx->mode != PHILO_NAIVE) {
            sleep_us(500L + (long)(xorshift32(&rng) % 1500u));
        }

        struct timespec wait_start, wait_end;
        clock_gettime(CLOCK_MONOTONIC, &wait_start);

        if (ctx->mode == PHILO_NAIVE) {
            pthread_mutex_lock(&ctx->state_mtx);
            ctx->waiting_fork[id] = left;
            pthread_mutex_unlock(&ctx->state_mtx);

            pthread_mutex_lock(&ctx->forks[left]);

            pthread_mutex_lock(&ctx->state_mtx);
            ctx->held_left[id] = 1;
            ctx->waiting_fork[id] = right;
            pthread_mutex_unlock(&ctx->state_mtx);

            /* Brief pause after taking left fork to expose circular wait reliably. */
            sleep_us(50000L);

            pthread_mutex_lock(&ctx->forks[right]);

            pthread_mutex_lock(&ctx->state_mtx);
            ctx->held_right[id] = 1;
            ctx->waiting_fork[id] = -1;
            pthread_mutex_unlock(&ctx->state_mtx);
        } else if (ctx->mode == PHILO_ORDERED) {
            int first = (left < right) ? left : right;
            int second = (left < right) ? right : left;

            pthread_mutex_lock(&ctx->forks[first]);
            pthread_mutex_lock(&ctx->forks[second]);
        } else {
            /* PHILO_WAITER */
            csem_wait(&ctx->waiter);
            pthread_mutex_lock(&ctx->forks[left]);
            pthread_mutex_lock(&ctx->forks[right]);
        }

        clock_gettime(CLOCK_MONOTONIC, &wait_end);
        double waited = diff_ms(wait_start, wait_end);

        /* Eat briefly. */
        sleep_us(500L + (long)(xorshift32(&rng) % 1500u));

        if (ctx->mode == PHILO_ORDERED) {
            int first = (left < right) ? left : right;
            int second = (left < right) ? right : left;
            pthread_mutex_unlock(&ctx->forks[second]);
            pthread_mutex_unlock(&ctx->forks[first]);
        } else {
            pthread_mutex_unlock(&ctx->forks[right]);
            pthread_mutex_unlock(&ctx->forks[left]);
            if (ctx->mode == PHILO_WAITER) {
                csem_post(&ctx->waiter);
            }
        }

        pthread_mutex_lock(&ctx->state_mtx);
        ctx->held_left[id] = 0;
        ctx->held_right[id] = 0;
        ctx->waiting_fork[id] = -1;
        ctx->meals_done[id]++;
        if (waited > ctx->max_wait_ms[id]) {
            ctx->max_wait_ms[id] = waited;
        }
        clock_gettime(CLOCK_MONOTONIC, &ctx->last_progress);
        pthread_mutex_unlock(&ctx->state_mtx);
    }
    return NULL;
}

int sync_philo_main(int argc, char **argv) {
    PhiloMode mode = PHILO_ORDERED;
    bool has_mode = false;
    int n = 5;
    int meals = 5;
    int seed = 42;

    for (int i = 0; i < argc; i++) {
        const char *arg = argv[i];
        if (strcmp(arg, "--mode") == 0 || strcmp(arg, "-m") == 0) {
            if (i + 1 >= argc) {
                die_msg("error: --mode requires naive, ordered, or waiter");
                return 1;
            }
            const char *m = argv[++i];
            if (strcmp(m, "naive") == 0) {
                mode = PHILO_NAIVE;
            } else if (strcmp(m, "ordered") == 0) {
                mode = PHILO_ORDERED;
            } else if (strcmp(m, "waiter") == 0) {
                mode = PHILO_WAITER;
            } else {
                die_msg("error: unknown philo mode '%s'", m);
                return 1;
            }
            has_mode = true;
        } else if (strcmp(arg, "naive") == 0) {
            mode = PHILO_NAIVE;
            has_mode = true;
        } else if (strcmp(arg, "ordered") == 0) {
            mode = PHILO_ORDERED;
            has_mode = true;
        } else if (strcmp(arg, "waiter") == 0) {
            mode = PHILO_WAITER;
            has_mode = true;
        } else if (strcmp(arg, "--num") == 0 || strcmp(arg, "-n") == 0) {
            if (i + 1 >= argc || !parse_int(argv[++i], &n) || n < 2 || n > MINIOS_MAX_THREADS - 2) {
                die_msg("error: number of philosophers must be between 2 and %d",
                        MINIOS_MAX_THREADS - 2);
                return 1;
            }
        } else if (strcmp(arg, "--meals") == 0) {
            if (i + 1 >= argc || !parse_int(argv[++i], &meals) || meals < 1) {
                die_msg("error: meals must be >= 1");
                return 1;
            }
        } else if (strcmp(arg, "--seed") == 0 || strcmp(arg, "-s") == 0) {
            if (i + 1 >= argc || !parse_int(argv[++i], &seed) || seed < 0) {
                die_msg("error: seed must be a non-negative integer");
                return 1;
            }
        } else {
            die_msg("error: unknown option '%s'", arg);
            return 1;
        }
    }

    if (!has_mode) {
        mode = PHILO_ORDERED;
    }

    PhiloCtx ctx;
    memset(&ctx, 0, sizeof(ctx));
    ctx.n = n;
    ctx.meals = meals;
    ctx.seed = (uint32_t)seed;
    ctx.mode = mode;
    for (int i = 0; i < n; i++) {
        ctx.waiting_fork[i] = -1;
        pthread_mutex_init(&ctx.forks[i], NULL);
    }
    pthread_mutex_init(&ctx.state_mtx, NULL);
    if (csem_init(&ctx.waiter, n - 1) != 0) {
        die_msg("error: failed to initialize waiter semaphore");
        return 1;
    }
    clock_gettime(CLOCK_MONOTONIC, &ctx.last_progress);

    pthread_t watchdog_tid;
    bool has_watchdog = (mode == PHILO_NAIVE);
    if (has_watchdog) {
        if (pthread_create(&watchdog_tid, NULL, watchdog_fn, &ctx) != 0) {
            die_msg("error: failed to create watchdog thread");
            return 1;
        }
    }

    pthread_t tids[MINIOS_MAX_THREADS];
    PhiloArg args[MINIOS_MAX_THREADS];
    for (int i = 0; i < n; i++) {
        args[i].id = i;
        args[i].ctx = &ctx;
        if (pthread_create(&tids[i], NULL, philo_fn, &args[i]) != 0) {
            die_msg("error: failed to create philosopher thread");
            return 1;
        }
    }

    for (int i = 0; i < n; i++) {
        pthread_join(tids[i], NULL);
    }

    if (has_watchdog) {
        pthread_mutex_lock(&ctx.state_mtx);
        ctx.all_done = true;
        pthread_mutex_unlock(&ctx.state_mtx);
        pthread_join(watchdog_tid, NULL);
    }

    const char *mode_name = (mode == PHILO_NAIVE) ? "naive"
                          : (mode == PHILO_ORDERED) ? "ordered" : "waiter";
    printf("B3 Dining Philosophers (%s)\n", mode_name);
    double overall_max_wait = 0.0;
    for (int i = 0; i < n; i++) {
        assert(ctx.meals_done[i] == meals);
        if (ctx.max_wait_ms[i] > overall_max_wait) {
            overall_max_wait = ctx.max_wait_ms[i];
        }
        printf("  P%d: meals=%d max_wait=%.3f ms\n", i, ctx.meals_done[i], ctx.max_wait_ms[i]);
    }
    printf("Longest Wait : %.3f ms\n", overall_max_wait);

    for (int i = 0; i < n; i++) {
        pthread_mutex_destroy(&ctx.forks[i]);
    }
    pthread_mutex_destroy(&ctx.state_mtx);
    csem_destroy(&ctx.waiter);

    printf("VERIFIED\n");
    return 0;
}
