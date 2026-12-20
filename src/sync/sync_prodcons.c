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

typedef struct {
    int *buf;
    int buf_size;
    int head;
    int tail;
    int count;
    csem_t empty;
    csem_t full;
    pthread_mutex_t mtx;

    int items_per_prod;
    int total_items;
    bool verbose;

    long long produced_count;
    long long consumed_count;
    long long produced_sum;
    long long consumed_sum;
    int *seen;
} ProdConsCtx;

typedef struct {
    int id;
    ProdConsCtx *ctx;
} WorkerArg;

static void *producer_fn(void *arg) {
    WorkerArg *wa = (WorkerArg *)arg;
    ProdConsCtx *ctx = wa->ctx;

    for (int k = 0; k < ctx->items_per_prod; k++) {
        int item = wa->id * ctx->items_per_prod + k;

        csem_wait(&ctx->empty);
        pthread_mutex_lock(&ctx->mtx);

        ctx->buf[ctx->tail] = item;
        ctx->tail = (ctx->tail + 1) % ctx->buf_size;
        ctx->count++;
        assert(ctx->count >= 1 && ctx->count <= ctx->buf_size);

        ctx->produced_count++;
        ctx->produced_sum += (long long)item;
        if (ctx->verbose) {
            printf("PUT  P%d item=%d count=%d\n", wa->id, item, ctx->count);
        }

        pthread_mutex_unlock(&ctx->mtx);
        csem_post(&ctx->full);
    }
    return NULL;
}

static void *consumer_fn(void *arg) {
    WorkerArg *wa = (WorkerArg *)arg;
    ProdConsCtx *ctx = wa->ctx;

    for (;;) {
        csem_wait(&ctx->full);
        pthread_mutex_lock(&ctx->mtx);

        int item = ctx->buf[ctx->head];
        ctx->head = (ctx->head + 1) % ctx->buf_size;
        ctx->count--;
        assert(ctx->count >= 0 && ctx->count < ctx->buf_size);

        if (item == -1) {
            pthread_mutex_unlock(&ctx->mtx);
            csem_post(&ctx->empty);
            break;
        }

        assert(item >= 0 && item < ctx->total_items);
        ctx->seen[item]++;
        ctx->consumed_count++;
        ctx->consumed_sum += (long long)item;
        if (ctx->verbose) {
            printf("TAKE C%d item=%d count=%d\n", wa->id, item, ctx->count);
        }

        pthread_mutex_unlock(&ctx->mtx);
        csem_post(&ctx->empty);
    }
    return NULL;
}

