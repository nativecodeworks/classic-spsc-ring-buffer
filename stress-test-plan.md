Classic SPSC Stress-Test Plan

Goal: stress-test this C11 lock-free SPSC ring buffer along two axes:
1. Correctness: no lost, duplicated, or reordered items, no crashes.
   Lock-free code fails in ways that hide.
2. Performance: throughput, latency, CPU cost, against a baseline;
   expose false sharing, cache, and memory-ordering effects.

Hard constraints (the test harness must never violate these):
- Exactly one producer thread and one consumer thread. No MPMC.
- The queue object must be 64-byte aligned.
- Capacity must be a power of two.

Order of work: environment setup, correctness, performance,
data collection, report template, pitfalls.

1. Environment Setup

Build flags (required):
  gcc -std=c11 -O2 -pthread test_spsc.c classic_spsc.c -o spsc_test
- -O2: production optimization. Never benchmark lock-free code at -O0;
  atomic behavior and performance at -O0 say nothing about production.
- -pthread: link the pthread library.
Keep two builds: Debug (-g) for crash hunting, Release (-O2) for
benchmarks. Add a third build with -fsanitize=thread for the
correctness gate below.

Record the environment in the report:
- CPU model, core count, cache line size (usually 64 bytes)
- OS version, compiler version (gcc --version)
- Pin the CPU governor to performance so frequency scaling does not
  pollute the numbers:
    sudo cpupower frequency-set -g performance

Capacities to test: 2, 4, 8, 128, 1024, 8192, 65536 (all powers of two).
Small queues fill and drain constantly, forcing shadow refreshes.
Large queues minimize refreshes and show peak throughput.
Capacity 2 is the smallest legal value and flips full/empty most
often; always include it.

2. Correctness First

A fast queue that is wrong is worthless. Lock-free bugs reproduce at
low rates, so runs must be long, and one clean run proves little.
Repeat.

Test A: strict sequence check (the baseline)
- Producer pushes an increasing uint64_t sequence: 0, 1, 2, 3, ... N
- Consumer verifies every value is exactly previous + 1
- Any gap, duplicate, or reorder is a queue bug: print and abort
- Scale: 1M items for a quick pass, 100M for the long soak

Test B: high contention (queue pinned near full/empty)
- Tiny capacity (2 or 8); producer and consumer both spin flat out
- The queue slams between full and empty, hammering the
  head_shadow / tail_shadow fast paths
- This is the test that finds shadow-logic bugs

Test C: asymmetric speeds
- Slow consumer: pause briefly every few pops; queue rides near full
- Slow producer: pause briefly every few pushes; queue rides near empty
- Forces interleavings that flat-out symmetric runs never hit

Test D: index wraparound
- head/tail are 64-bit counters; they will not wrap in any real run
- Preset head, tail, and both shadows to a few steps below UINT64_MAX
- Run the sequence check across the wrap point and verify the unsigned
  subtraction full/empty tests stay correct after wraparound
- This is the single most valuable property to prove in this design

Test E: edge cases
- init must reject capacity 0, 1, non-powers of two (3, 6), huge values
  (e.g. 2^62, exercising the overflow guard), and NULL
- Push on full keeps returning false; pop on empty keeps returning false
- Alternate partial fills and drains around half full
- destroy(NULL) is safe; double destroy is safe

Test F: ThreadSanitizer
- Build with -fsanitize=thread, run the sequence check
- Zero reports required. TSan and the sequence check are twin gates

Correctness pass criteria:
- No crashes, no segfaults
- No reordering, loss, or duplication
- Items sent == items received
- TSan clean

3. Performance

Metrics:
1. Throughput: items per second. The headline number.
2. Latency: time from push to the matching pop.
3. CPU usage of both threads.

Methodology (so the numbers mean something):
- Warm up one round per configuration; discard it
- At least three timed rounds; report the median, not the best
- Run pinned and unpinned; compare scheduler noise
- Pinning variants: two cores on one socket (recommended), and across
  NUMA nodes (expect a cliff; worth showing in the report).
  pthread_setaffinity_np is Linux-only; fine for a benchmark harness
