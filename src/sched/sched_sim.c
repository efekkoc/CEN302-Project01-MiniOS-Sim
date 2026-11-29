#include "sched/sched.h"
#include "common.h"

#include <stdlib.h>
#include <string.h>

static bool append_gantt(SchedResult *res, const char *label, int start, int end) {
    if (res->num_gantt > 0) {
        GanttSegment *last = &res->gantt[res->num_gantt - 1];
        if (strcmp(last->label, label) == 0 && last->end == start) {
            last->end = end;
            return true;
        }
    }
    if (res->num_gantt == res->cap_gantt) {
        int new_cap = res->cap_gantt == 0 ? 64 : res->cap_gantt * 2;
        GanttSegment *tmp = (GanttSegment *)realloc(res->gantt, (size_t)new_cap * sizeof(GanttSegment));
        if (!tmp) {
            die_msg("error: out of memory");
            return false;
        }
        res->gantt = tmp;
        res->cap_gantt = new_cap;
    }
    GanttSegment *seg = &res->gantt[res->num_gantt++];
    strncpy(seg->label, label, MAX_PID_LEN - 1);
    seg->label[MAX_PID_LEN - 1] = '\0';
    seg->start = start;
    seg->end = end;
    return true;
}

static bool append_trace(SchedResult *res, bool enabled, int tick, const char *pid,
                         ProcState from, ProcState to, const char *reason) {
    if (!enabled) {
        return true;
    }
    if (res->num_traces == res->cap_traces) {
        int new_cap = res->cap_traces == 0 ? 64 : res->cap_traces * 2;
        TraceEvent *tmp = (TraceEvent *)realloc(res->traces, (size_t)new_cap * sizeof(TraceEvent));
        if (!tmp) {
            die_msg("error: out of memory");
            return false;
        }
        res->traces = tmp;
        res->cap_traces = new_cap;
    }
    TraceEvent *ev = &res->traces[res->num_traces++];
    ev->tick = tick;
    strncpy(ev->pid, pid, MAX_PID_LEN - 1);
    ev->pid[MAX_PID_LEN - 1] = '\0';
    ev->from = from;
    ev->to = to;
    strncpy(ev->reason, reason, sizeof(ev->reason) - 1);
    ev->reason[sizeof(ev->reason) - 1] = '\0';
    return true;
}

/* Tie-breaker: earliest entry into READY, then queue sequence, then PID. */
static int cmp_ready_order(const PCB *a, const PCB *b) {
    if (a->ready_enter_time != b->ready_enter_time) {
        return (a->ready_enter_time < b->ready_enter_time) ? -1 : 1;
    }
    if (a->ready_seq != b->ready_seq) {
        return (a->ready_seq < b->ready_seq) ? -1 : 1;
    }
    return strcmp(a->pid, b->pid);
}

/* Returns < 0 if candidate `a` should be preferred over `b`. */
static int cmp_policy(SchedPolicy policy, const PCB *a, const PCB *b) {
    switch (policy) {
        case SCHED_FCFS:
        case SCHED_RR:
            return cmp_ready_order(a, b);
        case SCHED_SJF:
        case SCHED_SRTF:
            if (a->remaining != b->remaining) {
                return (a->remaining < b->remaining) ? -1 : 1;
            }
            return cmp_ready_order(a, b);
        case SCHED_PRIORITY:
            if (a->curr_priority != b->curr_priority) {
                return (a->curr_priority < b->curr_priority) ? -1 : 1;
            }
            return cmp_ready_order(a, b);
        default:
            return cmp_ready_order(a, b);
    }
}

static int pick_next_ready(SchedPolicy policy, const PCB *procs, int n) {
    int best = -1;
    for (int i = 0; i < n; i++) {
        if (procs[i].state != STATE_READY) {
            continue;
        }
        if (best < 0 || cmp_policy(policy, &procs[i], &procs[best]) < 0) {
            best = i;
        }
    }
    return best;
}

void sched_free_result(SchedResult *res) {
    if (!res) {
        return;
    }
    free(res->procs);
    free(res->gantt);
    free(res->traces);
    memset(res, 0, sizeof(*res));
}

