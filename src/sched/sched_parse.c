#include "sched/sched.h"
#include "common.h"

#include <ctype.h>
#include <stdio.h>
#include <stdlib.h>
#include <string.h>

static int cmp_pcb_pid(const void *a, const void *b) {
    const PCB *pa = (const PCB *)a;
    const PCB *pb = (const PCB *)b;
    return strcmp(pa->pid, pb->pid);
}

void sched_free_workload(Workload *wl) {
    if (!wl) {
        return;
    }
    for (int i = 0; i < wl->count; i++) {
        free(wl->procs[i].bursts);
    }
    free(wl->procs);
    wl->procs = NULL;
    wl->count = 0;
}

static bool has_duplicate_pid(const Workload *wl, const char *pid) {
    for (int i = 0; i < wl->count; i++) {
        if (strcmp(wl->procs[i].pid, pid) == 0) {
            return true;
        }
    }
    return false;
}

bool sched_load_workload(const char *path, Workload *wl) {
    wl->procs = NULL;
    wl->count = 0;

    FILE *fp = fopen(path, "r");
    if (!fp) {
        die_msg("error: cannot open workload file '%s'", path);
        return false;
    }

    int cap = 16;
    wl->procs = (PCB *)calloc((size_t)cap, sizeof(PCB));
    if (!wl->procs) {
        fclose(fp);
        die_msg("error: out of memory");
        return false;
    }

    char line[4096];
    int line_no = 0;
    while (fgets(line, sizeof(line), fp) != NULL) {
        line_no++;

        /* Reject overly long lines that didn't fit in buffer. */
        size_t len = strlen(line);
        if (len == sizeof(line) - 1 && line[len - 1] != '\n') {
            fclose(fp);
            sched_free_workload(wl);
            die_msg("error: line %d in '%s' is too long", line_no, path);
            return false;
        }

        /* Skip leading whitespace. */
        char *p = line;
        while (*p && isspace((unsigned char)*p)) {
            p++;
        }
        if (*p == '\0' || *p == '#') {
            continue;
        }

        /* Tokenize whitespace-separated fields. */
        char *tokens[512];
        int ntok = 0;
        while (*p) {
            while (*p && isspace((unsigned char)*p)) {
                p++;
            }
            if (*p == '\0') {
                break;
            }
            if (*p == '#') {
                break;
            }
            if (ntok >= 512) {
                fclose(fp);
                sched_free_workload(wl);
                die_msg("error: too many tokens on line %d", line_no);
                return false;
            }
            tokens[ntok++] = p;
            while (*p && !isspace((unsigned char)*p)) {
                p++;
            }
            if (*p) {
                *p++ = '\0';
            }
        }

        if (ntok == 0) {
            continue;
        }
        if (ntok < 4) {
            fclose(fp);
            sched_free_workload(wl);
            die_msg("error: line %d requires pid, arrival, priority and at least one CPU burst", line_no);
            return false;
        }

        int num_bursts = ntok - 3;
        if (num_bursts % 2 == 0) {
            fclose(fp);
            sched_free_workload(wl);
            die_msg("error: line %d must have an odd number of bursts (start and end with CPU)", line_no);
            return false;
        }

        if (strlen(tokens[0]) >= MAX_PID_LEN) {
            fclose(fp);
            sched_free_workload(wl);
            die_msg("error: PID '%s' on line %d exceeds max length", tokens[0], line_no);
            return false;
        }
        if (has_duplicate_pid(wl, tokens[0])) {
            fclose(fp);
            sched_free_workload(wl);
            die_msg("error: duplicate PID '%s' on line %d", tokens[0], line_no);
            return false;
        }

        int arrival = 0;
        int priority = 0;
        if (!parse_int(tokens[1], &arrival) || arrival < 0) {
            fclose(fp);
            sched_free_workload(wl);
            die_msg("error: invalid arrival time '%s' on line %d", tokens[1], line_no);
            return false;
        }
        if (!parse_int(tokens[2], &priority) || priority < 0) {
            fclose(fp);
            sched_free_workload(wl);
            die_msg("error: invalid priority '%s' on line %d", tokens[2], line_no);
            return false;
        }

        int *bursts = (int *)malloc((size_t)num_bursts * sizeof(int));
        if (!bursts) {
            fclose(fp);
            sched_free_workload(wl);
            die_msg("error: out of memory");
            return false;
        }
        for (int i = 0; i < num_bursts; i++) {
            int b = 0;
            if (!parse_int(tokens[3 + i], &b) || b <= 0) {
                free(bursts);
                fclose(fp);
                sched_free_workload(wl);
                die_msg("error: invalid burst '%s' on line %d (must be positive integer)", tokens[3 + i], line_no);
                return false;
            }
            bursts[i] = b;
        }

        if (wl->count == cap) {
            cap *= 2;
            PCB *tmp = (PCB *)realloc(wl->procs, (size_t)cap * sizeof(PCB));
            if (!tmp) {
                free(bursts);
                fclose(fp);
                sched_free_workload(wl);
                die_msg("error: out of memory");
                return false;
            }
            wl->procs = tmp;
        }

        PCB *pcb = &wl->procs[wl->count++];
        memset(pcb, 0, sizeof(PCB));
        strcpy(pcb->pid, tokens[0]);
        pcb->arrival = arrival;
        pcb->orig_priority = priority;
        pcb->curr_priority = priority;
        pcb->bursts = bursts;
        pcb->num_bursts = num_bursts;
        pcb->burst_idx = 0;
        pcb->remaining = bursts[0];
        pcb->state = STATE_NEW;
        pcb->first_dispatch = -1;
    }

    fclose(fp);

    if (wl->count == 0) {
        sched_free_workload(wl);
        die_msg("error: workload file '%s' contains no processes", path);
        return false;
    }

    /* Sort by PID so arrivals, I/O completions and CSV rows are naturally in PID order. */
    qsort(wl->procs, (size_t)wl->count, sizeof(PCB), cmp_pcb_pid);
    return true;
}

