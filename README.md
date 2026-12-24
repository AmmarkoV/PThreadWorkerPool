# PThreadWorkerPool

A header-only thread pool library for C that makes managing parallel workloads straightforward. Copy [pthreadWorkerPool.h](https://github.com/AmmarkoV/PThreadWorkerPool/blob/main/pthreadWorkerPool.h) into your project, include it, and link with pthreads — no build system integration required.

An [example](https://github.com/AmmarkoV/PThreadWorkerPool/blob/main/example.c) is included to show typical usage.

## Building

```
sudo apt-get install build-essential libpthread-stubs0-dev
git clone https://github.com/AmmarkoV/PThreadWorkerPool
cd PThreadWorkerPool
make
```

## Running the example

```
make test
```

Or directly:

```
./example --threads 8 --iterations 64
```

Available flags:

| Flag | Description |
|---|---|
| `--threads N` | Number of worker threads (default: 8) |
| `--iterations N` | Number of work iterations (default: 128) |
| `--rt` | Attempt to elevate process priority |
| `--async` | Use the Prepare / Kick / WaitForKicked pattern (see [Doing other work while the workers run](#doing-other-work-while-the-workers-run)) |

The thread count can also be set via the `OMP_NUM_THREADS` environment variable, which the library reads automatically if set.

## Usage

The library is built around three concepts: creating a pool, dispatching work each iteration, and destroying the pool when done.

### 1. Define a per-thread context

```c
struct workerThreadContext {
    double input;
    double output;
};
```

### 2. Write the worker function

Each thread runs this function in a loop. The library handles synchronization — your code just does the work between `threadpoolWorkerLoopCondition` and `threadpoolWorkerLoopEnd`.

```c
void *workerThread(void *arg)
{
    struct threadContext *ptr = (struct threadContext *) arg;
    struct workerThreadContext *ctx = &((struct workerThreadContext *) ptr->argumentToPass)[ptr->threadID];

    threadpoolWorkerInitialWait(ptr);

    while (threadpoolWorkerLoopCondition(ptr))
    {
        // Do work using ctx->input, write results to ctx->output
        ctx->output = ctx->input * 2.0;

        threadpoolWorkerLoopEnd(ptr);
    }

    // The pool is being destroyed, release any per-thread resources here
    return 0;
}
```

### 3. Create the pool, dispatch work, collect results

```c
struct workerPool pool = {0};
struct workerThreadContext *context = calloc(numThreads, sizeof(*context));

if (!threadpoolCreate(&pool, numThreads, workerThread, context))
{
    fprintf(stderr, "Could not create the thread pool\n");
    threadpoolDestroy(&pool); // Stops any threads that did start
    free(context);
    return 1;
}

for (int iter = 0; iter < numIterations; iter++)
{
    threadpoolMainThreadPrepareWorkForWorkers(&pool);

    // Set inputs for each thread
    for (int i = 0; i < numThreads; i++)
        context[i].input = (double) i;

    // Start workers and wait for all to finish
    threadpoolMainThreadWaitForWorkersToFinish(&pool);

    // Read results
    for (int i = 0; i < numThreads; i++)
        printf("Thread %d result: %f\n", i, context[i].output);
}

threadpoolDestroy(&pool);
free(context);
```

To abort instead of hanging if threads get stuck, use the timeout variant:

```c
threadpoolMainThreadWaitForWorkersToFinishTimeoutSeconds(&pool, 10);
```

### Doing other work while the workers run

`threadpoolMainThreadWaitForWorkersToFinish` starts the workers and blocks until they are done. To keep the main thread busy in the meantime, split it into its two halves:

```c
threadpoolMainThreadPrepareWorkForWorkers(&pool);
// Set inputs for each thread

threadpoolMainThreadKickWorkers(&pool); // Start workers, returns immediately

// Do unrelated work here, but don't touch the workers' inputs or outputs yet

threadpoolMainThreadWaitForKickedWorkersToFinishTimeoutSeconds(&pool, 10); // 0 = wait forever
// Read results
```

After a Kick use the `WaitForKicked` function, not `threadpoolMainThreadWaitForWorkersToFinish`, which would try to start the workers again.

## Utility functions

The header also provides several optional thread/process tuning helpers:

| Function | Description |
|---|---|
| `stick_this_thread_to_core(id)` | Pin calling thread to a CPU core (wraps around if `id` exceeds core count) |
| `set_realtime_thread_priority()` | Set calling thread to `SCHED_FIFO` max priority |
| `set_process_nice(value)` | Set process nice value (absolute, not an increment) |
| `elevate_nice_priority(value)` | Adjust process nice value via `setpriority()` (requires privileges for negative values) |
| `get_omp_num_threads_from_env()` | Read `OMP_NUM_THREADS` environment variable |
| `GetTickCountMicrosecondsT()` | Monotonic microsecond timestamp |
| `nanoSleepT(ns)` | Sleep for a given number of nanoseconds |

## Compilation

```
gcc -O3 -D_GNU_SOURCE yourProject.c -pthread -lm -o yourProject
```

`-D_GNU_SOURCE` is required for CPU affinity (`stick_this_thread_to_core`) and some scheduling calls. The rest of the library works without it.
