# Flow Ledger: `sekrit-twc/zimg`

## Step 1: Setup & Audit
- Checkout: `/home/offlineartisan/code/rattle-scratchpad/zimg` (branch `rattle-opt` off `upstream/master` at `61d7ab2`)
- License: WTFPL v2 (permissive, root `COPYING`; no per-file headers in target files)
- CLA/DCO/AI policy: None detected in repo
- Overlapping open PRs: `#196` touches `ChangeLog`, `doc/example/hdr_example.cpp`, `src/zimg/api/zimg.{cpp,h}` (no overlap with `src/zimg/colorspace/*`)
- Target files:
  - `src/zimg/colorspace/operation.cpp`
  - `src/zimg/colorspace/operation_impl.h`
  - `src/zimg/colorspace/operation_impl.cpp`
  - `src/zimg/colorspace/x86/operation_impl_x86.h`
  - `src/zimg/colorspace/x86/operation_impl_x86.cpp`
  - `src/zimg/colorspace/x86/operation_impl_avx2.cpp`
  - `test/colorspace/x86/colorspace_avx2_test.cpp`
- Submodules initialized: `graphengine` (`d75930072c16c4165403ddcbf40d901617daea38`), `test/extra/googletest`
- Baseline build/test: running (`./configure --enable-unit-test && make -j2 check`)
- Numerical contract:
  - Rattle kernels: Regime B (0 ULP exact scalar ≡ 8-lane AVX2+FMA parity), `#![total]`, `proved = True`, 0 axioms, 0 `unsafe`, 0 `dsp_core` duplicates.
  - Native C++ backport: Regime C vs `AribB67OperationC` / `AribB67InverseOperationC` and independent `double` reference.

## Step 2: Rattle Proofs (`rattle_opt/`)
- Scaffolded with `scaffold_rattle_opt.py` (`slug=zimg`).
- Crates proved (`#![targets("x86_64-linux")]`, `#![total]`, `proved = True`, 0 axioms, 0 `unsafe`, 0 `dsp_core` duplicates):
  - `//base:zimg_base` (`arib_ln_f32`, `arib_exp2_f32`, `arib_pow_const_f32`, `arib_b67_oetf_f32`, `arib_b67_inv_oetf_f32`, `arib_b67_fwd_batch_base`, `arib_b67_inv_batch_base`; reuses `dsp_core::{add32, sub32, mul32, dot3_fma32, sqrt32_total}`) — `//base:zimg_base_test PASSED in 0.1s`
  - `//opt:zimg_opt` (`arib_ln_f32x8`, `arib_exp2_f32x8`, `arib_pow_const_f32x8`, `arib_b67_oetf_f32x8`, `arib_b67_inv_oetf_f32x8`, `arib_b67_fwd_batch_opt`, `arib_b67_inv_batch_opt`; reuses `dsp_core::{dot3_fma32, dot3_fma_f32x8, load_f32x8, mul32, store_f32x8}`, exact 0-ULP scalar ≡ 8-lane SIMD parity) — `//opt:zimg_opt_test PASSED in 0.0s`
  - `//:zimg_bridge` + `//:libzimg_rattle.so` built cleanly (`774` `%ymm`, `276` `vfmadd`, `0` `ud2` in `arib_b67_fwd_batch_opt` and `arib_b67_inv_batch_opt`)
- `dup_scan.py --min 2 --extra rattle_opt`: **0** duplicates of `dsp_core`.
- Rattle planted-bug check (`B67_NEG_B` -> `B67_B` in `opt/src/lib.rt`): `bazel test //opt:zimg_opt_test` **FAILED TO BUILD** (`expected type known.splat-4.result ≡ replicate 8 b67_neg_b32`), restored -> **PASSED**.
- Direct C++ FFI parity & CPU-0 benchmark (`taskset -c 0`, 21 rounds, 1920x1080 float32 RGB, Rec.2020 display-referred ARIB B67):
  - `FWD 1080p`: `zimg-C` `157.291 ms` | `rattle-base` `198.271 ms` | `rattle-opt` `30.425 ms` (**5.17x** vs C) | `maxULP(base vs opt)=0` | `maxULP(C vs opt)=25` | `maxAbs=1.073e-06` | `SNR=145.96 dB`
  - `INV 1080p`: `zimg-C` `167.035 ms` | `rattle-base` `243.612 ms` | `rattle-opt` `29.231 ms` (**5.71x** vs C) | `maxULP(base vs opt)=0` | `maxULP(C vs opt)=13` | `maxAbs=5.960e-07` | `SNR=138.43 dB`

## Unmodified Upstream Baseline (CPU-0, 25 rounds, `-O2`)
- `b67_fwd_1080p`: NONE `132.518 ms` | AVX2 `138.691 ms` (`0.96x`, scalar fallback) | hash `0xb9ee2c23e494dcdb`
- `b67_inv_1080p`: NONE `124.839 ms` | AVX2 `130.047 ms` (`0.96x`, scalar fallback) | hash `0x1e8860ede96ba49b`
- `b67_fwd_4k`: NONE `714.907 ms` | AVX2 `808.860 ms` (`0.88x`, scalar fallback) | hash `0x14cbd5cf873c5271`
- `b67_inv_4k`: NONE `981.447 ms` | AVX2 `1034.747 ms` (`0.95x`, scalar fallback) | hash `0x7c49237ad13cefe8`
- `b67_fwd_auto`: NONE `258.475 ms` | AUTO `259.285 ms` (`1.00x`, scalar fallback)
- `b67_inv_auto`: NONE `235.030 ms` | AUTO `259.048 ms` (`0.91x`, scalar fallback)
- `b67_fwd_odd` (645x17): NONE `0.217 ms` | hash `0x0e58eae280a88c91`
- `b67_inv_odd` (645x17): NONE `0.162 ms` | hash `0x97afb5b3bf6227e4`

