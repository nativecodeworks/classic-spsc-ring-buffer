# Classic SPSC Ring Buffer

A lock-free single-producer / single-consumer ring buffer for
`uint64_t` values, written in C11 with `<stdatomic.h>`. No locks, no
CAS loop, no allocation after init. The full capacity is usable:
a queue of capacity N holds N items, not N-1.

## Design

- **Cache-line isolation.** Producer state, consumer state, and config
  each occupy their own 64-byte cache line (`_Alignas(64)`), so the two
  threads never false-share.
- **Shadow indices.** Each side caches the other side's index and only
  re-reads the atomic when the cache says full (producer) or empty
  (consumer). The fast path touches no shared cache line at all.
- **Monotonic counters.** `head` and `tail` only increase; full/empty
  is decided by unsigned subtraction, which stays correct across
  64-bit wraparound. Slot index is `counter & mask`, no modulo.
- **Minimal memory ordering.** Own index: relaxed. Cross-thread index:
  acquire on read, release on publish. Nothing stronger than needed.
- **Overflow-checked init.** Capacity must be a power of two, at least
  2; sizes whose byte count would wrap `size_t` are rejected.

## Usage

```c
#include "classic_spsc.h"

static classic_spsc_t q;  /* static storage keeps 64-byte alignment */

int main(void)
{
    if (!classic_spsc_init(&q, 1024)) {
        return 1;
    }
    /* producer thread */  classic_spsc_push(&q, 42);   /* false if full */
    /* consumer thread */  uint64_t v;
                           classic_spsc_pop(&q, &v);    /* false if empty */
    classic_spsc_destroy(&q);
    return 0;
}
```

Constraints:

- Exactly one producer thread and one consumer thread.
- The queue object must be 64-byte aligned: static storage, stack, or
  `aligned_alloc(64, sizeof(classic_spsc_t))`. Plain `malloc` is not
  enough.
- Capacity is a power of two, at least 2. Call `destroy` before
  re-initializing the same object.

## Correctness

Lock-free code fails in ways that hide, so correctness is tested
harder than performance. The harness in `test_correctness.c` checks:

- **Strict sequence validation.** Producer pushes 0, 1, 2, ...;
  consumer requires exactly previous + 1. Any loss, duplication, or
  reordering aborts the run. Verified at capacities 2, 8, 128, 1024,
  8192, and 65536, 10M items each, 60M items total, zero errors.
- **High contention.** Capacity 2 and 8, both threads flat out, queue
  slamming between full and empty to hammer the shadow-refresh paths.
- **Asymmetric speeds.** Slow-consumer and slow-producer variants force
  interleavings that symmetric runs never hit.
- **Index wraparound.** Counters preset just below `UINT64_MAX` and run
  across the wrap point; full/empty logic stays correct.
- **Edge cases.** `init` rejects NULL, 0, 1, non-powers of two, and
  overflow-sized capacities; full/empty return `false` persistently;
  `destroy(NULL)` and double destroy are safe.
- **ThreadSanitizer.** Full sequence run under `-fsanitize=thread`:
  zero reports.

Verified on Linux x86-64 with GCC, `-std=c11 -Wall -Wextra -pedantic`,
zero warnings.

## Benchmarks

Throughput of an SPSC queue is a property of the machine as much as
the code: core placement, NUMA distance, frequency governor, and
background load move the result more than most design choices. This
repo therefore ships the harness instead of headline numbers.
`test_perf.c` sweeps capacities, warms up, takes the median of timed
rounds, optionally pins both threads, and emits CSV:

```sh
gcc -std=c11 -O2 -pthread test_perf.c classic_spsc.c -o test_perf
./test_perf
```

Run it on quiet bare metal with the governor pinned to `performance`
for numbers worth quoting. Expect small capacities to cost more per
item: they fill and drain constantly, so shadow refreshes (acquire
loads of the other side's index) dominate. Large capacities amortize
refreshes and approach the cache-coherence limit. Use
`perf stat` cache-miss counters to confirm the cache-line isolation
is doing its job; a miss storm usually means the queue object lost
its 64-byte alignment.

The full stress-test methodology, including latency measurement with
`rdtsc`, a mutex-queue baseline, and the pitfalls list, is in
`stress-test-plan.md`.

## Files

- `classic_spsc.h` / `classic_spsc.c`: the queue
- `demo_main.c`: minimal two-thread demo, pushes and pops 1 to 10
- `test_correctness.c`: correctness harness
- `test_perf.c`: throughput harness, CSV output
- `stress-test-plan.md`: how this queue is stress-tested, and why

## License

MIT. See `LICENSE`.

---

A commercial, extended version of this design (generic element types,
batch operations, and full documentation) is available from
[Native Code Works](https://nativecodeworks.gumroad.com/l/beitdo).
