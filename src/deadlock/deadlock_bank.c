#include "deadlock/deadlock.h"
#include "common.h"

#include <ctype.h>
#include <stdbool.h>
#include <stdio.h>
#include <stdlib.h>
#include <string.h>

typedef struct {
    int pid;
    int req[DL_MAX_RES];
} BankRequest;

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

static int tokenize_line(char *line, char **tokens, int max_tok) {
    int n = 0;
    char *p = line;
    while (*p) {
        while (*p && isspace((unsigned char)*p)) {
            p++;
        }
        if (*p == '\0' || *p == '#') {
            break;
        }
        if (n >= max_tok) {
            return -1;
        }
        tokens[n++] = p;
        while (*p && !isspace((unsigned char)*p)) {
            p++;
        }
        if (*p) {
            *p++ = '\0';
        }
    }
    return n;
}

static bool parse_pid_token(const char *tok, int n_procs, int *out_pid) {
    if (!tok || *tok == '\0') {
        return false;
    }
    const char *num = tok;
    if (tok[0] == 'P' || tok[0] == 'p') {
        num = tok + 1;
    }
    int v = -1;
    if (!parse_int(num, &v) || v < 0 || v >= n_procs) {
        return false;
    }
    *out_pid = v;
    return true;
}

static bool parse_int_row(char *line, int m, int *out, int line_no) {
    char *toks[DL_MAX_RES + 4];
    int ntok = tokenize_line(line, toks, DL_MAX_RES + 4);
    if (ntok != m) {
        die_msg("error: line %d expected %d integers, got %d", line_no, m, ntok);
        return false;
    }
    for (int j = 0; j < m; j++) {
        if (!parse_int(toks[j], &out[j]) || out[j] < 0) {
            die_msg("error: line %d invalid non-negative integer '%s'", line_no, toks[j]);
            return false;
        }
    }
    return true;
}