static bool parse_policy_name(const char *name, SchedPolicy *out, bool *is_unimplemented) {
    *is_unimplemented = false;
    if (strcmp(name, "fcfs") == 0) {
        *out = SCHED_FCFS;
        return true;
    }
    if (strcmp(name, "sjf") == 0) {
        *out = SCHED_SJF;
        return true;
    }
    if (strcmp(name, "srtf") == 0) {
        *out = SCHED_SRTF;
        return true;
    }
    if (strcmp(name, "priority") == 0 || strcmp(name, "prio") == 0) {
        *out = SCHED_PRIORITY;
        return true;
    }
    if (strcmp(name, "rr") == 0) {
        *out = SCHED_RR;
        return true;
    }
    if (strcmp(name, "hrrn") == 0 || strcmp(name, "lottery") == 0 || strcmp(name, "mlfq") == 0) {
        *is_unimplemented = true;
        return false;
    }
    return false;
}

int sched_main(int argc, char **argv) {
    SchedConfig cfg;
    memset(&cfg, 0, sizeof(cfg));
    cfg.quantum = 4;
    cfg.cs_cost = 0;
    cfg.aging_interval = 5;

    for (int i = 0; i < argc; i++) {
        const char *arg = argv[i];
        if (strcmp(arg, "-a") == 0 || strcmp(arg, "--algo") == 0) {
            if (i + 1 >= argc) {
                die_msg("error: option '%s' requires a policy name", arg);
                return 1;
            }
            bool unimpl = false;
            if (!parse_policy_name(argv[++i], &cfg.policy, &unimpl)) {
                if (unimpl) {
                    die_msg("not implemented");
                } else {
                    die_msg("error: unknown scheduling policy '%s'", argv[i]);
                }
                return 1;
            }
            cfg.has_policy = true;
        } else if (strcmp(arg, "-q") == 0 || strcmp(arg, "--quantum") == 0) {
            if (i + 1 >= argc || !parse_int(argv[++i], &cfg.quantum) || cfg.quantum <= 0) {
                die_msg("error: quantum must be a positive integer");
                return 1;
            }
        } else if (strcmp(arg, "--cs") == 0 || strcmp(arg, "-c") == 0 || strcmp(arg, "--context-switch") == 0) {
            if (i + 1 >= argc || !parse_int(argv[++i], &cfg.cs_cost) || cfg.cs_cost < 0) {
                die_msg("error: context-switch cost must be a non-negative integer");
                return 1;
            }
        } else if (strcmp(arg, "--aging") == 0 || strcmp(arg, "--age") == 0) {
            if (i + 1 >= argc || !parse_int(argv[++i], &cfg.aging_interval) || cfg.aging_interval < 0) {
                die_msg("error: aging interval must be a non-negative integer");
                return 1;
            }
        } else if (strcmp(arg, "--trace") == 0) {
            cfg.trace = true;
        } else if (strcmp(arg, "--csv") == 0) {
            cfg.csv = true;
        } else if (strcmp(arg, "--compare") == 0) {
            cfg.compare = true;
        } else if (arg[0] == '-') {
            die_msg("error: unknown option '%s'", arg);
            return 1;
        } else {
            if (cfg.input_path != NULL) {
                die_msg("error: unexpected extra argument '%s'", arg);
                return 1;
            }
            cfg.input_path = arg;
        }
    }

    if (!cfg.input_path) {
        die_msg("error: missing workload input file");
        return 1;
    }
    if (!cfg.compare && !cfg.has_policy) {
        die_msg("error: specify a policy with -a <fcfs|sjf|srtf|priority|rr> or use --compare");
        return 1;
    }
    if (cfg.compare && cfg.csv) {
        die_msg("error: --compare and --csv cannot be combined");
        return 1;
    }

    Workload wl;
    if (!sched_load_workload(cfg.input_path, &wl)) {
        return 1;
    }

    if (cfg.compare) {
        SchedResult results[SCHED_POLICY_COUNT];
        memset(results, 0, sizeof(results));
        for (int p = 0; p < SCHED_POLICY_COUNT; p++) {
            SchedConfig pcfg = cfg;
            pcfg.policy = (SchedPolicy)p;
            pcfg.trace = false;
            if (!sched_run(&wl, &pcfg, &results[p])) {
                for (int j = 0; j < p; j++) {
                    sched_free_result(&results[j]);
                }
                sched_free_workload(&wl);
                return 1;
            }
        }
        sched_print_compare(results, SCHED_POLICY_COUNT, &cfg);
        for (int p = 0; p < SCHED_POLICY_COUNT; p++) {
            sched_free_result(&results[p]);
        }
        sched_free_workload(&wl);
        return 0;
    }

    SchedResult res;
    if (!sched_run(&wl, &cfg, &res)) {
        sched_free_workload(&wl);
        return 1;
    }

    if (cfg.csv) {
        sched_print_csv(&res);
    } else {
        sched_print_full(&res, &cfg);
    }

    sched_free_result(&res);
    sched_free_workload(&wl);
    return 0;
}
