# Target Sheet: `sekrit-twc/zimg`

## Integration & Policy Rules
- **Repository:** `sekrit-twc/zimg` (default/PR base branch: `master`, upstream HEAD `61d7ab2`)
- **License (root):** `COPYING` is WTFPL v2 ("DO WHAT THE FUCK YOU WANT TO PUBLIC LICENSE", permissive).
- **License (target files):** No per-file license headers in `src/zimg/colorspace/{operation.cpp,operation_impl.cpp,operation_impl.h,x86/operation_impl_x86.cpp,x86/operation_impl_x86.h,x86/operation_impl_avx2.cpp}`. Submodule `graphengine` is WTFPL v2.
- **CLA / DCO:** None detected. No `CONTRIBUTING.md`, `AGENTS.md`, or `CLAUDE.md` present in the repo.
- **AI policy:** None present.
- **Copyleft status:** Permissive (WTFPL v2). `rattle-opt` branch may be published on the fork after sanitization.
- **PR template:** None present in `.github/`.
- **CI (`.github/workflows/ci.yml`):** Runs `./.travis-script.sh` on `gcc-12` (`CXXFLAGS="-Wno-maybe-uninitialized -Wno-uninitialized"`) and `clang-16`.
- **Formatter / style:** Tabs for indentation in C++ sources/headers, Allman/K&R-hybrid braces matching surrounding files in `src/zimg/colorspace/`.
- **Compiler & warning flags:** `configure.ac` builds C++17 (`-std=c++17`), `-fvisibility=hidden`, `Makefile.am` uses `-O2 -Wall -Wextra -Wno-unused-parameter -Wno-missing-field-initializers`. `libavx2.la` compiles with `-mavx2 -mf16c -mfma -mtune=haswell`. `--enable-unit-test` adds `-fno-fast-math -ffp-contract=off`.

## Open / Overlapping PRs
- `#196`: `Add use_scene_referred to zimg_graph_builder_params` — modifies `ChangeLog`, `doc/example/hdr_example.cpp`, `src/zimg/api/zimg.cpp`, `src/zimg/api/zimg.h`. **No file overlap** with our target files (`src/zimg/colorspace/*`, `test/colorspace/x86/*`).
- `#244` (LoongArch LSX), `#236` (RISC-V host detection), `#233` (install tests/examples), `#156` (big endian unit tests) — no overlap.

## Target Functions & Shipped Callers
- **Primary target:** `AribB67OperationC::process` (`src/zimg/colorspace/operation_impl.cpp:79-115`)
- **Companion inverse target:** `AribB67InverseOperationC::process` (`src/zimg/colorspace/operation_impl.cpp:117-158`)
- **Shipped callers:**
  - Public API (`src/zimg/api/zimg.cpp`) -> `graphbuilder.cpp:834` (`cpu = CPUClass::AUTO` by default, `allow_approximate_gamma = 0`, `scene_referred = 0`)
  - `ColorspaceConversion::create()` (`src/zimg/colorspace/colorspace.cpp:95`)
  - `get_operation_path()` (`src/zimg/colorspace/colorspace_graph.cpp:149,167,175,181`)
  - `create_linear_to_gamma_operation()` (`src/zimg/colorspace/operation.cpp:77-88`) -> `create_arib_b67_operation()` (`operation_impl.cpp:345-351`)
  - `create_gamma_to_linear_operation()` (`src/zimg/colorspace/operation.cpp:64-75`) -> `create_inverse_arib_b67_operation()` (`operation_impl.cpp:353-359`)
- **Gap in current upstream:** `operation.cpp:72,85` does not pass `CPUClass cpu` to `create_inverse_arib_b67_operation` / `create_arib_b67_operation`, and `x86/operation_impl_x86.cpp` has no AVX2+FMA path for display-referred ARIB STD-B67 HLG (only matrix and approximate-gamma LUTs exist). Because `use_display_referred_b67()` returns `false` when `params.approximate_gamma` is `true`, the new AVX2+FMA path must run unconditionally when `cpu` selects AVX2+FMA (not gated on `approximate_gamma`), while `CPUClass::NONE` remains unchanged for exact reference tests.

## Execution Targets & Backends
- **x86-64 Linux (host):** AMD Ryzen 9 7900X3D (AVX2, FMA, F16C, AVX-512F/DQ/BW/VL), `gcc` / `g++`, `clang++`.
- **Unit test binary:** `test/unit_test` (GoogleTest + `musl-libm` replacements for `zimg_x_{expf,logf,log10f,powf,sin,cos}`). Note: `ColorspaceConversion` defaults to `CPUClass::NONE`, so `colorspace_test.cpp` keeps exact SHA-1 coverage of the scalar C path.
- **FP contraction:** Default release build uses `-O2` (no `-ffast-math`). `--enable-unit-test` passes `-fno-fast-math -ffp-contract=off`. The AVX2+FMA kernels use explicit `_mm256_fmadd_ps` intrinsics.

## Numerical Contract
- **Regime:** `Regime C` (transcendental forward/inverse ARIB STD-B67 HLG over IEEE-754 binary32)
  - Separate Rattle kernels (`rattle_opt/`): `Regime B` (0 ULP exact scalar-to-SIMD parity for our exact Rattle `log`/`pow`/`exp2`/piecewise HLG kernels, `#![total]`, `proved = True`, 0 axioms).
  - Native C++ AVX2+FMA backport: tested against both unmodified `AribB67OperationC` / `AribB67InverseOperationC` (`CPUClass::NONE` with `musl-libm` and glibc `libm`) and an independent IEEE-754 `double` (`f64`) reference.
  - Expected accuracy:
    - `fast_ln_f32`: <= 1 ULP across `[FLT_MIN, FLT_MAX]`
    - `pow(yd, -1/6)` and `pow(ys, 1/5)` (split-f32 exponent): <= 1 ULP across `[FLT_MIN, FLT_MAX]`
    - `arib_b67_oetf` / `arib_b67_inverse_oetf`: high SNR (> 130 dB vs `CPUClass::NONE` and `f64` reference; verify edge cases `0`, `1/12`, `0.5`, `1.0`, negatives, HDR `> 1.0`, `FLT_MIN`, `FLT_MAX`, `+inf`, `NaN`).

## Stack Budget & Verification Coverage
- **Stack budget:** No heap allocations on the hot scanline loop; only register-resident `__m256` temporaries. Check `-fstack-usage` diff on `operation_impl_avx2.cpp`.
- **Native checks:** `make -j2 check`, ASan+UBSan (`CXXFLAGS="-fsanitize=address,undefined -fno-omit-frame-pointer -O1 -g"`), GCC `-Wall -Wextra`, Clang build if available, planted-bug checks (Rattle + native C++), pinned CPU-0 (`taskset -c 0`) interleaved benchmark (>= 20 rounds after warmup).
- **Cross-arch / hardware:** Not tested on ARM/WASM (change is x86 AVX2+FMA guarded by `#ifdef ZIMG_X86` and runtime CPUID dispatch).
