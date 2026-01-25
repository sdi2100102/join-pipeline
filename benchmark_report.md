# Benchmark report on two different workstations

## Benchmarks on join pipeline (part 3: Parallel joins)

| Binary | Trials | Median (ms) | Improvement |
|---|---:|---:|---:|
| fast | 5 | 42357 | 75.9% |

| Binary | Trials | Median (ms) | Improvement |
|---|---:|---:|---:|
| fast | 5 | 72420 | 71.4% |

## Benchmarks on join pipeline (part 2: Column store joins)

| Binary | Trials | Median (ms) | Improvement |
|---|---:|---:|---:|
| fast | 5 | 48895 | 72.14% |

| Binary | Trials | Median (ms) | Improvement |
|---|---:|---:|---:|
| fast | 5 | 101510 | 59.86% |

## Benchmarks on join pipeline (part 2: Late materialization)

| Binary | Trials | Median (ms) | Improvement |
|---|---:|---:|---:|
| fast | 5 | 165165 | 5.88% |

| Binary | Trials | Median (ms) | Improvement |
|---|---:|---:|---:|
| fast | 5 | 178839 | 29.28% |

## Benchmarks on join pipeline (part1)

| Binary | Trials | Median (ms) |
|---|---:|---:|
| fast_stl | 1 | 175471 |
| fast_cuckoo | 1 | 178318 |
| fast_robin | 1 | 179614 |
| fast_hopscotch | 1 | 216403 |

| Binary | Trials | Median (ms) |
|---|---:|---:|
| fast_robin | 5 | 252905 |
| fast_cuckoo | 5 | 258018 |
| fast_stl | 5 | 262647 |
| fast_hopscotch | 5 | 284415 |

## Benchmarks on 10 million insertions and finds (64 bit values)

| Binary | Trials | Median (ms) |
|---|---:|---:|
| bench_hopscotch | 10 | 452.500 |
| bench_robin | 10 | 495.000 |
| bench_stl | 10 | 529.000 |
| bench_cuckoo | 10 | 633.500 |

| Binary | Trials | Median (ms) |
|---|---:|---:|
| bench_hopscotch | 10 | 518.500 |
| bench_robin | 10 | 873.500 |
| bench_stl | 10 | 988.500 |
| bench_cuckoo | 10 | 1200.500 |
