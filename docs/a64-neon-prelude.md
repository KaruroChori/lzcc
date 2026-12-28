# AArch64 `arm_neon.h` notes

This branch adds the `float32x4_t` type and the NEON float/vector-mask operations
used by kd3's `KdTreeViewBatchSIMD` backend, lowered through AArch64 vector
builtins and codegen. It compiles and runs kd3 with `neon_available=1` and
passes its result checks (`bad=0`), but it is not ready for merging yet.

## What is still needed

- **Keep vector values in vector registers.** `float32x4_t` still lowers as the
  generic `__ftl_gvec`/`gnu_vector` memory struct. Arguments, returns and local
  assignments therefore go through GPRs and stack copies, which makes the NEON
  path slower than the portable auto-vectorized path (and much slower than GCC).
  The front end/IR needs to represent 16-byte vector values as `Ty::V128` (or
  the AArch64 ABI/register allocator needs to classify these structs as vector
  types) so values stay in `V0`-`V31`.
- **Vector ABI and calling convention.** AArch64 codegen currently rejects
  vector arguments/results with `vector arguments and results are not supported
  on arm64`. Implement the AArch64 AAPCS vector argument/return rules for
  `float32x4_t`/`uint32x4_t` and pass/return them in V registers.
- **Promote 16-byte vector locals.** Enable SROA/mem2reg promotion for 16-byte
  vector locals on AArch64, including converting 16-byte `MemCopy` struct copies
  to `Ty::V128` loads/stores. A first attempt at enabling this exposed an A64
  codegen bug (`FLt` lost its location after vector promotion), so vector SSA
  values and phis need to be checked through the full pipeline.
- **Complete and verify the intrinsic surface.** Only the subset used by kd3 is
  present (`vld1q_f32`/`vst1q_f32`, `vst1q_u32`, `vdupq_n_f32`/`vdupq_n_u32`,
  add/sub/mul/min/max/abs, ordered comparisons, integer mask bitwise ops and
  `vbslq`). Add the remaining float/lane/conversion/FMA intrinsics and check
  NaN/min/max and comparison predicate semantics against GCC/Clang.
- **Keep scalar/int paths working.** Cover the existing `neon.cpp` regression
  test plus differential tests for every added intrinsic.
- **Re-run the ARM device benchmark matrix.** Build with GCC and the branch
  compiler, run kd3 with explicit NEON and portable paths on the RG DS
  (Cortex-A55), and only land once explicit NEON is at least comparable to the
  portable path.
