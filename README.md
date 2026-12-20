# MiniOS-Sim (CEN 302 · Project 01)

C11 command-line operating system simulator (`./minios`).

## Assigned Variant

- **Extra scheduler:** `lottery` (planned for Final)
- **Extra synchronization problem (B4):** `barber` (Sleeping Barber — implemented at M2)
- **Extra allocator:** `next fit` (planned for Final)
- **Extra page replacement:** `LFU` (planned for Final)

## Milestone Status

- **M1 (Module A — CPU Scheduler):** Complete (`fcfs`, `sjf`, `srtf`, `priority` with aging, `rr`, Gantt chart, per-process & summary metrics, `--trace`, `--csv`, `--compare`, context-switch cost `--cs`).
- **M2 (Modules B & C + Variant):** Complete (`csem_t`, B1 shared counter, B2 producer-consumer with exactly-once check, B3 dining philosophers with 2s deadlock watchdog, B4 Sleeping Barber, `deadlock bank`, `deadlock detect`, `./minios variant`, TSan & ASan clean).
- **Final (Module D, Remaining Variant Items & Capstone):** Planned.

## Build

Requires GCC (C11), `make`, `pthread`, and `libm` (zero warnings under `-std=c11 -Wall -Wextra -pthread`).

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

## Usage

### Module A — CPU Scheduler (`sched`)

```sh
./minios sched -a fcfs --trace tests/sched-io.txt
./minios sched -a fcfs --csv tests/sched-io.txt
./minios sched -a rr -q 2 tests/sched-rr.txt
./minios sched -a srtf tests/sched-preempt.txt
./minios sched -a priority --aging 5 tests/sched-preempt.txt
./minios sched --compare tests/sched-io.txt
```

### Module B — Thread Synchronization (`sync`)

```sh
# B1: Shared counter (safe vs deliberately unsafe)
./minios sync counter --mode safe --threads 4 --iters 100000
./minios sync counter --mode unsafe --threads 4 --iters 100000

# B2: Bounded-buffer producer-consumer using custom csem_t
./minios sync prodcons --producers 2 --consumers 2 --buf 1 --items 25 --verbose

# B3: Dining philosophers (naive watchdog exits 2 on deadlock; ordered & waiter are safe)
./minios sync philo --mode naive --num 5 --meals 3
./minios sync philo --mode ordered --num 5 --meals 5
./minios sync philo --mode waiter --num 5 --meals 5

# B4: Sleeping Barber (assigned variant)
./minios sync barber --chairs 3 --customers 12 --seed 42 --verbose
```

### Module C — Deadlock Avoidance & Detection (`deadlock`)

```sh
# Banker's algorithm (Available, Need, initial safety, request outcomes)
./minios deadlock bank tests/bank-all-outcomes.txt

# Deadlock detection and recovery (fewest held units, tie -> higher PID)
./minios deadlock detect tests/detect-safe.txt
./minios deadlock detect tests/detect-victim.txt
```

### Personal Variant Generator (`variant`)

```sh
./minios variant <STUDENT_NO>
./minios variant <STUDENT_NO> --workload
./minios variant <STUDENT_NO> --refs
```

## Project Layout

```text
Makefile
README.md
src/
  main.c
  common.h / common.c
  variant.h / variant.c
  sched/
    sched.h
    sched_parse.c
    sched_sim.c
    sched_output.c
  sync/
    csem.h / csem.c
    sync.h / sync_main.c
    sync_counter.c
    sync_prodcons.c
    sync_philo.c
    sync_barber.c
  deadlock/
    deadlock.h / deadlock_main.c
    deadlock_bank.c
    deadlock_detect.c
tests/
  run_tests.sh
  sched-*.txt / *.expected.csv
  bank-all-outcomes.txt / bank-all-outcomes.expected.txt
  detect-safe.txt
  detect-victim.txt / detect-victim.expected.txt
```