bool sched_run(const Workload *wl, const SchedConfig *cfg, SchedResult *res) {
    memset(res, 0, sizeof(*res));
    res->policy = cfg->policy;
    res->num_procs = wl->count;

    res->procs = (PCB *)calloc((size_t)wl->count, sizeof(PCB));
    if (!res->procs) {
        die_msg("error: out of memory");
        return false;
    }

    for (int i = 0; i < wl->count; i++) {
        res->procs[i] = wl->procs[i];
        res->procs[i].bursts = NULL; /* burst lengths are read from wl->procs[i].bursts */
        res->procs[i].curr_priority = wl->procs[i].orig_priority;
        res->procs[i].burst_idx = 0;
        res->procs[i].remaining = wl->procs[i].bursts[0];
        res->procs[i].state = STATE_NEW;
        res->procs[i].first_dispatch = -1;
        res->procs[i].completion = 0;
        res->procs[i].waiting = 0;
        res->procs[i].ready_enter_time = 0;
        res->procs[i].ready_seq = 0;
        res->procs[i].ready_age_ticks = 0;
        res->procs[i].io_done_tick = 0;
    }

    PCB *procs = res->procs;
    int n = res->num_procs;
    int terminated = 0;
    int running = -1;
    int last_dispatched = -1;
    int quantum_used = 0;
    int cs_remaining = 0;
    int cs_target = -1;
    long long next_seq = 0;
    int t = 0;

    while (terminated < n) {
        /* 1. Move arrivals and completed I/O to READY in PID order. */
        for (int i = 0; i < n; i++) {
            if (procs[i].state == STATE_NEW && procs[i].arrival == t) {
                procs[i].state = STATE_READY;
                procs[i].ready_enter_time = t;
                procs[i].ready_seq = next_seq++;
                procs[i].ready_age_ticks = 0;
                procs[i].burst_idx = 0;
                procs[i].remaining = wl->procs[i].bursts[0];
                if (!append_trace(res, cfg->trace, t, procs[i].pid,
                                  STATE_NEW, STATE_READY, "arrival")) {
                    sched_free_result(res);
                    return false;
                }
            } else if (procs[i].state == STATE_WAITING && procs[i].io_done_tick == t) {
                procs[i].state = STATE_READY;
                procs[i].ready_enter_time = t;
                procs[i].ready_seq = next_seq++;
                procs[i].ready_age_ticks = 0;
                procs[i].burst_idx++;
                procs[i].remaining = wl->procs[i].bursts[procs[i].burst_idx];
                if (!append_trace(res, cfg->trace, t, procs[i].pid,
                                  STATE_WAITING, STATE_READY, "io_complete")) {
                    sched_free_result(res);
                    return false;
                }
            }
        }

        /* 2. Handle burst completion, quantum expiry, or preemption. */
        if (running >= 0) {
            if (procs[running].remaining == 0) {
                procs[running].curr_priority = procs[running].orig_priority;
                if (procs[running].burst_idx + 1 < procs[running].num_bursts) {
                    procs[running].burst_idx++;
                    int io_len = wl->procs[running].bursts[procs[running].burst_idx];
                    procs[running].remaining = io_len;
                    procs[running].io_done_tick = t + io_len;
                    procs[running].state = STATE_WAITING;
                    if (!append_trace(res, cfg->trace, t, procs[running].pid,
                                      STATE_RUNNING, STATE_WAITING, "io_start")) {
                        sched_free_result(res);
                        return false;
                    }
                } else {
                    procs[running].state = STATE_TERMINATED;
                    procs[running].completion = t;
                    terminated++;
                    if (!append_trace(res, cfg->trace, t, procs[running].pid,
                                      STATE_RUNNING, STATE_TERMINATED, "exit")) {
                        sched_free_result(res);
                        return false;
                    }
                }
                running = -1;
                quantum_used = 0;
            } else if (cfg->policy == SCHED_RR && quantum_used >= cfg->quantum) {
                procs[running].state = STATE_READY;
                procs[running].ready_enter_time = t;
                procs[running].ready_seq = next_seq++;
                procs[running].ready_age_ticks = 0;
                if (!append_trace(res, cfg->trace, t, procs[running].pid,
                                  STATE_RUNNING, STATE_READY, "quantum_expired")) {
                    sched_free_result(res);
                    return false;
                }
                running = -1;
                quantum_used = 0;
            } else if (cfg->policy == SCHED_SRTF || cfg->policy == SCHED_PRIORITY) {
                int best = pick_next_ready(cfg->policy, procs, n);
                bool preempt = false;
                if (best >= 0) {
                    if (cfg->policy == SCHED_SRTF &&
                        procs[best].remaining < procs[running].remaining) {
                        preempt = true;
                    } else if (cfg->policy == SCHED_PRIORITY &&
                               procs[best].curr_priority < procs[running].curr_priority) {
                        preempt = true;
                    }
                }
                if (preempt) {
                    procs[running].state = STATE_READY;
                    procs[running].ready_enter_time = t;
                    procs[running].ready_seq = next_seq++;
                    procs[running].ready_age_ticks = 0;
                    if (!append_trace(res, cfg->trace, t, procs[running].pid,
                                      STATE_RUNNING, STATE_READY, "preempted")) {
                        sched_free_result(res);
                        return false;
                    }
                    running = -1;
                    quantum_used = 0;
                }
            }
        }

        if (terminated == n) {
            break;
        }

        /* 3. Complete pending context switch or dispatch if CPU is free. */
        if (cs_remaining == 0 && cs_target >= 0) {
            running = cs_target;
            cs_target = -1;
            procs[running].state = STATE_RUNNING;
            procs[running].ready_age_ticks = 0;
            if (procs[running].first_dispatch < 0) {
                procs[running].first_dispatch = t;
            }
            last_dispatched = running;
            quantum_used = 0;
            if (!append_trace(res, cfg->trace, t, procs[running].pid,
                              STATE_READY, STATE_RUNNING, "dispatch")) {
                sched_free_result(res);
                return false;
            }
        } else if (running < 0 && cs_remaining == 0) {
            int next = pick_next_ready(cfg->policy, procs, n);
            if (next >= 0) {
                bool is_switch = (last_dispatched >= 0 && last_dispatched != next);
                if (is_switch) {
                    res->context_switches++;
                }
                if (is_switch && cfg->cs_cost > 0) {
                    cs_remaining = cfg->cs_cost;
                    cs_target = next;
                } else {
                    running = next;
                    procs[running].state = STATE_RUNNING;
                    procs[running].ready_age_ticks = 0;
                    if (procs[running].first_dispatch < 0) {
                        procs[running].first_dispatch = t;
                    }
                    last_dispatched = running;
                    quantum_used = 0;
                    if (!append_trace(res, cfg->trace, t, procs[running].pid,
                                      STATE_READY, STATE_RUNNING, "dispatch")) {
                        sched_free_result(res);
                        return false;
                    }
                }
            }
        }

        /* 4. Advance clock by one tick [t, t + 1). */
        if (cs_remaining > 0) {
            if (!append_gantt(res, "CS", t, t + 1)) {
                sched_free_result(res);
                return false;
            }
            cs_remaining--;
        } else if (running >= 0) {
            if (!append_gantt(res, procs[running].pid, t, t + 1)) {
                sched_free_result(res);
                return false;
            }
            procs[running].remaining--;
            quantum_used++;
            res->busy_time++;
        } else {
            if (!append_gantt(res, "IDLE", t, t + 1)) {
                sched_free_result(res);
                return false;
            }
        }

        /* 5. Account READY waiting time and apply aging for priority scheduling. */
        for (int i = 0; i < n; i++) {
            if (procs[i].state == STATE_READY) {
                procs[i].waiting++;
                if (cfg->policy == SCHED_PRIORITY && cfg->aging_interval > 0) {
                    procs[i].ready_age_ticks++;
                    if (procs[i].ready_age_ticks >= cfg->aging_interval) {
                        procs[i].ready_age_ticks = 0;
                        if (procs[i].curr_priority > 0) {
                            procs[i].curr_priority--;
                        }
                    }
                }
            }
        }

        t++;
    }

    res->total_time = t;

    double sum_turnaround = 0.0;
    double sum_waiting = 0.0;
    double sum_response = 0.0;
    for (int i = 0; i < n; i++) {
        int turnaround = procs[i].completion - procs[i].arrival;
        int response = procs[i].first_dispatch - procs[i].arrival;
        sum_turnaround += turnaround;
        sum_waiting += procs[i].waiting;
        sum_response += response;
    }
    res->avg_turnaround = sum_turnaround / n;
    res->avg_waiting = sum_waiting / n;
    res->avg_response = sum_response / n;
    res->utilization = (res->total_time > 0)
                           ? (100.0 * (double)res->busy_time / (double)res->total_time)
                           : 0.0;
    res->throughput = (res->total_time > 0)
                          ? (100.0 * (double)n / (double)res->total_time)
                          : 0.0;

    return true;
}
