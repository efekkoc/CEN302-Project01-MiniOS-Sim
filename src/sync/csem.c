#include "sync/csem.h"

int csem_init(csem_t *sem, int initial) {
    if (!sem || initial < 0) {
        return -1;
    }
    if (pthread_mutex_init(&sem->mtx, NULL) != 0) {
        return -1;
    }
    if (pthread_cond_init(&sem->cv, NULL) != 0) {
        pthread_mutex_destroy(&sem->mtx);
        return -1;
    }
    sem->count = initial;
    return 0;
}

void csem_wait(csem_t *sem) {
    pthread_mutex_lock(&sem->mtx);
    while (sem->count == 0) {
        pthread_cond_wait(&sem->cv, &sem->mtx);
    }
    sem->count--;
    pthread_mutex_unlock(&sem->mtx);
}

void csem_post(csem_t *sem) {
    pthread_mutex_lock(&sem->mtx);
    sem->count++;
    pthread_cond_signal(&sem->cv);
    pthread_mutex_unlock(&sem->mtx);
}

void csem_destroy(csem_t *sem) {
    pthread_cond_destroy(&sem->cv);
    pthread_mutex_destroy(&sem->mtx);
}
