# Post-Lift Kernel Optimizations (`GNIEA4`)

## Why these live outside the stock lifter pass

During `v0.1.0` bring-up, hot CPU functions in *Teenage Mutant Ninja Turtles 2: Battle Nexus* (GameCube USA · `GNIEA4`) were sped up with clean-room, GPL-3.0-licensed hand-written C fast-path kernels applied directly to the freshly lifted C tree outside the stock [Nimbus Lifter](https://github.com/thebabyhippo303/Nimbus-Lifter) pass, plus `#define NIMBUS_OWN_DRAWS 1` and scope-exit draw lifting in `nimbus_hand_gx.h` (because `GNIEA4` uses `GXBegin` and also emits its own shadow draw strip headers at `0x8029EF88` and `0x802A0008`).

To keep the repository 100% reproducible from a legally dumped USA `GNIEA4` disc — with **zero game code or lifted output stored in Git** — every optimization lives cleanly under [`lift/optimizations/`](../lift/optimizations/) under **GPL-3.0-only** (`SPDX-License-Identifier: GPL-3.0-only`) and is applied automatically by [`build.py`](../build.py) immediately after Nimbus Lifter translates `source/` from your disc.

Running `lift/optimizations/apply.py` on a clean stock Nimbus Lifter lift of `GNIEA4` reproduces the exact optimized source tree used for `v0.1.0` (15,380 files, including updated `SOURCE-SHA256SUMS`).

## What `lift/optimizations/apply.py` applies

### Added GPL-3.0 headers (`source/funcs/`)
- `tmnt2_os.h` — inline fast paths for `OSDisableInterrupts` (`801DF9F4`), `OSRestoreInterrupts` (`801DFA1C`), `OSGetTime` (`801E3644`), their direct-call leaf thunks, and inline `nimbus_ppc_mftb` / MMIO read helpers.
- `tmnt2_loop.h` — whole-pass fast-path kernel for the background reset-button / DVD drive-status polling thread (`func_801D7818`).
- `tmnt2_rest.h` — inline `ppc_fctiw` fast path for finite values fitting `s32`.
- `tmnt2_ps.h` — x86-64 FMA paired-single vector helpers (`TMNT2_PS`, accepting default host MXCSR `0x1F80` as well as flush mode `0x8040` with denormal guards), matrix point transform (`802761C8`), and architecture-independent `TMNT2_GPR_HELPER` macro for the 26 `_savegpr_N` / `_restgpr_N` helpers.

### Modified emitted files (46 files)
- `nimbus_hand_gx.h` — enables `#define NIMBUS_OWN_DRAWS 1` and lifts open draws at `ngx_scope_exit` so shadow strips emitted after a `GXBegin` leave as typed draws rather than dropped raw bytes (eliminating the gather-buffer stop at `0x8029F180`).
- `direct.c` — splits `sagas_dispatch` into a compact hot lookup path and `noinline, cold` fallback helpers.
- `funcs/sagas_dc.h` & `funcs/sagas_dc_thunks.c` — includes `tmnt2_os.h` / `tmnt2_rest.h` and routes the 3 hot OS leaf thunks (`801DF9F4`, `801DFA1C`, `801E3644`).
- `funcs/func_800054F4.c` — guarded `memmove` block-copy fast paths for forward and backward byte-copy loops of 8+ bytes.
- `funcs/func_80104240.c` — small getter wrapper fast path.
- `funcs/func_801D6F44.c`, `func_801D7818.c`, `func_801DF9F4.c`, `func_801DFA1C.c`, `func_801E1260.c`, `func_801E3644.c`, `func_801E3664.c`, `func_801E7500.c` — native OS, reset-button, DVD-status, and poll-loop fast paths preserving exact guest registers, flags, memory, stack frames, MMIO read ordering, and cycle downcount.
- `funcs/func_801F2420.c` — whole-pass single-channel audio reverb kernel (`tmnt2_reverb`) with FMA tie and denormal guards.
- `funcs/func_80257B48.c` — vectorized CRI Sofdec YCbCr 4:2:0 → RGBA8 4×4 texel tile kernel.
- `funcs/func_80222BB8.c`, `func_8022E914.c`, `func_8022ED0C.c` — movie IDCT and averaging/adding block-writer kernels.
- `funcs/func_802761C8.c` — matrix point-transform fast path (`tmnt2_points`).
- `funcs/func_8020B08C.c`..`func_8020B0BC.c` (13) & `funcs/func_8020B0D8.c`..`func_8020B108.c` (13) — combined `_savegpr_N` / `_restgpr_N` register save/restore helpers (`TMNT2_GPR_HELPER`).

### Cross-platform behavior
- Every fast path validates all preconditions (finite/normal inputs, rounding mode, RAM bounds, and denormal underflow guards) before mutating state and falls back cleanly to the unmodified lifted body otherwise.
- Vector SIMD fast paths (`TMNT2_PS`) are compiled on x86-64 builds with FMA (Linux x86-64 and Windows x64). Android arm64 and older x86-64 builds without FMA compile the unmodified lifted fallback for vector loops while still receiving the GPR helper fix, loop/OS/copy/movie-RGBA kernels, and shadow header fix.

## Verification & Microbenchmarks

Timed function-by-function against unmodified lifted code (`clang-20 -O2 -mfma`, interleaved on an idle Ryzen 5825U under real host MXCSR `0x1F80`) and verified for exact register, memory, cycle downcount, exit PC, and MMIO read equivalence:
- **OS, poll loop, copy, & CRI Sofdec RGBA:** 374,525 comparison cases, **0 differences**.
- **Vector & reverb kernels (real host mode `0x1F80` + flush mode `0x8040`):** 120,000 comparison cases (20,000 per function / 359,337 slices, including denormal-boundary stress inputs), **0 differences**; all 6/6 groups verified active in real host mode `0x1F80`; 22/22 deliberately mutated negative tests caught (including real-mode usage and denormal guards).
- **Shadow header (`8029EF88`, `802A0008`):** 2,000/2,000 and 207,200/207,200 strips emitted as typed draws (0 raw bytes, 20,000 random draw programs, 0 mismatches).

| Symbol | Role | Stock lifted | Optimized |
| :--- | :--- | ---: | ---: |
| `func_80257B48` | CRI Sofdec YCbCr → RGBA8 (640×448 frame) | 8.82 ms | **0.40 ms** |
| `func_801D7818` | Reset/DVD poll loop | 94.9 ns/pass | **8.9 ns/pass** |
| `func_800054F4` | Byte-copy loop (64 bytes) | 130.7 ns | **11.7 ns** |
| `func_801D6F44` | Reset-button check wrapper | 66.1 ns | **38.7 ns** |
| `func_801E1260` | `OSGetResetButtonState` | 56.8 ns | **29.5 ns** |
| `func_801E3664` | `__OSGetSystemTime` | 29.4 ns | **12.1 ns** |
| `func_801E7500` | `DVDGetDriveStatus` | 20.8 ns | **14.8 ns** |
| `func_801E3644` | `OSGetTime` | 7.8 ns | **2.9 ns** |
| `func_801DF9F4` / `FA1C` | `OSDisableInterrupts` / `OSRestoreInterrupts` | 4.0 / 4.4 ns | **3.2 / 3.9 ns** |
| `sagas_dispatch` | Indirect call dispatcher | 7.3 ns | **5.4 ns** |
| `func_80104240` | Small getter wrapper | 6.9 ns | **5.5 ns** |
| `nimbus_ppc_fctiw` | Float-to-int helper (inlined) | 7.2 ns | **5.3 ns** |
| `func_801F2420` | Audio reverb (160 samples, real mode `0x1F80`) | 9.55 µs | **4.98 µs** |
| `func_802761C8` | Matrix point transform (real mode `0x1F80`) | 3.15 µs | **0.28 µs** |
| `func_80222BB8` | Movie inverse transform / IDCT (real mode `0x1F80`) | 4.21 µs | **0.56 µs** |
| `func_8022ED0C` | Movie block writer (real mode `0x1F80`) | 2.91 µs | **0.17 µs** |
| `func_8022E914` | Movie averaging block writer (real mode `0x1F80`) | 8.06 µs | **0.18 µs** |
| `8020B08C..B108` (26) | `_savegpr_N` / `_restgpr_N` helpers | 0.22 µs | **0.08 µs** |
