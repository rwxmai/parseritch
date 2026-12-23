# parseritch

C++20 feed handler for Nasdaq TotalView-ITCH 5.0. decodes all 23 msg types and builds full-depth books for every symbol. replay a file or take a live MoldUDP64 feed over UDP (also AF_XDP on Linux).

say i'm offering 100 AAPL at $170 and i get filled on 40. the `E` msg gives you my order ref and the 40 but doesn't actually tell you where i'm offered. so i keep [one map](include/itch/order_map.hpp) for the whole feed and [look up the resting order](include/itch/order_book.hpp) to take 40 off the right level.

## replay

x86-64, CMake 3.20+, GCC 12+ or Clang 16+.

```sh
cmake -B build -DCMAKE_BUILD_TYPE=Release
cmake --build build -j 6
ctest --test-dir build --output-on-failure

./build/itch_synth session.itch --events 5000000
./build/feed_handler --replay session.itch
```

if you're wondering why the synthetic book crosses, the generator moves the mid without matching resting orders.

for real data, gunzip the [Nasdaq file](https://emi.nasdaq.com/ITCH/Nasdaq%20ITCH/01302019.NASDAQ_ITCH50.gz) and pass it to `--replay`.

## how fast?

building books for every symbol took 78.5 ns/msg. prefetching 16 msgs ahead (the default on replay) brought that down to **37.4 ns/msg** or 26.8M msg/s. parsing alone took 7.5 ns/msg.

[median of 3 runs](bench-results/compare_01302019/after/results.txt), x86-64 build, all 368,366,634 msgs from 30 Jan 2019 replayed from memory.

![book-building throughput across the session, 2M msgs per slice with prefetch 16](docs/img/perf_session.png)

## why 128-bit by default?

the default build uses `-march=x86-64-v2 -mprefer-vector-width=128`. i build `*_avx2` separately with `-march=x86-64-v3`. on some Intel cores the upper 128 bits of the vector units power down between bursts. i'm interested in what it costs to wake them up on the first few msgs, even if the core stays at the same frequency.

[`BM_Burst`](bench/bm_burst.cpp) sends 256 msgs through the parser per burst. compare `head_p99_ns` (first 8) with `rest_p99_ns` (remaining 248) after gaps of 100, 1000 and 10000 µs. the 0 µs run is the control.

```sh
./build/bm_itch --benchmark_filter=BM_Burst
./build/bm_itch_avx2 --benchmark_filter=BM_Burst
```

on Linux with PMU access, `freq_ratio` is cycles / ref-cycles. [`license_check.sh`](tools/license_check.sh) also collects the Intel `core_power` turbo licence and throttle events exposed by `perf list`.
