// vector_add_kernel.cl
// Each device receives its own buffers (A,B,C) sized to 'count'.
// 'offset' is passed for completeness; it can be used if you choose
// to share a big buffer and compute C[offset + i] = A[offset + i] + B[offset + i].

__kernel void vector_add(__global const int* A,
                         __global const int* B,
                         __global       int* C,
                         const uint offset)  // not used with per-chunk buffers
{
    const size_t i = get_global_id(0);
    C[i] = A[i] + B[i];
}
