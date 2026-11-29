#include "sched/sched.h"

#include <stdio.h>

const char *sched_policy_name(SchedPolicy policy) {
    switch (policy) {
        case SCHED_FCFS:     return "fcfs";
        case SCHED_SJF:      return "sjf";
        case SCHED_SRTF:     return "srtf";
        case SCHED_PRIORITY: return "priority";
        case SCHED_RR:       return "rr";
        default:             return "unknown";
    }
}

const char *sched_state_name(ProcState state) {
    switch (state) {
        case STATE_NEW:        return "NEW";
        case STATE_READY:      return "READY";
        case STATE_RUNNING:    return "RUNNING";
        case STATE_WAITING:    return "WAITING";
        case STATE_TERMINATED: return "TERMINATED";
        default:               return "UNKNOWN";
    }
}

static void print_gantt(const SchedResult *res) {
    printf("Gantt:\n|");
    for (int i = 0; i < res->num_gantt; i++) {
        printf(" %s %d-%d |", res->gantt[i].label, res->gantt[i].start, res->gantt[i].end);
    }
    printf("\n");
}

static void print_trace(const SchedResult *res) {
    printf("\nTrace:\n");
    for (int i = 0; i < res->num_traces; i++) {
        const TraceEvent *ev = &res->traces[i];
        printf("t=%-4d %-8s %-10s -> %-10s (%s)\n",
               ev->tick,
               ev->pid,
               sched_state_name(ev->from),
               sched_state_name(ev->to),
               ev->reason);
    }
}

void sched_print_full(const SchedResult *res, const SchedConfig *cfg) {
    printf("Policy: %s", sched_policy_name(res->policy));
    if (res->policy == SCHED_RR) {
        printf(" (quantum=%d)", cfg->quantum);
    } else if (res->policy == SCHED_PRIORITY) {
        printf(" (aging=%d)", cfg->aging_interval);
    }
    if (cfg->cs_cost > 0) {
        printf(" (cs=%d)", cfg->cs_cost);
    }
    printf("\n");

    print_gantt(res);

    printf("\nMetrics:\n");
    printf("%-8s %8s %10s %10s %8s %8s\n",
           "PID", "Arrival", "Completion", "Turnaround", "Waiting", "Response");
    for (int i = 0; i < res->num_procs; i++) {
        const PCB *p = &res->procs[i];
        int turnaround = p->completion - p->arrival;
        int response = p->first_dispatch - p->arrival;
        printf("%-8s %8d %10d %10d %8d %8d\n",
               p->pid, p->arrival, p->completion, turnaround, p->waiting, response);
    }

    printf("\nSummary:\n");
    printf("Avg Turnaround   : %.2f\n", res->avg_turnaround);
    printf("Avg Waiting      : %.2f\n", res->avg_waiting);
    printf("Avg Response     : %.2f\n", res->avg_response);
    printf("CPU Utilization  : %.2f%%\n", res->utilization);
    printf("Throughput (/100): %.2f\n", res->throughput);
    printf("Context Switches : %d\n", res->context_switches);

    if (cfg->trace) {
        print_trace(res);
    }
}

void sched_print_csv(const SchedResult *res) {
    printf("pid,arrival,completion,turnaround,waiting,response\n");
    for (int i = 0; i < res->num_procs; i++) {
        const PCB *p = &res->procs[i];
        int turnaround = p->completion - p->arrival;
        int response = p->first_dispatch - p->arrival;
        printf("%s,%d,%d,%d,%d,%d\n",
               p->pid, p->arrival, p->completion, turnaround, p->waiting, response);
    }
}

void sched_print_compare(const SchedResult *results, int count, const SchedConfig *cfg) {
    printf("Comparison (RR quantum=%d, priority aging=%d, cs=%d):\n",
           cfg->quantum, cfg->aging_interval, cfg->cs_cost);
    printf("%-10s %12s %11s %12s %10s %14s %10s\n",
           "Policy", "AvgTurn", "AvgWait", "AvgResp", "CPU Util%", "Thru (/100)", "CtxSw");
    printf("-------------------------------------------------------------------------------------\n");
    for (int i = 0; i < count; i++) {
        const SchedResult *r = &results[i];
        printf("%-10s %12.2f %11.2f %12.2f %9.2f%% %14.2f %10d\n",
               sched_policy_name(r->policy),
               r->avg_turnaround,
               r->avg_waiting,
               r->avg_response,
               r->utilization,
               r->throughput,
               r->context_switches);
    }
}
