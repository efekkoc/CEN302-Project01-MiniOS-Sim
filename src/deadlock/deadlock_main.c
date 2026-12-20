#include "deadlock/deadlock.h"
#include "common.h"

#include <string.h>

int deadlock_main(int argc, char **argv) {
    if (argc < 1) {
        die_msg("usage: ./minios deadlock <bank|detect> <input_file>");
        return 1;
    }

    const char *sub = argv[0];
    if (strcmp(sub, "bank") == 0) {
        return deadlock_bank_main(argc - 1, argv + 1);
    }
    if (strcmp(sub, "detect") == 0) {
        return deadlock_detect_main(argc - 1, argv + 1);
    }

    die_msg("error: unknown deadlock subcommand '%s' (expected bank or detect)", sub);
    return 1;
}
