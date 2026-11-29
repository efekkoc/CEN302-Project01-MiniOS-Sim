#ifndef MINIOS_SCHED_H
#define MINIOS_SCHED_H

#include <stdbool.h>
#include <stddef.h>

#define MAX_PID_LEN 32

typedef enum {
    SCHED_FCFS = 0,
    SCHED_SJF,
    SCHED_SRTF,
    SCHED_PRIORITY,
    SCHED_RR,
    SCHED_POLICY_COUNT
} SchedPolicy;

typedef enum {
    STATE_NEW = 0,
    STATE_READY,
    STATE_RUNNING,
    STATE_WAITING,
    STATE_TERMINATED
} ProcState;

typedef struct {
    char pid[MAX_PID_LEN];
    int arrival;
    int orig_priority;
    int curr_priority;
    int *bursts;
    int num_bursts;
    int burst_idx;
    int remaining;
    ProcState state;
    int ready_enter_time;
    long long ready_seq;
    int ready_age_ticks;
    int first_dispatch;
    int completion;
    int waiting;
    int io_done_tick;
} PCB;

typedef struct {
    PCB *procs;
    int count;
} Workload;

typedef struct {
    char label[MAX_PID_LEN];
    int start;
    int end;
} GanttSegment;

typedef struct {
    int tick;
    char pid[MAX_PID_LEN];
    ProcState from;
    ProcState to;
    char reason[48];
} TraceEvent;

typedef struct {
    SchedPolicy policy;
    bool has_policy;
    int quantum;
    int cs_cost;
    int aging_interval;
    bool trace;
    bool csv;
    bool compare;
    const char *input_path;
} SchedConfig;

typedef struct {
    SchedPolicy policy;
    PCB *procs;
    int num_procs;
    GanttSegment *gantt;
    int num_gantt;
    int cap_gantt;
    TraceEvent *traces;
    int num_traces;
    int cap_traces;
    int total_time;
    int busy_time;
    int context_switches;
    double avg_turnaround;
    double avg_waiting;
    double avg_response;
    double utilization;
    double throughput;
} SchedResult;

/* Entry point for the `sched` subcommand. */
int sched_main(int argc, char **argv);

/* Parse workload file. Returns true on success; prints 1-line error to stderr on failure. */
bool sched_load_workload(const char *path, Workload *wl);
void sched_free_workload(Workload *wl);

/* Run simulation for one policy. Returns true on success. */
bool sched_run(const Workload *wl, const SchedConfig *cfg, SchedResult *res);
void sched_free_result(SchedResult *res);

/* Output helpers. */
const char *sched_policy_name(SchedPolicy policy);
const char *sched_state_name(ProcState state);
void sched_print_full(const SchedResult *res, const SchedConfig *cfg);
void sched_print_csv(const SchedResult *res);
void sched_print_compare(const SchedResult *results, int count, const SchedConfig *cfg);

#endif /* MINIOS_SCHED_H */
