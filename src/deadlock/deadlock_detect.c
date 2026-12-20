#include "deadlock/deadlock.h"
#include "common.h"

#include <ctype.h>
#include <stdbool.h>
#include <stdio.h>
#include <stdlib.h>
#include <string.h>

static bool next_data_line(FILE *fp, char *buf, size_t sz, int *line_no) {
    while (fgets(buf, (int)sz, fp) != NULL) {
        (*line_no)++;
        char *p = buf;
        while (*p && isspace((unsigned char)*p)) {
            p++;
        }
        if (*p == '\0' || *p == '#') {
            continue;
        }
        return true;
    }
    return false;
}

static bool parse_int_row(char *line, int m, int *out, int line_no) {
    int count = 0;
    char *p = line;
    while (*p) {
        while (*p && isspace((unsigned char)*p)) {
            p++;
        }
        if (*p == '\0' || *p == '#') {
            break;
        }
        char *tok = p;
        while (*p && !isspace((unsigned char)*p)) {
            p++;
        }
        if (*p) {
            *p++ = '\0';
        }
        if (count >= m) {
            die_msg("error: line %d has too many integers (expected %d)", line_no, m);
            return false;
        }
        if (!parse_int(tok, &out[count]) || out[count] < 0) {
            die_msg("error: line %d invalid non-negative integer '%s'", line_no, tok);
            return false;
        }
        count++;
    }
    if (count != m) {
        die_msg("error: line %d expected %d integers, got %d", line_no, m, count);
        return false;
    }
    return true;
}

static void print_vec(const int *v, int m) {
    printf("[");
    for (int j = 0; j < m; j++) {
        printf("%s%d", j == 0 ? "" : " ", v[j]);
    }
    printf("]");
}

/* Returns number of deadlocked processes and populates deadlocked[]. */
static int detect_deadlock(int n, int m, const int avail[DL_MAX_RES],
                           const int alloc[DL_MAX_PROCS][DL_MAX_RES],
                           const int req[DL_MAX_PROCS][DL_MAX_RES],
                           bool deadlocked[DL_MAX_PROCS]) {
    int work[DL_MAX_RES];
    bool finish[DL_MAX_PROCS];

    for (int j = 0; j < m; j++) {
        work[j] = avail[j];
    }
    for (int i = 0; i < n; i++) {
        bool zero_alloc = true;
        for (int j = 0; j < m; j++) {
            if (alloc[i][j] != 0) {
                zero_alloc = false;
                break;
            }
        }
        finish[i] = zero_alloc;
    }

    bool progress = true;
    while (progress) {
        progress = false;
        for (int i = 0; i < n; i++) {
            if (finish[i]) {
                continue;
            }
            bool can_run = true;
            for (int j = 0; j < m; j++) {
                if (req[i][j] > work[j]) {
                    can_run = false;
                    break;
                }
            }
            if (can_run) {
                for (int j = 0; j < m; j++) {
                    work[j] += alloc[i][j];
                }
                finish[i] = true;
                progress = true;
            }
        }
    }

    int count = 0;
    for (int i = 0; i < n; i++) {
        deadlocked[i] = !finish[i];
        if (deadlocked[i]) {
            count++;
        }
    }
    return count;
}

/* Pick deadlocked victim holding fewest total resource units; tie -> higher PID. */
static int pick_victim(int n, int m, const int alloc[DL_MAX_PROCS][DL_MAX_RES],
                       const bool deadlocked[DL_MAX_PROCS], int *out_units) {
    int best = -1;
    int best_units = 0;
    for (int i = 0; i < n; i++) {
        if (!deadlocked[i]) {
            continue;
        }
        int units = 0;
        for (int j = 0; j < m; j++) {
            units += alloc[i][j];
        }
        if (best < 0 || units < best_units || (units == best_units && i > best)) {
            best = i;
            best_units = units;
        }
    }
    *out_units = best_units;
    return best;
}

int deadlock_detect_main(int argc, char **argv) {
    if (argc != 1 || argv[0][0] == '-') {
        die_msg("usage: ./minios deadlock detect <input_file>");
        return 1;
    }

    const char *path = argv[0];
    FILE *fp = fopen(path, "r");
    if (!fp) {
        die_msg("error: cannot open detect input file '%s'", path);
        return 1;
    }

    char line[1024];
    int line_no = 0;

    if (!next_data_line(fp, line, sizeof(line), &line_no)) {
        fclose(fp);
        die_msg("error: empty detect input file '%s'", path);
        return 1;
    }

    int dims[2] = {0, 0};
    if (!parse_int_row(line, 2, dims, line_no)) {
        fclose(fp);
        return 1;
    }
    int n = dims[0];
    int m = dims[1];
    if (n < 1 || n > DL_MAX_PROCS || m < 1 || m > DL_MAX_RES) {
        fclose(fp);
        die_msg("error: invalid dimensions n=%d m=%d", n, m);
        return 1;
    }

    int avail[DL_MAX_RES];
    int alloc[DL_MAX_PROCS][DL_MAX_RES];
    int req[DL_MAX_PROCS][DL_MAX_RES];

    if (!next_data_line(fp, line, sizeof(line), &line_no) ||
        !parse_int_row(line, m, avail, line_no)) {
        fclose(fp);
        return 1;
    }
    for (int i = 0; i < n; i++) {
        if (!next_data_line(fp, line, sizeof(line), &line_no) ||
            !parse_int_row(line, m, alloc[i], line_no)) {
            fclose(fp);
            return 1;
        }
    }
    for (int i = 0; i < n; i++) {
        if (!next_data_line(fp, line, sizeof(line), &line_no) ||
            !parse_int_row(line, m, req[i], line_no)) {
            fclose(fp);
            return 1;
        }
    }
    fclose(fp);

    bool deadlocked[DL_MAX_PROCS];
    int dl_count = detect_deadlock(n, m, avail, alloc, req, deadlocked);
    if (dl_count == 0) {
        printf("NO DEADLOCK\n");
        return 0;
    }

    int step = 0;
    while (dl_count > 0) {
        printf("DEADLOCK:");
        for (int i = 0; i < n; i++) {
            if (deadlocked[i]) {
                printf(" P%d", i);
            }
        }
        printf("\n");

        int units = 0;
        int victim = pick_victim(n, m, alloc, deadlocked, &units);
        int released[DL_MAX_RES];
        for (int j = 0; j < m; j++) {
            released[j] = alloc[victim][j];
            avail[j] += alloc[victim][j];
            alloc[victim][j] = 0;
            req[victim][j] = 0;
        }

        step++;
        printf("Recovery step %d: terminate P%d (units=%d, released=", step, victim, units);
        print_vec(released, m);
        printf(") -> Available=");
        print_vec(avail, m);
        printf("\n");

        dl_count = detect_deadlock(n, m, avail, alloc, req, deadlocked);
    }

    printf("NO DEADLOCK (recovered in %d step%s)\n", step, step == 1 ? "" : "s");
    return 0;
}
