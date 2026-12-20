#include "variant.h"
#include "common.h"

#include <ctype.h>
#include <errno.h>
#include <stdbool.h>
#include <stdint.h>
#include <stdio.h>
#include <stdlib.h>
#include <string.h>

static bool parse_u64(const char *str, uint64_t *out) {
    if (!str || *str == '\0' || isspace((unsigned char)str[0]) || str[0] == '-') {
        return false;
    }
    char *end = NULL;
    errno = 0;
    unsigned long long val = strtoull(str, &end, 10);
    if (errno == ERANGE || end == str || *end != '\0') {
        return false;
    }
    *out = (uint64_t)val;
    return true;
}

/* Deterministic SplitMix64 PRNG for reproducible personal datasets. */
static uint64_t splitmix64_next(uint64_t *state) {
    uint64_t z = (*state += 0x9E3779B97F4A7C15ULL);
    z = (z ^ (z >> 30)) * 0xBF58476D1CE4E5B9ULL;
    z = (z ^ (z >> 27)) * 0x94D049BB133111EBULL;
    return z ^ (z >> 31);
}

static void print_variant_summary(uint64_t student_no) {
    static const char *sched_names[3] = {"HRRN", "lottery", "MLFQ"};
    static const char *sync_names[3]  = {"readers-writers", "barber", "smokers"};
    static const char *alloc_names[2] = {"next fit", "buddy"};
    static const char *page_names[2]  = {"clock", "LFU"};

    unsigned int v = (unsigned int)(student_no % 36ULL);
    unsigned int s_idx = v % 3U;
    unsigned int y_idx = (v / 3U) % 3U;
    unsigned int a_idx = (v / 9U) % 2U;
    unsigned int p_idx = (v / 18U) % 2U;

    printf("Student Number : %llu\n", (unsigned long long)student_no);
    printf("Variant Index  : %u (mod 36)\n", v);
    printf("Extra Scheduler: %s\n", sched_names[s_idx]);
    printf("Extra Sync (B4): %s\n", sync_names[y_idx]);
    printf("Extra Allocator: %s\n", alloc_names[a_idx]);
    printf("Extra Paging   : %s\n", page_names[p_idx]);
}

static void print_variant_workload(uint64_t student_no) {
    uint64_t rng = student_no ^ 0x574F524B4C4F4144ULL;
    int arrival = 0;

    printf("# pid arrival priority bursts\n");
    for (int i = 1; i <= 8; i++) {
        if (i > 1) {
            arrival += (int)(splitmix64_next(&rng) % 4ULL);
        }
        int prio = 1 + (int)(splitmix64_next(&rng) % 5ULL);
        int has_io = (int)(splitmix64_next(&rng) % 2ULL);
        int cpu1 = 2 + (int)(splitmix64_next(&rng) % 7ULL);
        if (has_io) {
            int io1 = 2 + (int)(splitmix64_next(&rng) % 5ULL);
            int cpu2 = 1 + (int)(splitmix64_next(&rng) % 6ULL);
            printf("P%d %d %d %d %d %d\n", i, arrival, prio, cpu1, io1, cpu2);
        } else {
            printf("P%d %d %d %d\n", i, arrival, prio, cpu1);
        }
    }
}

static void print_variant_refs(uint64_t student_no) {
    uint64_t rng = student_no ^ 0x5041474552454653ULL;
    for (int i = 0; i < 24; i++) {
        int page = (int)(splitmix64_next(&rng) % 8ULL);
        printf("%s%d", i == 0 ? "" : " ", page);
    }
    printf("\n");
}

int variant_main(int argc, char **argv) {
    if (argc < 1 || argc > 2) {
        die_msg("usage: ./minios variant <STUDENT_NO> [--workload|--refs]");
        return 1;
    }

    uint64_t student_no = 0;
    if (!parse_u64(argv[0], &student_no)) {
        die_msg("error: invalid student number '%s'", argv[0]);
        return 1;
    }

    if (argc == 1) {
        print_variant_summary(student_no);
        return 0;
    }

    if (strcmp(argv[1], "--workload") == 0) {
        print_variant_workload(student_no);
        return 0;
    }
    if (strcmp(argv[1], "--refs") == 0) {
        print_variant_refs(student_no);
        return 0;
    }

    die_msg("error: unknown variant option '%s'", argv[1]);
    return 1;
}
