#include "common.h"
#include "deadlock/deadlock.h"
#include "sched/sched.h"
#include "sync/sync.h"
#include "variant.h"

#include <string.h>

int main(int argc, char **argv) {
    if (argc < 2) {
        die_msg("usage: ./minios <sched|sync|deadlock|mem|variant|run|fs> [options]");
        return 1;
    }

    const char *cmd = argv[1];
    if (strcmp(cmd, "sched") == 0) {
        return sched_main(argc - 2, argv + 2);
    }
    if (strcmp(cmd, "sync") == 0) {
        return sync_main(argc - 2, argv + 2);
    }
    if (strcmp(cmd, "deadlock") == 0) {
        return deadlock_main(argc - 2, argv + 2);
    }
    if (strcmp(cmd, "variant") == 0) {
        return variant_main(argc - 2, argv + 2);
    }
    if (strcmp(cmd, "mem") == 0 || strcmp(cmd, "run") == 0 || strcmp(cmd, "fs") == 0) {
        die_msg("not implemented");
        return 1;
    }

    die_msg("error: unknown command '%s'", cmd);
    return 1;
}
