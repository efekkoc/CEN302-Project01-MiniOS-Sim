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

typedef struct {
    int chairs;
    int total_customers;
    uint32_t seed;
    bool verbose;

    csem_t customers_sem;
    csem_t barber_ready;
    csem_t cut_done;
    pthread_mutex_t mtx;

    int waiting;
    int in_chair;
    int served;
    int turned_away;
    bool closing;
} BarberCtx;

typedef struct {
    int id;
    BarberCtx *ctx;
} CustomerArg;

static uint32_t xorshift32(uint32_t *state) {
    uint32_t x = *state;
    if (x == 0) {
        x = 0xA5A5A5A5u;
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

static void *barber_fn(void *arg) {
    BarberCtx *ctx = (BarberCtx *)arg;
    uint32_t rng = ctx->seed ^ 0x13579BDFu;

    for (;;) {
        csem_wait(&ctx->customers_sem);

        pthread_mutex_lock(&ctx->mtx);
        if (ctx->closing && ctx->waiting == 0) {
            pthread_mutex_unlock(&ctx->mtx);
            break;
        }
        assert(ctx->waiting > 0 && ctx->waiting <= ctx->chairs);
        ctx->waiting--;
        assert(ctx->in_chair == 0);
        ctx->in_chair = 1;
        if (ctx->verbose) {
            printf("BARBER   start_cut (waiting=%d/%d)\n", ctx->waiting, ctx->chairs);
        }
        pthread_mutex_unlock(&ctx->mtx);

        /* Signal one waiting customer to sit in the barber chair. */
        csem_post(&ctx->barber_ready);

        /* Simulate haircut duration. */
        sleep_us(2000L + (long)(xorshift32(&rng) % 3000u));

        pthread_mutex_lock(&ctx->mtx);
        assert(ctx->in_chair == 1);
        ctx->in_chair = 0;
        ctx->served++;
        if (ctx->verbose) {
            printf("BARBER   finish_cut (served=%d)\n", ctx->served);
        }
        pthread_mutex_unlock(&ctx->mtx);

        csem_post(&ctx->cut_done);
    }
    return NULL;
}

static void *customer_fn(void *arg) {
    CustomerArg *ca = (CustomerArg *)arg;
    BarberCtx *ctx = ca->ctx;
    int id = ca->id;
    uint32_t rng = ctx->seed ^ (uint32_t)((id + 1) * 2654435761u);

    /* Stagger customer arrivals deterministically by seed. */
    sleep_us((long)(id * 1500L) + (long)(xorshift32(&rng) % 2000u));

    pthread_mutex_lock(&ctx->mtx);
    assert(ctx->waiting >= 0 && ctx->waiting <= ctx->chairs);
    if (ctx->waiting < ctx->chairs) {
        ctx->waiting++;
        assert(ctx->waiting <= ctx->chairs);
        if (ctx->verbose) {
            printf("CUST C%-2d sit_waiting (waiting=%d/%d)\n", id, ctx->waiting, ctx->chairs);
        }
        pthread_mutex_unlock(&ctx->mtx);

        csem_post(&ctx->customers_sem);
        csem_wait(&ctx->barber_ready);
        csem_wait(&ctx->cut_done);

        if (ctx->verbose) {
            pthread_mutex_lock(&ctx->mtx);
            printf("CUST C%-2d leave_after_cut\n", id);
            pthread_mutex_unlock(&ctx->mtx);
        }
    } else {
        ctx->turned_away++;
        if (ctx->verbose) {
            printf("CUST C%-2d turned_away (waiting=%d/%d)\n", id, ctx->waiting, ctx->chairs);
        }
        pthread_mutex_unlock(&ctx->mtx);
    }
    return NULL;
}

int sync_barber_main(int argc, char **argv) {
    int chairs = 3;
    int customers = 12;
    int seed = 42;
    bool verbose = false;

    for (int i = 0; i < argc; i++) {
        const char *arg = argv[i];
        if (strcmp(arg, "--chairs") == 0 || strcmp(arg, "-c") == 0) {
            if (i + 1 >= argc || !parse_int(argv[++i], &chairs) || chairs < 1) {
                die_msg("error: chairs must be >= 1");
                return 1;
            }
        } else if (strcmp(arg, "--customers") == 0 || strcmp(arg, "-n") == 0) {
            if (i + 1 >= argc || !parse_int(argv[++i], &customers) ||
                customers < 1 || customers > MINIOS_MAX_THREADS - 2) {
                die_msg("error: customers must be between 1 and %d", MINIOS_MAX_THREADS - 2);
                return 1;
            }
        } else if (strcmp(arg, "--seed") == 0 || strcmp(arg, "-s") == 0) {
            if (i + 1 >= argc || !parse_int(argv[++i], &seed) || seed < 0) {
                die_msg("error: seed must be a non-negative integer");
                return 1;
            }
        } else if (strcmp(arg, "--verbose") == 0 || strcmp(arg, "--log") == 0 || strcmp(arg, "-v") == 0) {
            verbose = true;
        } else {
            die_msg("error: unknown option '%s'", arg);
            return 1;
        }
    }

    BarberCtx ctx;
    memset(&ctx, 0, sizeof(ctx));
    ctx.chairs = chairs;
    ctx.total_customers = customers;
    ctx.seed = (uint32_t)seed;
    ctx.verbose = verbose;

    if (csem_init(&ctx.customers_sem, 0) != 0 ||
        csem_init(&ctx.barber_ready, 0) != 0 ||
        csem_init(&ctx.cut_done, 0) != 0 ||
        pthread_mutex_init(&ctx.mtx, NULL) != 0) {
        die_msg("error: failed to initialize synchronization primitives");
        return 1;
    }

    pthread_t barber_tid;
    if (pthread_create(&barber_tid, NULL, barber_fn, &ctx) != 0) {
        die_msg("error: failed to create barber thread");
        return 1;
    }

    pthread_t cust_tids[MINIOS_MAX_THREADS];
    CustomerArg cust_args[MINIOS_MAX_THREADS];
    for (int i = 0; i < customers; i++) {
        cust_args[i].id = i;
        cust_args[i].ctx = &ctx;
        if (pthread_create(&cust_tids[i], NULL, customer_fn, &cust_args[i]) != 0) {
            die_msg("error: failed to create customer thread");
            return 1;
        }
    }

    for (int i = 0; i < customers; i++) {
        pthread_join(cust_tids[i], NULL);
    }

    /* Wake the barber to close the shop cleanly. */
    pthread_mutex_lock(&ctx.mtx);
    ctx.closing = true;
    pthread_mutex_unlock(&ctx.mtx);
    csem_post(&ctx.customers_sem);
    pthread_join(barber_tid, NULL);

    assert(ctx.waiting == 0);
    assert(ctx.in_chair == 0);
    assert(ctx.served + ctx.turned_away == ctx.total_customers);

    printf("B4 Sleeping Barber\n");
    printf("Chairs      : %d\n", ctx.chairs);
    printf("Customers   : %d\n", ctx.total_customers);
    printf("Served      : %d\n", ctx.served);
    printf("Turned Away : %d\n", ctx.turned_away);

    csem_destroy(&ctx.customers_sem);
    csem_destroy(&ctx.barber_ready);
    csem_destroy(&ctx.cut_done);
    pthread_mutex_destroy(&ctx.mtx);

    printf("VERIFIED\n");
    return 0;
}
