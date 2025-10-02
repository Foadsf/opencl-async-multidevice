// main.c — Async multi-device vector add without host multithreading (pure C)
// Builds with MSVC as C (no C++ features). Targets OpenCL 3.0 headers.

#define CL_TARGET_OPENCL_VERSION 300

#include <stdio.h>
#include <stdlib.h>
#include <stdint.h>
#include <string.h>

#ifdef _WIN32
#include <windows.h>
#endif

#ifdef __APPLE__
#include <OpenCL/opencl.h>
#else
#include <CL/cl.h>
#endif

#define CHECK(x) do { cl_int _e=(x); if(_e!=CL_SUCCESS){ \
  fprintf(stderr,"OpenCL error %d at %s:%d\n",_e,__FILE__,__LINE__); exit(1);} } while(0)

typedef struct {
    cl_platform_id platform;
    cl_device_id   dev;
    cl_context     ctx;
    cl_command_queue q;
    char           name[128];
    cl_uint        compute_units;
    cl_uint        clock_mhz;
} Dev;

typedef struct {
    cl_event write_evt, kernel_evt, read_evt;
    size_t   offset, count;
    double   ms_total;
} DevWork;

typedef struct {
    cl_context ctx;
    cl_program prog;
} CtxProg;

typedef struct {
    cl_context ctx;
    cl_event   start_evt;
} CtxStart;

/* ---------- helpers ---------- */

static char* read_all(const char* path, size_t* out_sz){
    FILE* f = fopen(path,"rb");
    long n;
    char* buf;
    if(!f){ fprintf(stderr,"Failed to open %s\n", path); exit(1); }
    fseek(f,0,SEEK_END);
    n=ftell(f);
    fseek(f,0,SEEK_SET);
    buf=(char*)malloc((size_t)n+1);
    if(!buf){ fprintf(stderr,"malloc failed\n"); exit(1); }
    (void)fread(buf,1,(size_t)n,f);
    fclose(f);
    buf[n]=0;
    if(out_sz) *out_sz=(size_t)n;
    return buf;
}

static double ns_to_ms(cl_ulong s, cl_ulong e){ return (double)(e - s) / 1e6; }

static size_t round_up(size_t x, size_t a){ return ((x + a - 1) / a) * a; }

static cl_program get_prog_for_ctx(CtxProg* list, size_t n, cl_context ctx){
    size_t i;
    for(i=0;i<n;++i) if(list[i].ctx==ctx) return list[i].prog;
    return (cl_program)0;
}

/* ---------- main ---------- */