- Numbers from a VM or shared CPU are smoke tests only. Publishable
  numbers come from quiet bare metal, pinned, governor fixed

Mode 1: saturated throughput (the usual one)
- Large capacity (8192 / 65536) so the queue rarely fills or drains
- Producer pushes nonstop, consumer pops nonstop, fixed item count
  (e.g. 50M); throughput = total_items / elapsed_time

Mode 2: high-contention throughput
- Capacity 8 / 128; queue constantly full or empty, shadows refresh
  constantly. Compare against Mode 1 to price the shadow refresh

Mode 3: latency
- Embed a timestamp in the value: producer stamps before push,
  consumer reads after pop; the delta is transit time
- Use rdtsc, not clock_gettime; the syscall would swamp the signal
- Caveat: TSC may not be synchronized across cores
- Trade-off: a timestamp payload cannot double as a sequence check,
  so latency runs and correctness runs stay separate
- Report min, max, p50, p90, p99

Baseline for reference:
- A plain mutex + condition-variable ring buffer, same capacity, same
  item count. Same capacity and same semantics, or the comparison
  is meaningless. Shows what lock-free actually buys

4. Data to Collect

- Environment: CPU, cores, NUMA, gcc version, flags (C11, -O2),
  governor, pinning, VM or bare metal
- Correctness: per capacity, sent == received, no loss/reorder,
  long-run stability, wraparound result, TSan result
- Throughput table, emitted as CSV straight from the harness:
    capacity,total_items,time_sec,throughput
    8,10000000,1.23,8130081
  Annotate the regime: high contention vs saturated
- Latency: min, max, p50, p90, p99 (if rdtsc latency is run)
- CPU and cache: perf stat ./spsc_test
  Watch cache-misses to confirm the _Alignas(64) line isolation works.
  Abnormally high misses usually mean the queue object was not
  64-byte aligned and false sharing is back
- Observations to call out:
  - How much throughput small queues lose to shadow refreshes
  - Whether perf counters confirm cache-line isolation

5. Harness Layout

1. classic_spsc.h / classic_spsc.c: the library, untouched
2. test_correctness.c: edge cases, sequence check, wraparound,
   asymmetric speeds, long soak
3. test_perf.c: throughput, rdtsc latency, pinning, capacity sweep,
   CSV output

6. Report Outline

Classic SPSC Lock-Free Queue: Stress-Test Report
1. Overview: C11 stdatomic SPSC ring buffer. Constraints: one
   producer, one consumer, 64-byte aligned object, power-of-two size
2. Environment: CPU, OS, gcc, flags, governor, VM or bare metal
3. Correctness: cases and results (loss/reorder/crash/wraparound/TSan)
4. Performance
   4.1 Saturated throughput by capacity (table plus analysis)
   4.2 High-contention throughput (small queues)
   4.3 Latency (rdtsc)
   4.4 perf counters (cache-misses, cycles)
   4.5 Baseline: mutex + condition-variable queue
5. Conclusions: correctness verdict; throughput by capacity; why small
   queues fall off (shadow refresh); production constraints
   Note: publish only bare-metal measured numbers. Leave unmeasured
   cells blank. No estimates, no borrowed figures

7. Pitfalls

1. Never benchmark at -O0; atomic codegen and performance are fiction.
2. The queue object must be 64-byte aligned. Heap-allocate with
   aligned_alloc, never malloc. Get this wrong and perf shows a
   cache-miss storm and throughput falls off a cliff.
3. No multi-producer or multi-consumer testing. The queue does not
   support it; do not test what is not claimed.
4. A few hundred thousand items prove nothing. Correctness needs tens
   of millions to hundreds of millions; races reproduce rarely.
5. rdtsc across cores may skew if TSCs are not synchronized.
6. Background load pollutes benchmarks; use a quiet machine.
   VM numbers are not publishable numbers.
7. Latency runs and sequence-check runs cannot be the same run;
   the payload holds a timestamp or a sequence number, not both.