int sync_prodcons_main(int argc, char **argv) {
    int producers = 2;
    int consumers = 2;
    int buf_size = 4;
    int items = 20;
    bool verbose = false;

    for (int i = 0; i < argc; i++) {
        const char *arg = argv[i];
        if (strcmp(arg, "--producers") == 0 || strcmp(arg, "-p") == 0) {
            if (i + 1 >= argc || !parse_int(argv[++i], &producers) || producers < 1) {
                die_msg("error: producers must be >= 1");
                return 1;
            }
        } else if (strcmp(arg, "--consumers") == 0 || strcmp(arg, "-c") == 0) {
            if (i + 1 >= argc || !parse_int(argv[++i], &consumers) || consumers < 1) {
                die_msg("error: consumers must be >= 1");
                return 1;
            }
        } else if (strcmp(arg, "--buf") == 0 || strcmp(arg, "-b") == 0) {
            if (i + 1 >= argc || !parse_int(argv[++i], &buf_size) || buf_size < 1) {
                die_msg("error: buffer size must be >= 1");
                return 1;
            }
        } else if (strcmp(arg, "--items") == 0 || strcmp(arg, "-n") == 0) {
            if (i + 1 >= argc || !parse_int(argv[++i], &items) || items < 1) {
                die_msg("error: items per producer must be >= 1");
                return 1;
            }
        } else if (strcmp(arg, "--verbose") == 0 || strcmp(arg, "--log") == 0 || strcmp(arg, "-v") == 0) {
            verbose = true;
        } else {
            die_msg("error: unknown option '%s'", arg);
            return 1;
        }
    }

    if (producers + consumers > MINIOS_MAX_THREADS) {
        die_msg("error: total threads (%d) exceeds limit (%d)",
                producers + consumers, MINIOS_MAX_THREADS);
        return 1;
    }

    ProdConsCtx ctx;
    memset(&ctx, 0, sizeof(ctx));
    ctx.buf_size = buf_size;
    ctx.items_per_prod = items;
    ctx.total_items = producers * items;
    ctx.verbose = verbose;

    ctx.buf = (int *)calloc((size_t)buf_size, sizeof(int));
    ctx.seen = (int *)calloc((size_t)ctx.total_items, sizeof(int));
    if (!ctx.buf || !ctx.seen) {
        free(ctx.buf);
        free(ctx.seen);
        die_msg("error: out of memory");
        return 1;
    }

    if (csem_init(&ctx.empty, buf_size) != 0 ||
        csem_init(&ctx.full, 0) != 0 ||
        pthread_mutex_init(&ctx.mtx, NULL) != 0) {
        free(ctx.buf);
        free(ctx.seen);
        die_msg("error: failed to initialize synchronization primitives");
        return 1;
    }

    pthread_t prod_tids[MINIOS_MAX_THREADS];
    pthread_t cons_tids[MINIOS_MAX_THREADS];
    WorkerArg prod_args[MINIOS_MAX_THREADS];
    WorkerArg cons_args[MINIOS_MAX_THREADS];

    for (int i = 0; i < producers; i++) {
        prod_args[i].id = i;
        prod_args[i].ctx = &ctx;
        if (pthread_create(&prod_tids[i], NULL, producer_fn, &prod_args[i]) != 0) {
            die_msg("error: failed to create producer thread");
            return 1;
        }
    }
    for (int i = 0; i < consumers; i++) {
        cons_args[i].id = i;
        cons_args[i].ctx = &ctx;
        if (pthread_create(&cons_tids[i], NULL, consumer_fn, &cons_args[i]) != 0) {
            die_msg("error: failed to create consumer thread");
            return 1;
        }
    }

    for (int i = 0; i < producers; i++) {
        pthread_join(prod_tids[i], NULL);
    }

    /* Send one sentinel (-1) per consumer so each exits cleanly. */
    for (int i = 0; i < consumers; i++) {
        csem_wait(&ctx.empty);
        pthread_mutex_lock(&ctx.mtx);
        ctx.buf[ctx.tail] = -1;
        ctx.tail = (ctx.tail + 1) % ctx.buf_size;
        ctx.count++;
        assert(ctx.count >= 1 && ctx.count <= ctx.buf_size);
        pthread_mutex_unlock(&ctx.mtx);
        csem_post(&ctx.full);
    }

    for (int i = 0; i < consumers; i++) {
        pthread_join(cons_tids[i], NULL);
    }

    bool exactly_once = true;
    for (int id = 0; id < ctx.total_items; id++) {
        if (ctx.seen[id] != 1) {
            exactly_once = false;
            break;
        }
    }

    printf("B2 Producer-Consumer\n");
    printf("Producers      : %d\n", producers);
    printf("Consumers      : %d\n", consumers);
    printf("Buffer Size    : %d\n", buf_size);
    printf("Produced Count : %lld\n", ctx.produced_count);
    printf("Consumed Count : %lld\n", ctx.consumed_count);
    printf("Produced Sum   : %lld\n", ctx.produced_sum);
    printf("Consumed Sum   : %lld\n", ctx.consumed_sum);
    printf("Exactly Once   : %s\n", exactly_once ? "OK" : "FAILED");

    bool ok = (ctx.produced_count == ctx.total_items) &&
              (ctx.consumed_count == ctx.total_items) &&
              (ctx.produced_sum == ctx.consumed_sum) &&
              (ctx.count == 0) &&
              exactly_once;

    csem_destroy(&ctx.empty);
    csem_destroy(&ctx.full);
    pthread_mutex_destroy(&ctx.mtx);
    free(ctx.buf);
    free(ctx.seen);

    if (!ok) {
        die_msg("error: producer-consumer verification failed");
        return 1;
    }

    printf("VERIFIED\n");
    return 0;
}
