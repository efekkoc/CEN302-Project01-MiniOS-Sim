#ifndef MINIOS_DEADLOCK_H
#define MINIOS_DEADLOCK_H

#define DL_MAX_PROCS 64
#define DL_MAX_RES   32

int deadlock_main(int argc, char **argv);
int deadlock_bank_main(int argc, char **argv);
int deadlock_detect_main(int argc, char **argv);

#endif /* MINIOS_DEADLOCK_H */
