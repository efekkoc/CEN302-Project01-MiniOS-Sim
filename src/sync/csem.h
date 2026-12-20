#ifndef MINIOS_CSEM_H
#define MINIOS_CSEM_H

#include <pthread.h>

typedef struct {
    pthread_mutex_t mtx;
    pthread_cond_t cv;
    int count;
} csem_t;

int csem_init(csem_t *sem, int initial);
void csem_wait(csem_t *sem);
void csem_post(csem_t *sem);
void csem_destroy(csem_t *sem);

#endif /* MINIOS_CSEM_H */
