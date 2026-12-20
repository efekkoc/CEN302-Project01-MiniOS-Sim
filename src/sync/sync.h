#ifndef MINIOS_SYNC_H
#define MINIOS_SYNC_H

#define MINIOS_MAX_THREADS 64

int sync_main(int argc, char **argv);
int sync_counter_main(int argc, char **argv);
int sync_prodcons_main(int argc, char **argv);
int sync_philo_main(int argc, char **argv);
int sync_barber_main(int argc, char **argv);

#endif /* MINIOS_SYNC_H */
