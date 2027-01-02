# CUDA (experimental)

A second build of the compiler, `lzcc`, compiles CUDA C++, host and device code, for NVIDIA GPUs on x86-64
Linux. It is built as the `x86_64-linux-gnu-cuda` target (see [Build from source](build.md#cuda)).

**CUDA support is experimental. It first shipped in 0.6.0.** It builds many real projects, several times faster than
nvcc ([benchmarks](cuda-benchmarks.md)), but it does not replace nvcc for production use. Some programs can get
wrong results without a message: compare important results with an nvcc build, and
[tell us](https://rysana.com/ftlc/issues) what breaks.

## A first program

Save this as `saxpy.cu`. It computes `y = 2 * x + y` for 256 numbers on the GPU and prints 511:

```cpp
#include <cstdio>
#include <cuda_runtime.h>
__global__ void saxpy(float a, const float* x, float* y) { y[threadIdx.x] += a * x[threadIdx.x]; }
int main() {
    float *x, *y;
    if (cudaMallocManaged(&x, 256 * sizeof(float)) || cudaMallocManaged(&y, 256 * sizeof(float)))
        return puts(cudaGetErrorString(cudaGetLastError())), 1;
    for (int i = 0; i < 256; ++i) x[i] = i, y[i] = 1;
    saxpy<<<1, 256>>>(2, x, y);
    cudaDeviceSynchronize();
    if (cudaError_t e = cudaGetLastError()) return puts(cudaGetErrorString(e)), 1;
    printf("%g\n", y[255]);   // 511
}
```

```sh
x86_64-linux-gnu-cuda-ftl-lzcc -arch=sm_90 saxpy.cu -o saxpy && ./saxpy
```

## Good to know

- **GPUs.** Name the GPU with `-arch`: `sm_100` (B200, the default), `sm_103` (B300), and the
  others from `sm_70` to `sm_121`. It is tested on `sm_90`, `sm_100` and `sm_103`. Without a usable GPU the calls
  return `cudaErrorNoDevice`.
- **The program** is one static executable. It needs NVIDIA's driver, and NVIDIA's toolkit only for cuBLAS, cuFFT,
  cuRAND, cuSOLVER, cuSPARSE and the like, which it takes from `CUDA_HOME`, `CUDA_PATH`, the folder of the `nvcc` in
  `PATH`, `/usr/local/cuda` or `/usr` (`--print-libs` shows which). Thrust and CUB are FTLC's own.
- **Options** are nvcc's. With make: `make NVCC=lzcc CXX=lzcc CC=lzcc`. With CMake:
  `lzcc` forwards nvcc-style options to the CUDA backend; the `cmake` subcommand writes a toolchain file. It compiles the whole program, host code too: start in a new
  build folder, without objects of another compiler.
- **OpenMP** (`-fopenmp`) is provided by the fork's `omp` plugin, for C and C++ on the CPU.
- **For code without CUDA, keep using the normal target.** The CUDA target is a separate build of the compiler whose C++ front end differs: it can refuse some programs that the normal target compiles, and compiles more slowly.
- **The first start** of a program after a build takes longer, since the driver turns the GPU code into machine
  code then.
- **Left out:** shared libraries, fat binaries and LTO, debug information for kernels, exceptions and containers
  that allocate memory inside kernels, kernels that launch kernels, cuFFT callbacks, OpenGL and Vulkan interop.
- **Known limit:** a grid of more than 2^31 threads along x together with a signed `blockIdx.x * blockDim.x`.

The source is in [`src/cuda/`](../src/cuda);
[Build from source](build.md#cuda) has the commands.

NVIDIA and CUDA are trademarks or registered trademarks of NVIDIA Corporation. FTLC and Rysana, Inc. are not affiliated
with NVIDIA; NVIDIA did not make, support or approve FTLC.
