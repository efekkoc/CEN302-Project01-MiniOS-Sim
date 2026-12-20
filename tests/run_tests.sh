#!/bin/sh
set -u

PASS=0
FAIL=0

check_exact() {
    name="$1"
    expected="$2"
    shift 2
    out=$(./minios "$@" 2>&1)
    status=$?
    exp=$(cat "$expected")
    if [ "$status" -eq 0 ] && [ "$out" = "$exp" ]; then
        printf "PASS  %s\n" "$name"
        PASS=$((PASS + 1))
    else
        printf "FAIL  %s (exit=%d)\n" "$name" "$status"
        printf "  expected:\n%s\n" "$exp"
        printf "  actual:\n%s\n" "$out"
        FAIL=$((FAIL + 1))
    fi
}

check_contains() {
    name="$1"
    needle="$2"
    shift 2
    out=$(./minios "$@" 2>&1)
    status=$?
    if [ "$status" -eq 0 ] && printf "%s\n" "$out" | grep -F -q -- "$needle"; then
        printf "PASS  %s\n" "$name"
        PASS=$((PASS + 1))
    else
        printf "FAIL  %s (exit=%d, missing '%s')\n" "$name" "$status" "$needle"
        FAIL=$((FAIL + 1))
    fi
}

check_error() {
    name="$1"
    shift
    err=$(./minios "$@" 2>&1 >/dev/null)
    status=$?
    lines=$(printf "%s\n" "$err" | wc -l | tr -d ' ')
    if [ "$status" -eq 1 ] && [ -n "$err" ] && [ "$lines" -eq 1 ]; then
        printf "PASS  %s\n" "$name"
        PASS=$((PASS + 1))
    else
        printf "FAIL  %s (exit=%d, stderr_lines=%s, err='%s')\n" "$name" "$status" "$lines" "$err"
        FAIL=$((FAIL + 1))
    fi
}

# Module A: Scheduler
check_exact "sched-io FCFS CSV" tests/sched-io.fcfs.expected.csv sched -a fcfs --csv tests/sched-io.txt
check_exact "sched-io FCFS --cs 1 CSV" tests/sched-io.fcfs-cs1.expected.csv sched -a fcfs --cs 1 --csv tests/sched-io.txt
check_exact "sched-ties SJF CSV" tests/sched-ties.sjf.expected.csv sched -a sjf --csv tests/sched-ties.txt
check_exact "sched-preempt SRTF CSV" tests/sched-preempt.srtf.expected.csv sched -a srtf --csv tests/sched-preempt.txt
check_exact "sched-preempt Priority CSV" tests/sched-preempt.priority.expected.csv sched -a priority --aging 0 --csv tests/sched-preempt.txt
check_exact "sched-rr RR q=2 CSV" tests/sched-rr.q2.expected.csv sched -a rr -q 2 --csv tests/sched-rr.txt
check_exact "sched-io-arrival FCFS CSV" tests/sched-io-arrival.fcfs.expected.csv sched -a fcfs --csv tests/sched-io-arrival.txt

check_contains "sched-io FCFS Gantt" "| P1 0-2 | P2 2-3 | IDLE 3-4 | P1 4-5 |" sched -a fcfs tests/sched-io.txt
check_contains "sched-io FCFS --trace" "WAITING    -> READY      (io_complete)" sched -a fcfs --trace tests/sched-io.txt
check_contains "sched-io --compare" "priority" sched --compare tests/sched-io.txt

# Module B: Synchronization (safe modes — TSan clean)
check_contains "sync counter safe" "VERIFIED" sync counter --mode safe --threads 4 --iters 20000
check_contains "sync prodcons buf=1" "VERIFIED" sync prodcons --producers 2 --consumers 2 --buf 1 --items 25
check_contains "sync philo ordered" "VERIFIED" sync philo --mode ordered --num 5 --meals 3 --seed 7
check_contains "sync philo waiter" "VERIFIED" sync philo --mode waiter --num 5 --meals 3 --seed 7
check_contains "sync barber (B4)" "VERIFIED" sync barber --chairs 2 --customers 10 --seed 42

# Module C: Deadlock
check_exact "deadlock bank all outcomes" tests/bank-all-outcomes.expected.txt deadlock bank tests/bank-all-outcomes.txt
check_contains "deadlock detect NO DEADLOCK" "NO DEADLOCK" deadlock detect tests/detect-safe.txt
check_exact "deadlock detect victim tie-break" tests/detect-victim.expected.txt deadlock detect tests/detect-victim.txt

# Variant generator
check_contains "variant summary" "Variant Index" variant 123456
check_contains "variant workload" "# pid arrival priority bursts" variant 123456 --workload
check_contains "variant refs" " " variant 123456 --refs

# Error handling
check_error "error: missing file" sched -a fcfs
check_error "error: bad policy" sched -a bogus tests/sched-io.txt
check_error "error: unimplemented variant policy" sched -a hrrn tests/sched-io.txt
check_error "error: non-existent file" sched -a fcfs tests/does-not-exist.txt
check_error "error: unimplemented B4 rw" sync rw
check_error "error: unimplemented B4 smokers" sync smokers
check_error "error: invalid variant arg" variant abc

printf "\nSummary: %d passed, %d failed\n" "$PASS" "$FAIL"
[ "$FAIL" -eq 0 ]
