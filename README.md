# MiniOS-Sim (CEN 302 · Project 01)

C11 command-line operating system simulator (`./minios`).

## Milestone Status

- **M1 (Module A — CPU Scheduler):** Complete (`fcfs`, `sjf`, `srtf`, `priority` with aging, `rr`, Gantt chart, per-process & summary metrics, `--trace`, `--csv`, `--compare`, context-switch cost `--cs`, and deterministic test suite).
- **M2 (Modules B & C — Synchronization & Deadlocks):** Planned.
- **Final (Module D, Personal Variant & Capstone):** Planned.

## Build

Requires GCC (C11), `make`, `pthread`, and `libm` (tested with zero warnings under `-std=c11 -Wall -Wextra -pthread`).

```sh
make
```

Additional targets:

```sh
make test   # Run deterministic test suite
make asan   # Build with AddressSanitizer + UBSan
make tsan   # Build with ThreadSanitizer
make clean  # Remove build artifacts
```

## Usage (`sched`)

```sh
./minios sched -a <fcfs|sjf|srtf|priority|rr> [options] <workload_file>
./minios sched --compare [options] <workload_file>
```

### Options

- `-a, --algo <policy>`: Scheduling policy (`fcfs`, `sjf`, `srtf`, `priority`, `rr`).
- `-q, --quantum <int>`: Round Robin time quantum (default: `4`).
- `--cs, -c <int>`: Context-switch cost in ticks (default: `0`).
- `--aging <int>`: Aging interval in ticks for preemptive priority (default: `5`; `0` disables aging).
- `--trace`: Print tick-by-tick process state transitions.
- `--csv`: Print only the CSV header (`pid,arrival,completion,turnaround,waiting,response`) and PID-sorted rows.
- `--compare`: Run all five baseline policies on the workload and print a comparison table.

### Examples

```sh
./minios sched -a fcfs --trace tests/sched-io.txt
./minios sched -a fcfs --csv tests/sched-io.txt
./minios sched -a rr -q 2 tests/sched-rr.txt
./minios sched -a srtf tests/sched-preempt.txt
./minios sched -a priority --aging 5 tests/sched-preempt.txt
./minios sched --compare tests/sched-io.txt
```

## Project Layout

```text
Makefile
README.md
src/
  main.c
  common.h / common.c
  sched/
    sched.h
    sched_parse.c
    sched_sim.c
    sched_output.c
tests/
  run_tests.sh
  sched-io.txt
  sched-ties.txt
  sched-preempt.txt
  sched-rr.txt
  sched-io-arrival.txt
  *.expected.csv
```
