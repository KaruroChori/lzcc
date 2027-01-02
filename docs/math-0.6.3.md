# Upstream 0.6.3 math benchmark

This document records the comparison between the legacy pre-0.6.3 math runtime and the upstream 0.6.3 math
implementation on the two primary native targets: x86-64 Linux and arm64 Linux.

## Method

- Compiler: standalone `ftl-lzcc` built from the same source tree, with the two math runtime variants selected by
  `order.txt` (0.6.3) / `order-legacy-math.txt` (legacy).
- Benchmark: `math_bench.cpp`, 44 functions (23 double, 21 float). Each result is the median of 3 runs of
  1,000,000 calls over a fixed 4096-value input grid. `nice -n 10` was used on the arm device.
- x86-64 host: `xenos`, Intel Xeon Gold 6252 (48 logical CPUs), 432 GiB RAM, Linux x86-64.
- arm64 host: `anbernic-rg-ds`, 4-core aarch64 Rockchip, 2.9 GiB RAM, Debian GCC 14.2. The benchmark binaries
  were cross-compiled on `xenos` and run single-threaded on the device.
- Checksums: 42 of 44 functions produced identical accumulated checksums between legacy and 0.6.3 math on both
  architectures. `D tanh` and `D hypot` differed; this is consistent with changed rounding/precision and still
  needs a dedicated ULP comparison.

## Summary

| Architecture | Geomean all | Double | Float |
|---|---:|---:|---:|
| x86-64 | **1.34x** | 1.46x | 1.22x |
| arm64 | **1.22x** | 1.23x | 1.21x |

The 0.6.3 implementation is a clear overall win, matching upstream's ~1.3x claim on x86-64 and still giving a
solid ~1.22x on the low-power arm64 device. The gain is not uniform; the main regressions observed are listed
below.

### Regressions / flat cases (0.6.3 slower or ~equal)

| Function | x86-64 | arm64 | Notes |
|---|---:|---:|---|
| `asinh` (D) | 0.93x | 1.05x | slower on x86-64 |
| `exp` (D) | 0.96x | 1.00x | slight x86-64 regression |
| `exp2` (D) | 0.99x | **0.82x** | notable arm64 regression |
| `log` (D) | 1.10x | 0.95x | slight arm64 regression |
| `hypot` (D) | 1.36x | 0.98x | checksum differs |
| `pow` (D) | 1.16x | 0.99x | ~flat on arm64 |
| `asinf` (F) | 0.83x | 1.36x | slower on x86-64 |
| `acosf` (F) | 0.90x | 1.38x | slower on x86-64 |
| `exp2f` (F) | **0.84x** | **0.84x** | slower on both |
| `logf` (F) | 1.18x | 0.97x | slight arm64 regression |
| `hypotf` (F) | 0.99x | 0.99x | ~flat on both |
| `powf` (F) | 1.00x | 1.04x | ~flat on x86-64 |

## x86-64 results

Times are milliseconds for 1,000,000 calls; speedup = legacy / 0.6.3.

| Function | Legacy | 0.6.3 | Speedup |
|---|---:|---:|---:|
| D sin | 18.51 | 13.67 | 1.35x |
| D cos | 18.73 | 13.82 | 1.36x |
| D tan | 30.07 | 20.66 | 1.46x |
| D asin | 48.25 | 17.10 | 2.82x |
| D acos | 51.16 | 16.35 | 3.13x |
| D atan | 36.76 | 16.49 | 2.23x |
| D atan2 | 33.60 | 22.63 | 1.48x |
| D sinh | 44.97 | 16.87 | 2.67x |
| D cosh | 43.88 | 12.98 | 3.38x |
| D tanh | 37.47 | 23.31 | 1.61x |
| D asinh | 28.36 | 30.50 | 0.93x |
| D acosh | 28.00 | 27.13 | 1.03x |
| D exp | 6.35 | 6.60 | 0.96x |
| D exp2 | 5.54 | 5.57 | 0.99x |
| D expm1 | 15.99 | 13.74 | 1.16x |
| D log | 8.08 | 7.36 | 1.10x |
| D log2 | 8.93 | 7.99 | 1.12x |
| D log10 | 24.33 | 11.65 | 2.09x |
| D log1p | 16.06 | 16.06 | 1.00x |
| D pow | 22.42 | 19.32 | 1.16x |
| D cbrt | 15.43 | 13.22 | 1.17x |
| D hypot | 9.12 | 6.70 | 1.36x |
| D erf | 11.80 | 10.84 | 1.09x |
| F sinf | 14.26 | 9.07 | 1.57x |
| F cosf | 14.04 | 9.36 | 1.50x |
| F tanf | 11.79 | 10.74 | 1.10x |
| F asinf | 7.20 | 8.72 | 0.83x |
| F acosf | 7.31 | 8.16 | 0.90x |
| F atanf | 13.75 | 11.96 | 1.15x |
| F atan2f | 15.62 | 15.64 | 1.00x |
| F sinhf | 15.05 | 8.74 | 1.72x |
| F coshf | 14.74 | 8.77 | 1.68x |
| F tanhf | 15.47 | 12.66 | 1.22x |
| F expf | 8.19 | 6.30 | 1.30x |
| F exp2f | 5.41 | 6.43 | 0.84x |
| F expm1f | 11.38 | 6.81 | 1.67x |
| F logf | 7.67 | 6.48 | 1.18x |
| F log2f | 7.23 | 6.45 | 1.12x |
| F log10f | 9.96 | 7.83 | 1.27x |
| F log1pf | 10.09 | 8.31 | 1.21x |
| F powf | 13.51 | 13.47 | 1.00x |
| F cbrtf | 13.77 | 10.10 | 1.36x |
| F hypotf | 3.98 | 4.01 | 0.99x |
| F erff | 55.77 | 33.62 | 1.66x |