/* Banker's safety check using lowest eligible process index at each step. */
static bool is_safe_state(int n, int m, const int avail[DL_MAX_RES],
                          const int alloc[DL_MAX_PROCS][DL_MAX_RES],
                          const int need[DL_MAX_PROCS][DL_MAX_RES],
                          int seq_out[DL_MAX_PROCS]) {
    int work[DL_MAX_RES];
    bool finish[DL_MAX_PROCS];

    for (int j = 0; j < m; j++) {
        work[j] = avail[j];
    }
    for (int i = 0; i < n; i++) {
        finish[i] = false;
    }

    int count = 0;
    while (count < n) {
        int picked = -1;
        for (int i = 0; i < n; i++) {
            if (finish[i]) {
                continue;
            }
            bool ok = true;
            for (int j = 0; j < m; j++) {
                if (need[i][j] > work[j]) {
                    ok = false;
                    break;
                }
            }
            if (ok) {
                picked = i;
                break; /* lowest eligible process number */
            }
        }
        if (picked < 0) {
            return false;
        }
        for (int j = 0; j < m; j++) {
            work[j] += alloc[picked][j];
        }
        finish[picked] = true;
        seq_out[count++] = picked;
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

static void print_seq(const int *seq, int n) {
    for (int i = 0; i < n; i++) {
        printf("%sP%d", i == 0 ? "" : " ", seq[i]);
    }
}

int deadlock_bank_main(int argc, char **argv) {
    if (argc != 1 || argv[0][0] == '-') {
        die_msg("usage: ./minios deadlock bank <input_file>");
        return 1;
    }

    const char *path = argv[0];
    FILE *fp = fopen(path, "r");
    if (!fp) {
        die_msg("error: cannot open banker input file '%s'", path);
        return 1;
    }

    char line[1024];
    int line_no = 0;

    if (!next_data_line(fp, line, sizeof(line), &line_no)) {
        fclose(fp);
        die_msg("error: empty banker input file '%s'", path);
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

    int total[DL_MAX_RES];
    if (!next_data_line(fp, line, sizeof(line), &line_no) ||
        !parse_int_row(line, m, total, line_no)) {
        fclose(fp);
        return 1;
    }

    int alloc[DL_MAX_PROCS][DL_MAX_RES];
    int maxm[DL_MAX_PROCS][DL_MAX_RES];
    int need[DL_MAX_PROCS][DL_MAX_RES];
    int avail[DL_MAX_RES];

    for (int i = 0; i < n; i++) {
        if (!next_data_line(fp, line, sizeof(line), &line_no) ||
            !parse_int_row(line, m, alloc[i], line_no)) {
            fclose(fp);
            return 1;
        }
    }
    for (int i = 0; i < n; i++) {
        if (!next_data_line(fp, line, sizeof(line), &line_no) ||
            !parse_int_row(line, m, maxm[i], line_no)) {
            fclose(fp);
            return 1;
        }
    }

    for (int j = 0; j < m; j++) {
        int sum = 0;
        for (int i = 0; i < n; i++) {
            if (alloc[i][j] > maxm[i][j]) {
                fclose(fp);
                die_msg("error: allocation exceeds max for P%d resource %d", i, j);
                return 1;
            }
            need[i][j] = maxm[i][j] - alloc[i][j];
            sum += alloc[i][j];
        }
        avail[j] = total[j] - sum;
        if (avail[j] < 0) {
            fclose(fp);
            die_msg("error: total allocation exceeds total instances for resource %d", j);
            return 1;
        }
    }

    /* Read optional requests. */
    BankRequest *reqs = NULL;
    int num_reqs = 0;
    int cap_reqs = 0;
    while (next_data_line(fp, line, sizeof(line), &line_no)) {
        char *toks[DL_MAX_RES + 4];
        int ntok = tokenize_line(line, toks, DL_MAX_RES + 4);
        int offset = 0;
        if (ntok == m + 2 && (strcmp(toks[0], "REQ") == 0 || strcmp(toks[0], "req") == 0)) {
            offset = 1;
        } else if (ntok != m + 1) {
            free(reqs);
            fclose(fp);
            die_msg("error: line %d malformed request (expected '<pid> r0 ...')", line_no);
            return 1;
        }

        int pid = -1;
        if (!parse_pid_token(toks[offset], n, &pid)) {
            free(reqs);
            fclose(fp);
            die_msg("error: line %d invalid process '%s'", line_no, toks[offset]);
            return 1;
        }

        if (num_reqs == cap_reqs) {
            cap_reqs = cap_reqs == 0 ? 16 : cap_reqs * 2;
            BankRequest *tmp = (BankRequest *)realloc(reqs, (size_t)cap_reqs * sizeof(BankRequest));
            if (!tmp) {
                free(reqs);
                fclose(fp);
                die_msg("error: out of memory");
                return 1;
            }
            reqs = tmp;
        }
        reqs[num_reqs].pid = pid;
        for (int j = 0; j < m; j++) {
            int val = -1;
            if (!parse_int(toks[offset + 1 + j], &val) || val < 0) {
                free(reqs);
                fclose(fp);
                die_msg("error: line %d invalid request value '%s'", line_no, toks[offset + 1 + j]);
                return 1;
            }
            reqs[num_reqs].req[j] = val;
        }
        num_reqs++;
    }
    fclose(fp);

    /* Print calculated Available and Need. */
    printf("Available: ");
    print_vec(avail, m);
    printf("\nNeed:\n");
    for (int i = 0; i < n; i++) {
        printf("  P%d: ", i);
        print_vec(need[i], m);
        printf("\n");
    }

    int seq[DL_MAX_PROCS];
    if (is_safe_state(n, m, avail, alloc, need, seq)) {
        printf("Initial State: SAFE (");
        print_seq(seq, n);
        printf(")\n");
    } else {
        printf("Initial State: UNSAFE\n");
    }

    /* Process requests in file order; only GRANTED modifies state. */
    for (int r = 0; r < num_reqs; r++) {
        int p = reqs[r].pid;
        printf("Request #%d P%d ", r + 1, p);
        print_vec(reqs[r].req, m);
        printf(" -> ");

        bool exceeds_need = false;
        for (int j = 0; j < m; j++) {
            if (reqs[r].req[j] > need[p][j]) {
                exceeds_need = true;
                break;
            }
        }
        if (exceeds_need) {
            printf("DENIED (exceeds need)\n");
            continue;
        }

        bool unavailable = false;
        for (int j = 0; j < m; j++) {
            if (reqs[r].req[j] > avail[j]) {
                unavailable = true;
                break;
            }
        }
        if (unavailable) {
            printf("DENIED (resources unavailable)\n");
            continue;
        }

        /* Tentative allocation. */
        for (int j = 0; j < m; j++) {
            avail[j] -= reqs[r].req[j];
            alloc[p][j] += reqs[r].req[j];
            need[p][j] -= reqs[r].req[j];
        }

        if (is_safe_state(n, m, avail, alloc, need, seq)) {
            printf("GRANTED (safe: ");
            print_seq(seq, n);
            printf(")\n");
        } else {
            /* Roll back tentative allocation. */
            for (int j = 0; j < m; j++) {
                avail[j] += reqs[r].req[j];
                alloc[p][j] -= reqs[r].req[j];
                need[p][j] += reqs[r].req[j];
            }
            printf("DENIED (unsafe)\n");
        }
    }

    free(reqs);
    return 0;
}
