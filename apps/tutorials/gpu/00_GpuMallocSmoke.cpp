#include "gpu/GPUWrapper.h"      // wraps CUDA/HIP
#include <cstdio>

int main(int, char**) {
  float* d_array = nullptr;
  // allocate 100 floats on the device, zero them, then free
  gpuMalloc((void**)&d_array, 100 * sizeof(float));
  gpuMemset(d_array, 0, 100 * sizeof(float));
  gpuDeviceSynchronize();
  gpuFree(d_array);
  std::puts("OK");
  return 0;
}