## arm64 results

Times are milliseconds for 1,000,000 calls; speedup = legacy / 0.6.3.

| Function | Legacy | 0.6.3 | Speedup |
|---|---:|---:|---:|
| D sin | 80.80 | 68.70 | 1.18x |
| D cos | 80.63 | 69.06 | 1.17x |
| D tan | 140.10 | 114.15 | 1.23x |
| D asin | 144.77 | 77.91 | 1.86x |
| D acos | 155.69 | 80.75 | 1.93x |
| D atan | 116.03 | 79.85 | 1.45x |
| D atan2 | 113.82 | 95.31 | 1.19x |
| D sinh | 129.32 | 68.04 | 1.90x |
| D cosh | 126.24 | 54.82 | 2.30x |
| D tanh | 125.75 | 103.33 | 1.22x |
| D asinh | 109.97 | 104.94 | 1.05x |
| D acosh | 104.64 | 102.86 | 1.02x |
| D exp | 32.84 | 32.97 | 1.00x |
| D exp2 | 24.57 | 30.12 | 0.82x |
| D expm1 | 65.43 | 64.16 | 1.02x |
| D log | 38.05 | 40.24 | 0.95x |
| D log2 | 46.12 | 42.70 | 1.08x |
| D log10 | 87.71 | 51.46 | 1.70x |
| D log1p | 69.83 | 68.14 | 1.02x |
| D pow | 88.18 | 88.82 | 0.99x |
| D cbrt | 61.29 | 46.49 | 1.32x |
| D hypot | 46.38 | 47.53 | 0.98x |
| D erf | 38.28 | 33.52 | 1.14x |
| F sinf | 36.27 | 30.35 | 1.20x |
| F cosf | 39.66 | 31.16 | 1.27x |
| F tanf | 48.31 | 46.97 | 1.03x |
| F asinf | 41.36 | 30.43 | 1.36x |
| F acosf | 41.35 | 29.99 | 1.38x |
| F atanf | 54.75 | 46.18 | 1.19x |
| F atan2f | 59.63 | 59.04 | 1.01x |
| F sinhf | 53.83 | 31.40 | 1.71x |
| F coshf | 54.31 | 31.21 | 1.74x |
| F tanhf | 64.07 | 63.41 | 1.01x |
| F expf | 30.94 | 23.88 | 1.30x |
| F exp2f | 21.96 | 26.04 | 0.84x |
| F expm1f | 46.52 | 26.83 | 1.73x |
| F logf | 25.37 | 26.22 | 0.97x |
| F log2f | 27.89 | 25.12 | 1.11x |
| F log10f | 39.55 | 29.87 | 1.32x |
| F log1pf | 38.70 | 31.15 | 1.24x |
| F powf | 52.52 | 50.50 | 1.04x |
| F cbrtf | 38.49 | 36.56 | 1.05x |
| F hypotf | 27.98 | 28.13 | 0.99x |
| F erff | 164.29 | 122.21 | 1.34x |

## Other standard-library change in 0.6.3

The Linux DNS resolver (`dns.c`) is included separately and is enabled by default. On the test host, the legacy
runtime returned `getaddrinfo("example.com") == -2`; the 0.6.3 resolver returned an IPv4 address. `localhost`
resolution works in both. No DNS performance benchmark has been run.
