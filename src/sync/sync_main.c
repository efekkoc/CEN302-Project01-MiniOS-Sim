#include "sync/sync.h"
#include "common.h"

#include <string.h>

int sync_main(int argc, char **argv) {
    if (argc < 1) {
        die_msg("usage: ./minios sync <counter|prodcons|philo|barber> [options]");
        return 1;
    }

    const char *sub = argv[0];
    if (strcmp(sub, "counter") == 0) {
        return sync_counter_main(argc - 1, argv + 1);
    }
    if (strcmp(sub, "prodcons") == 0 || strcmp(sub, "pc") == 0) {
        return sync_prodcons_main(argc - 1, argv + 1);
    }
    if (strcmp(sub, "philo") == 0 || strcmp(sub, "philosophers") == 0) {
        return sync_philo_main(argc - 1, argv + 1);
    }
    if (strcmp(sub, "barber") == 0) {
        return sync_barber_main(argc - 1, argv + 1);
    }
    if (strcmp(sub, "rw") == 0 || strcmp(sub, "readers-writers") == 0 ||
        strcmp(sub, "smokers") == 0) {
        die_msg("not implemented");
        return 1;
    }

    die_msg("error: unknown sync subcommand '%s'", sub);
    return 1;
}