int main(int argc, char** argv)
{
    /* parameters */
    const size_t Npow_min = 12;  /* 2^12 */
    const size_t Npow_max = 24;  /* 2^24 */
    const size_t WG_SIZE  = 256;
    const char*  kernel_file = "vector_add_kernel.cl";
    const char*  out_csv     = "timings.csv";

    cl_uint numPlatforms = 0;
    cl_platform_id *plats = NULL;
    size_t pidx;
    Dev* devs = NULL;
    size_t numDevs = 0;

    /* enumerate platforms */
    CHECK(clGetPlatformIDs(0, NULL, &numPlatforms));
    if (numPlatforms == 0) { fprintf(stderr,"No OpenCL platforms.\n"); return 1; }
    plats = (cl_platform_id*)malloc(sizeof(cl_platform_id)*numPlatforms);
    CHECK(clGetPlatformIDs(numPlatforms, plats, NULL));

    for (pidx = 0; pidx < numPlatforms; ++pidx){
        cl_platform_id plat = plats[pidx];
        cl_uint ndev = 0;
        cl_int e = clGetDeviceIDs(plat, CL_DEVICE_TYPE_ALL, 0, NULL, &ndev);
        cl_device_id* list;
        cl_context ctx;
        cl_context_properties props[3];
        cl_int err;
        cl_uint i;

        if (e == CL_DEVICE_NOT_FOUND || ndev == 0) continue;
        CHECK(e);

        list = (cl_device_id*)malloc(ndev*sizeof(cl_device_id));
        CHECK(clGetDeviceIDs(plat, CL_DEVICE_TYPE_ALL, ndev, list, NULL));

        props[0] = CL_CONTEXT_PLATFORM;
        props[1] = (cl_context_properties)plat;
        props[2] = 0;
        ctx = clCreateContext(props, ndev, list, NULL, NULL, &err);
        CHECK(err);

        for (i=0;i<ndev;++i){
            Dev d;
            size_t sz=0;
            const cl_queue_properties qprops[3] = {
                CL_QUEUE_PROPERTIES, (cl_queue_properties)CL_QUEUE_PROFILING_ENABLE, 0
            };
            memset(&d,0,sizeof(d));
            d.platform = plat;
            d.dev      = list[i];
            d.ctx      = ctx;

            CHECK(clGetDeviceInfo(d.dev, CL_DEVICE_NAME, sizeof(d.name), d.name, &sz));
            CHECK(clGetDeviceInfo(d.dev, CL_DEVICE_MAX_COMPUTE_UNITS, sizeof(d.compute_units), &d.compute_units, NULL));
            CHECK(clGetDeviceInfo(d.dev, CL_DEVICE_MAX_CLOCK_FREQUENCY, sizeof(d.clock_mhz), &d.clock_mhz, NULL));

            d.q = clCreateCommandQueueWithProperties(d.ctx, d.dev, qprops, &err);
            CHECK(err);

            devs = (Dev*)realloc(devs, (numDevs+1)*sizeof(Dev));
            devs[numDevs++] = d;
        }
        free(list);
        /* keep ctx alive until final cleanup; multiple Dev entries may share it */
    }

    free(plats);

    if (numDevs == 0){ fprintf(stderr,"No OpenCL devices.\n"); return 1; }
    {
        size_t i;
        fprintf(stderr,"Found %zu OpenCL device(s):\n", numDevs);
        for(i=0;i<numDevs;++i)
            fprintf(stderr,"  [%zu] %s (CUs=%u, %u MHz)\n", i, devs[i].name, devs[i].compute_units, devs[i].clock_mhz);
    }

    /* build program once per unique context */
    {
        size_t src_sz=0;
        char* src = read_all(kernel_file, &src_sz);
        CtxProg* cplist = NULL;
        size_t ncps = 0;
        size_t i,j;
        FILE* csv;

        for(i=0;i<numDevs;++i){
            int found = -1;
            for(j=0;j<ncps;++j) if(cplist[j].ctx == devs[i].ctx){ found = (int)j; break; }
            if(found==-1){
                cl_int err;
                cl_program prog = clCreateProgramWithSource(devs[i].ctx, 1, (const char**)&src, &src_sz, &err);
                CHECK(err);
                err = clBuildProgram(prog, 0, NULL, NULL, NULL, NULL);
                if (err != CL_SUCCESS){
                    size_t logsz=0; char* log;
                    clGetProgramBuildInfo(prog, devs[i].dev, CL_PROGRAM_BUILD_LOG, 0, NULL, &logsz);
                    log=(char*)malloc(logsz+1);
                    clGetProgramBuildInfo(prog, devs[i].dev, CL_PROGRAM_BUILD_LOG, logsz, log, NULL);
                    log[logsz]=0; fprintf(stderr,"Build log (%s):\n%s\n", devs[i].name, log); free(log);
                    CHECK(err);
                }
                cplist = (CtxProg*)realloc(cplist,(ncps+1)*sizeof(CtxProg));
                cplist[ncps].ctx  = devs[i].ctx;
                cplist[ncps].prog = prog;
                ++ncps;
            }
        }

        csv = fopen(out_csv,"w");
        if(!csv){ fprintf(stderr,"Cannot open %s for write\n", out_csv); return 1; }

        /* header */
        fprintf(csv,"N,Total_ms");
        for(i=0;i<numDevs;++i) fprintf(csv,",\"%s\"_ms", devs[i].name);
        fprintf(csv,"\n");

        /* host buffers (max size reused) */
        {
            size_t Nmax = ((size_t)1)<<Npow_max;
            int *A = (int*)malloc(sizeof(int)*Nmax);
            int *B = (int*)malloc(sizeof(int)*Nmax);
            int *C = (int*)malloc(sizeof(int)*Nmax);
            size_t ii;

            if(!A||!B||!C){ fprintf(stderr,"Host alloc failed\n"); return 1; }
            srand(0xC0FFEE);
            for(ii=0; ii<Nmax; ++ii){ A[ii]=rand(); B[ii]=rand(); }

            for(ii=Npow_min; ii<=Npow_max; ++ii){
                size_t p = ii;
                size_t N = ((size_t)1)<<p;
                double *weight;
                DevWork* work;
                size_t assigned;
                size_t k;

                weight = (double*)malloc(sizeof(double)*numDevs);
                work   = (DevWork*)calloc(numDevs, sizeof(DevWork));
                assigned = 0;

                /* simple heuristic weights */
                for(k=0;k<numDevs;++k){
                    double w = (double)devs[k].compute_units * (double)(devs[k].clock_mhz ? devs[k].clock_mhz : 1000);
                    weight[k] = w;
                }

                /* sum weights */
                {
                    double sumW = 0.0;
                    for(k=0;k<numDevs;++k) sumW += weight[k];
                    for(k=0;k<numDevs;++k){
                        size_t count;
                        if(k+1<numDevs)
                            count = (size_t)((weight[k]/sumW)*N);
                        else
                            count = N - assigned;
                        count = round_up(count, WG_SIZE);
                        if (assigned + count > N) count = N - assigned;
                        work[k].offset = assigned;
                        work[k].count  = count;
                        assigned += count;
                    }
                }

                /* one user start event per unique context */
                {
                    CtxStart* starts = NULL;
                    size_t nstarts = 0;

                    cl_kernel* kernels = (cl_kernel*)malloc(sizeof(cl_kernel)*numDevs);
                    cl_mem *bufA = (cl_mem*)malloc(sizeof(cl_mem)*numDevs);
                    cl_mem *bufB = (cl_mem*)malloc(sizeof(cl_mem)*numDevs);
                    cl_mem *bufC = (cl_mem*)malloc(sizeof(cl_mem)*numDevs);

                    for(k=0;k<numDevs;++k){
                        cl_event waitlist[2];
                        size_t gsz, lsz;
                        cl_uint off;
                        cl_program prog;
                        cl_int err;

                        if(work[k].count==0){ kernels[k]=NULL; continue; }

                        /* find/create start event for this context */
                        {
                            int found = -1;
                            size_t s;
                            for(s=0; s<nstarts; ++s) if(starts[s].ctx == devs[k].ctx){ found = (int)s; break; }
                            if(found==-1){
                                cl_event start_evt = clCreateUserEvent(devs[k].ctx, &err); CHECK(err);
                                starts = (CtxStart*)realloc(starts,(nstarts+1)*sizeof(CtxStart));
                                starts[nstarts].ctx = devs[k].ctx;
                                starts[nstarts].start_evt = start_evt;
                                ++nstarts;
                            }
                        }

                        /* find its start evt again (for waitlist) */
                        {
                            size_t s;
                            for(s=0; s<nstarts; ++s){
                                if(starts[s].ctx == devs[k].ctx){
                                    waitlist[1] = starts[s].start_evt;
                                    break;
                                }
                            }
                        }

                        /* buffers */
                        bufA[k] = clCreateBuffer(devs[k].ctx, CL_MEM_READ_ONLY,  sizeof(int)*work[k].count, NULL, &err); CHECK(err);
                        bufB[k] = clCreateBuffer(devs[k].ctx, CL_MEM_READ_ONLY,  sizeof(int)*work[k].count, NULL, &err); CHECK(err);
                        bufC[k] = clCreateBuffer(devs[k].ctx, CL_MEM_WRITE_ONLY, sizeof(int)*work[k].count, NULL, &err); CHECK(err);

                        /* program/kernel */
                        prog = get_prog_for_ctx(cplist, ncps, devs[k].ctx);
                        kernels[k] = clCreateKernel(prog, "vector_add", &err); CHECK(err);

                        /* H2D write (non-blocking) */
                        CHECK(clEnqueueWriteBuffer(devs[k].q, bufA[k], CL_FALSE, 0, sizeof(int)*work[k].count,
                                                   A + work[k].offset, 0, NULL, &work[k].write_evt));
                        CHECK(clEnqueueWriteBuffer(devs[k].q, bufB[k], CL_FALSE, 0, sizeof(int)*work[k].count,
                                                   B + work[k].offset, 0, NULL, NULL));

                        /* args */
                        CHECK(clSetKernelArg(kernels[k], 0, sizeof(cl_mem), &bufA[k]));
                        CHECK(clSetKernelArg(kernels[k], 1, sizeof(cl_mem), &bufB[k]));
                        CHECK(clSetKernelArg(kernels[k], 2, sizeof(cl_mem), &bufC[k]));
                        off = (cl_uint)work[k].offset;
                        CHECK(clSetKernelArg(kernels[k], 3, sizeof(cl_uint), &off));

                        gsz = round_up(work[k].count, WG_SIZE);
                        lsz = WG_SIZE;

                        waitlist[0] = work[k].write_evt;
                        CHECK(clEnqueueNDRangeKernel(devs[k].q, kernels[k], 1, NULL, &gsz, &lsz, 2, waitlist, &work[k].kernel_evt));

                        CHECK(clEnqueueReadBuffer(devs[k].q, bufC[k], CL_FALSE, 0, sizeof(int)*work[k].count,
                                                  C + work[k].offset, 1, &work[k].kernel_evt, &work[k].read_evt));
                    }

                    /* fire all start events */
                    {
                        size_t s;
                        for(s=0; s<nstarts; ++s) CHECK(clSetUserEventStatus(starts[s].start_evt, CL_COMPLETE));
                    }

                    /* wait reads & profile total time per device and total wall */
                    {
                        double total_ms = 0.0;
                        size_t d;
                        for(d=0; d<numDevs; ++d){
                            cl_ulong ws,re;
                            if(work[d].count==0) continue;
                            CHECK(clWaitForEvents(1, &work[d].read_evt));
                            CHECK(clGetEventProfilingInfo(work[d].write_evt, CL_PROFILING_COMMAND_START, sizeof(ws), &ws, NULL));
                            CHECK(clGetEventProfilingInfo(work[d].read_evt,  CL_PROFILING_COMMAND_END,   sizeof(re), &re, NULL));
                            work[d].ms_total = ns_to_ms(ws,re);
                            if(work[d].ms_total > total_ms) total_ms = work[d].ms_total;
                        }

                        /* verify */
                        {
                            size_t t;
                            int ok = 1;
                            for(t=0; t<N; ++t){
                                int exp = A[t] + B[t];
                                if(C[t] != exp){ ok = 0; fprintf(stderr,"Mismatch at %zu: %d != %d\n", t, C[t], exp); break; }
                            }
                            if(!ok){ fprintf(stderr,"Verification FAILED for N=%zu\n", N); }
                        }

                        /* CSV line */
                        {
                            size_t d;
                            fprintf(csv,"%zu,%.3f", N, total_ms);
                            for(d=0; d<numDevs; ++d)
                                fprintf(csv,",%.3f", work[d].count ? work[d].ms_total : 0.0);
                            fprintf(csv,"\n");
                            fflush(csv);
                        }
                    }

                    /* cleanup per-iteration resources */
                    {
                        size_t d;
                        for(d=0; d<numDevs; ++d){
                            if(work[d].count==0) continue;
                            clReleaseEvent(work[d].write_evt);
                            clReleaseEvent(work[d].kernel_evt);
                            clReleaseEvent(work[d].read_evt);
                            clReleaseKernel(kernels[d]);
                            clReleaseMemObject(bufA[d]);
                            clReleaseMemObject(bufB[d]);
                            clReleaseMemObject(bufC[d]);
                        }
                        {
                            size_t s;
                            for(s=0; s<nstarts; ++s) clReleaseEvent(starts[s].start_evt);
                        }
                        free(starts);
                        free(kernels); free(bufA); free(bufB); free(bufC);
                    }
                }

                free(work);
                free(weight);

                fprintf(stderr,"N=%zu done.\n", N);
            }

            free(A); free(B); free(C);
        }

        /* global cleanup for programs */
        for(j=0;j<ncps;++j) clReleaseProgram(cplist[j].prog);
        free(cplist);
        free(src);
        fclose(csv);
    }

    /* release queues & contexts (avoid double-releasing shared contexts) */
    {
        size_t i,j;
        for(i=0;i<numDevs;++i) clReleaseCommandQueue(devs[i].q);
        for(i=0;i<numDevs;++i){
            int seen=0;
            for(j=0;j<i;++j) if(devs[j].ctx==devs[i].ctx){ seen=1; break; }
            if(!seen) clReleaseContext(devs[i].ctx);
        }
    }
    free(devs);

    fprintf(stderr,"All done. CSV -> timings.csv\n");
    return 0;
}
