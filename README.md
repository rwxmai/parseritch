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

the dashed line is the [median of the per-slice medians](bench/compare/plot_readme.py) across 3 runs (26.9M msg/s), vs 26.8M msg/s for the whole file.

## what happens to my 40 shares?

### finding the order

the [old AVX2 lookup](bench/legacy/legacy_find_order.hpp) packed refs from 4 scalar loads at 4 triangular probe offsets into a YMM register and ran `vpcmpeqq`. even if i hit on the first slot i'd already asked for the other 3.

now i multiply the ref by `0x9e3779b97f4a7c15` mod 2⁶⁴. the high bits pick an aligned group and the next 7 bits give me the tag (`H2`). with [one control byte per slot](include/itch/simd/group.hpp) i can check 16 tags with one XMM load or 32 with AVX2.

```cpp
const __m128i eq = _mm_cmpeq_epi8(ctrl, _mm_set1_epi8(static_cast<char>(h2)));
return Mask(static_cast<uint32_t>(_mm_movemask_epi8(eq)));
```

`pcmpeqb` sets matching bytes to `0xff` so `pmovmskb` can pack their sign bits into a mask. `std::countr_zero(bits)` gives me the first candidate slot. if its 64-bit ref differs i clear that bit with `bits &= bits - 1` and try the next one.

once i've checked the candidates, any `EMPTY` (`0xff`) in the group ends the probe. otherwise i advance by 1 group, then 2, then 3, wrapping with `group_mask_`. erasing from a group with no empty slot leaves a tombstone (`0x80`) so i can still find refs that probed past it. both markers have bit 7 set, so a movemask on the control bytes alone gives me every slot i can insert into.

the SWAR fallback checks 8 tags per `uint64_t` with `kLsbs = 0x0101010101010101` and `kMsbs = 0x8080808080808080`. for `x = ctrl ^ broadcast(H2)`, `(x - kLsbs) & ~x & kMsbs` flags zero bytes. a borrow can flag an extra candidate, which the ref check catches. a false empty would end the probe early, so that test has to be exact. only `0xff` has both high bits set, hence `ctrl & (ctrl << 1) & kMsbs`.

### finding the level

i've got 60 left. take 40 off the aggregate size at $170 and leave the order count alone.

[each side](include/itch/order_book.hpp) keeps prices, quantities and order counts in separate arrays. bids sort on `price` and asks on `~price`, putting the best price at the back of both.

[the search](include/itch/simd/level_search.hpp) walks backwards 8 unsigned 32-bit keys at a time, loading them with two XMM loads on SSE4.1 or one YMM load on AVX2. `pmaxud` feeds `pcmpeqd` to test `max(key, target) == key`, then `movmskps` takes one bit per dword. SSE2 flips bit 31 on both operands before a signed compare and counts the lanes below the target instead.

say the last 8 keys are `[10, 12, 13, 17, 18, 20, 21, 25]` and i want 20. the mask is `0b11100000` (lane 0 is the low bit). the set bits form a suffix so `lower_bound` is `end - popcount(mask)`, here `end - 3`. all 8 set? keep going.

after 4 chunks (32 levels by default) i switch to a branchless binary search if at least 8 keys remain. for a shorter prefix i load 8 keys from the padded array and AND the mask with `(1u << n) - 1`. `--depth-profile` tells you how far from the BBO your flow lands. `BM_LevelSearchChunks` sweeps `ITCH_LEVEL_LINEAR_CHUNKS`.

when the last order at a level goes, [the shift](include/itch/simd/block_move.hpp) copies the overlapping tail forwards to erase the level. inserts copy it backwards. the 16-byte SSE2 loop passes each vector through an empty asm with a `"+x"` constraint so the compiler doesn't turn it back into a libc `memmove` that can pick a wider copy loop at runtime.

### why prefetch both sides?

the `E` tells me which book, but i only get the side back from the order map. on replay [the parser](include/itch/parser.hpp) walks the length prefixes 16 records ahead. for an `E`, [BookBuilder](include/itch/book_builder.hpp) uses the ref at byte 11 to prefetch the control group and first slot line. the locate at byte 1 lets me prefetch the best key, qty and order count on both sides before i even probe the map. an `A` gives me the side at byte 19 so i only prefetch that side. for a replace (`U`) i prefetch both refs, old at 11 and new at 19.

### decoding the add

[the dispatch table](include/itch/parser.hpp) calls [`decode<M>`](include/itch/messages.hpp) for types the handler consumes. to get the 6-byte timestamp at offset 5, [`load_be48_overread`](include/itch/bytes.hpp) reads bytes 3..10, swaps the 64-bit word and masks off the tracking number in the high 16 bits.

the separate [`BM_AddOrderDecode` benchmark](bench/bm_kernels.cpp) tries [byte shuffles](include/itch/simd/add_order_decode.hpp). the ref spans bytes 11..18 of the 36-byte `A`. even `vpshufb` indexes within 16-byte lanes, so it takes two shuffles to get the ref. the price occupies bytes 32..35. the third 16-byte load reaches byte 47, so these kernels need 48 readable bytes. with only the 36-byte msg available, use the scalar decoder.

`consteval` masks reverse each big-endian field and set bit 7 wherever a chunk contributes nothing. those bytes shuffle to zero so i can OR the partial results into a 32-byte `AddOrderFields`. SSSE3 takes 5 shuffles and 3 ORs. broadcasting each chunk into both lanes lets AVX2 build the two halves in parallel with 3 shuffles and 2 ORs.

### publishing the BBO

if i'm at the best offer, my 40-share fill cuts the BBO size by 40. [BboCache](include/itch/bbo_cache.hpp) marks the sequence odd and issues a release fence before writing the fields with relaxed atomic stores. a release store publishes the next even sequence.

the reader loads the sequence with acquire and rejects odd values. after relaxed loads of the fields it issues an acquire fence and reloads the sequence with relaxed ordering. if it changed, retry.

[`Publisher`](tools/feed_handler_main.cpp) updates the cache before trying to enqueue the event. a full [SPSC ring](include/itch/spsc_ring.hpp) increments the drop counter, so you can miss an event and still read the latest quote.

head and tail sit 128 bytes apart. each side caches the other index until the ring looks full or empty, then reloads it with acquire. `pop_batch` releases head once for the whole batch.

## why 128-bit by default?

the default build uses `-march=x86-64-v2 -mprefer-vector-width=128`. i build `*_avx2` separately with `-march=x86-64-v3`. on some Intel cores the upper 128 bits of the vector units power down between bursts. i'm interested in what it costs to wake them up on the first few msgs, even if the core stays at the same frequency.

[`BM_Burst`](bench/bm_burst.cpp) sends 256 msgs through the parser per burst. compare `head_p99_ns` (first 8) with `rest_p99_ns` (remaining 248) after gaps of 100, 1000 and 10000 µs. the 0 µs run is the control.

```sh
./build/bm_itch --benchmark_filter=BM_Burst
./build/bm_itch_avx2 --benchmark_filter=BM_Burst
```

on Linux with PMU access, `freq_ratio` is cycles / ref-cycles. [`license_check.sh`](tools/license_check.sh) also collects the Intel `core_power` turbo licence and throttle events exposed by `perf list`.
