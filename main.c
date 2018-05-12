#include <stdio.h>
#include <stdlib.h>
#include <time.h>    // time()

#ifdef __APPLE__
#include <OpenCL/opencl.h>
#else
#include <CL/cl.h>
#endif

#define MAX_SOURCE_SIZE (0x100000)

#define OPENCL_CHECK(val) check_opencl_call((val), __FILE__, __LINE__)

void check_opencl_call(cl_int val, const char *const file, int const line)
{
    if (val != CL_SUCCESS) {
        printf("OpenCL error at %s:%d\n", file, line);
    }
}

int main(void) {
    // Create the two input vectors
    int i,j;
    const int LIST_SIZE = 134217728;
    int *A = (int*)malloc(sizeof(int)*LIST_SIZE);
    int *B = (int*)malloc(sizeof(int)*LIST_SIZE);
    for(i = 0; i < LIST_SIZE; i++) {
        A[i] = i;
        B[i] = LIST_SIZE - i;
    }

    // Load the kernel source code into the array source_str
    FILE *fp;
    char *source_str;
    size_t source_size;

    fp = fopen("vector_add_kernel.cl", "r");
    if (!fp) {
        fprintf(stderr, "Failed to load kernel.\n");
        exit(1);
    }
    source_str = (char*)malloc(MAX_SOURCE_SIZE);
    source_size = fread( source_str, 1, MAX_SOURCE_SIZE, fp);
    fclose( fp );

    // Get platform and device information
    cl_platform_id* platform_id;
    cl_uint ret_num_platforms;
    cl_device_id* device_id;
    cl_uint ret_num_devices;


    // get all platforms
    cl_int ret = clGetPlatformIDs(0, NULL, &ret_num_platforms);
    OPENCL_CHECK(ret);
    platform_id = (cl_platform_id*) malloc(sizeof(cl_platform_id) * ret_num_platforms);//allocates a block om hip memory of platformCount size
    ret = clGetPlatformIDs(ret_num_platforms, platform_id, NULL);//put a list of OpenCL platforms in platforms
    OPENCL_CHECK(ret);

    for (i = 0; i < ret_num_platforms; i++) {

      clock_t start, end;
      double cpu_time_used;
      


      // get all devices
      ret = clGetDeviceIDs(platform_id[i], CL_DEVICE_TYPE_ALL, 0, NULL, &ret_num_devices);
      OPENCL_CHECK(ret);
      device_id = (cl_device_id*) malloc(sizeof(cl_device_id) * ret_num_devices);
      ret = clGetDeviceIDs(platform_id[i], CL_DEVICE_TYPE_ALL, ret_num_devices, device_id, &ret_num_devices);//put A list of OpenCL devices in devices
      OPENCL_CHECK(ret);

      for (j = 0; j < ret_num_devices; j++) {
      start = clock();
          
      // Create an OpenCL context
      cl_context context = clCreateContext( NULL, ret_num_devices, device_id, NULL, NULL, &ret);
      OPENCL_CHECK(ret);
      




      // Create a command queue
      cl_command_queue command_queue = clCreateCommandQueue(context, device_id[j], 0, &ret);
      OPENCL_CHECK(ret);

      // Create memory buffers on the device for each vector
      cl_mem a_mem_obj = clCreateBuffer(context, CL_MEM_READ_ONLY,
              LIST_SIZE * sizeof(int), NULL, &ret);
      OPENCL_CHECK(ret);
      cl_mem b_mem_obj = clCreateBuffer(context, CL_MEM_READ_ONLY,
              LIST_SIZE * sizeof(int), NULL, &ret);
      OPENCL_CHECK(ret);
      cl_mem c_mem_obj = clCreateBuffer(context, CL_MEM_WRITE_ONLY,
              LIST_SIZE * sizeof(int), NULL, &ret);
      OPENCL_CHECK(ret);

      // Copy the lists A and B to their respective memory buffers
      ret = clEnqueueWriteBuffer(command_queue, a_mem_obj, CL_TRUE, 0,
              LIST_SIZE * sizeof(int), A, 0, NULL, NULL);
      OPENCL_CHECK(ret);
      ret = clEnqueueWriteBuffer(command_queue, b_mem_obj, CL_TRUE, 0,
              LIST_SIZE * sizeof(int), B, 0, NULL, NULL);
      OPENCL_CHECK(ret);

      // Create a program from the kernel source
      cl_program program = clCreateProgramWithSource(context, 1,
              (const char **)&source_str, (const size_t *)&source_size, &ret);
      OPENCL_CHECK(ret);

      // Build the program
      ret = clBuildProgram(program, 1, device_id, NULL, NULL, NULL);
      OPENCL_CHECK(ret);

      // Create the OpenCL kernel
      cl_kernel kernel = clCreateKernel(program, "vector_add", &ret);
      OPENCL_CHECK(ret);

      // Set the arguments of the kernel
      ret = clSetKernelArg(kernel, 0, sizeof(cl_mem), (void *)&a_mem_obj);
      OPENCL_CHECK(ret);
      ret = clSetKernelArg(kernel, 1, sizeof(cl_mem), (void *)&b_mem_obj);
      OPENCL_CHECK(ret);
      ret = clSetKernelArg(kernel, 2, sizeof(cl_mem), (void *)&c_mem_obj);
      OPENCL_CHECK(ret);

      // Execute the OpenCL kernel on the list
      size_t global_item_size = LIST_SIZE; // Process the entire lists
      size_t local_item_size = 64; // Process in groups of 64
      ret = clEnqueueNDRangeKernel(command_queue, kernel, 1, NULL,
              &global_item_size, &local_item_size, 0, NULL, NULL);
      OPENCL_CHECK(ret);

      // Read the memory buffer C on the device to the local variable C
      int *C = (int*)malloc(sizeof(int)*LIST_SIZE);
      ret = clEnqueueReadBuffer(command_queue, c_mem_obj, CL_TRUE, 0,
              LIST_SIZE * sizeof(int), C, 0, NULL, NULL);
      OPENCL_CHECK(ret);

      end = clock();
      cpu_time_used = ((double) (end - start)) / CLOCKS_PER_SEC;
      printf("%.10f\n", cpu_time_used);

      // Clean up
      ret = clFlush(command_queue);
      OPENCL_CHECK(ret);
      ret = clFinish(command_queue);
      OPENCL_CHECK(ret);
      ret = clReleaseKernel(kernel);
      OPENCL_CHECK(ret);
      ret = clReleaseProgram(program);
      OPENCL_CHECK(ret);
      ret = clReleaseMemObject(a_mem_obj);
      OPENCL_CHECK(ret);
      ret = clReleaseMemObject(b_mem_obj);
      OPENCL_CHECK(ret);
      ret = clReleaseMemObject(c_mem_obj);
      OPENCL_CHECK(ret);
      ret = clReleaseCommandQueue(command_queue);
      OPENCL_CHECK(ret);
      ret = clReleaseContext(context);
      OPENCL_CHECK(ret);


      
      free(C);
    }
    free(device_id);
  }
  free(platform_id);
  free(A);
  free(B);

  return 0;
}
