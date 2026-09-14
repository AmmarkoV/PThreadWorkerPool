/** @file example.c
 *  @brief  An example using pthreadWorkerPool.h to organize a large number of concurrently working threads without
 *  too many lines of code or difficulty understanding what is happening
 *  https://github.com/AmmarkoV/PThreadWorkerPool
 *  @author Ammar Qammaz (AmmarkoV)
 */

//Can also be compiled using :
//   gcc -O3 example.c -pthread -lm -o example

//After being compiled you can run it e.g. using :
//   ./example --threads 8 --iterations 64
//   ./example --threads 8 --iterations 64 --async   (exercises the Prepare/Kick/WaitForKicked pipeline pattern)

#include <stdlib.h>
#include <stdio.h>
#include <string.h>
#include <math.h>
#include <unistd.h>

//pthreadWorkerPool.h contains everything we need!
#include "pthreadWorkerPool.h"


struct workerThreadContext
{
    //Add thread specific stuff here..
    double computationInput;
    double computationOutput;
};

void *workerThread(void * arg)
{
    //We are a worker thread so we need to retrieve our variables ..
    //---------------------------------------------------------------
    struct threadContext * ptr = (struct threadContext *) arg;
    fprintf(stdout,"Thread-%u: Started..!\n",ptr->threadID);
    struct workerThreadContext * contextArray = (struct workerThreadContext *) ptr->argumentToPass;
    struct workerThreadContext * ctx = &contextArray[ptr->threadID];
    //---------------------------------------------------------------

    if (stick_this_thread_to_core(ptr->threadID)!=0)
       { fprintf(stderr,"We where not able to pin thread %u to a specific core\n",ptr->threadID); }

    threadpoolWorkerInitialWait(ptr);
    unsigned int i;
    double work,workStepTwo;

    while (threadpoolWorkerLoopCondition(ptr))
    {
        work=ctx->computationInput;

        fprintf(stdout,"Thread-%u: Starting to work..!\n",ptr->threadID);
        unsigned long workerStartTime = GetTickCountMicrosecondsT();

        // This is the location where batch processing work will be carried out.
        // Emulate performing some sort of computation.. Do busy-work.
        //--------------------------------------------------------------
        for ( i = 0; i < 40000000; i++ )
        {
            work = (double) (work + i + 42.23);
            work = sqrt(work);
            workStepTwo = sqrt(work + (double) i);
        }
        ctx->computationOutput = workStepTwo + ptr->threadID;
        //--------------------------------------------------------------

        unsigned long workerFinishTime = GetTickCountMicrosecondsT();
        fprintf(stdout,"Thread-%u: Finished our part of work in %lu μsec..!\n",ptr->threadID, workerFinishTime - workerStartTime);
        threadpoolWorkerLoopEnd(ptr);
    }

    return 0;
}


int main(int argc, char *argv[])
{
    //Our worker pool ready and clean
    struct workerPool pool={0};

    if (!set_process_nice(-11))
    { fprintf(stdout,"Failed setting real-time process priority.. \n"); }

    if (!set_realtime_thread_priority())
    { fprintf(stdout,"Failed setting real-time thread priority.. \n"); }

    //Sleep for 1000 nano seconds for no reason
    //other than showing that this call exists..
    nanoSleepT(1000);

    int numberOfIterations = 128;
    int numberOfThreads    = 8;
    int asyncMode          = 0;

    //Attempt to comply with an OMP_NUM_THREADS environment variable if it exists
    int ompThreads = get_omp_num_threads_from_env();
    if (ompThreads!=0)
       {
         numberOfThreads = ompThreads;
         fprintf(stdout,"Number of threads set to %d using OMP_NUM_THREADS environment variable\n",numberOfThreads);
       }

    if (argc>1)
    {
      for (int i=1; i<argc; i++)
      {
        if (strcmp(argv[i],"--threads")==0)
                {
                    if (i+1 >= argc) { fprintf(stderr,"--threads requires an argument\n"); break; }
                    numberOfThreads  = atoi(argv[i+1]);
                    fprintf(stdout,"Number of threads set to %d\n",numberOfThreads);
                } else
        if (strcmp(argv[i],"--iterations")==0)
                {
                    if (i+1 >= argc) { fprintf(stderr,"--iterations requires an argument\n"); break; }
                    numberOfIterations  = atoi(argv[i+1]);
                    fprintf(stdout,"Number of iterations set to %d\n",numberOfIterations);
                } else
        if (strcmp(argv[i],"--rt")==0)
                {
                    elevate_nice_priority(-20);
                } else
        if (strcmp(argv[i],"--async")==0)
                {
                    asyncMode = 1;
                    fprintf(stdout,"Using the async Prepare/Kick/(other work)/WaitForKicked pipeline pattern\n");
                }
      }
    }

    //We also create one context to be supplied for each thread..
    struct workerThreadContext * context = (struct workerThreadContext *) malloc(sizeof(struct workerThreadContext) * numberOfThreads);

    if (context!=0)
    {
     memset(context,0,sizeof(struct workerThreadContext) * numberOfThreads);

     if ( threadpoolCreate(&pool,numberOfThreads,workerThread,(void *) context) )
     {
        fprintf(stdout,"Worker thread pool created.. \n");
        unsigned int iterationID;
        for (iterationID=0; iterationID<(unsigned int) numberOfIterations; iterationID++)
        {
            unsigned long poolStartTime = GetTickCountMicrosecondsT();
            fprintf(stdout,"Iteration %u/%d \n",iterationID+1,numberOfIterations);
            fprintf(stdout,"----------------------------------------------------------------------------\n");

            //We signal to the library that we are now preparing work for workers
            threadpoolMainThreadPrepareWorkForWorkers(&pool);

            fprintf(stdout,"Main thread preparing tasks for each worker thread..!\n");
            //We actually prepare some random input for each thread to compute..
            unsigned int contextID;
            for (contextID=0; contextID<(unsigned int) numberOfThreads; contextID++)
            {
                context[contextID].computationInput = (float)rand()/(float)(RAND_MAX/1000);
            }

            if (asyncMode)
            {
                //Async pipeline pattern: Kick releases the workers without waiting for them, so the
                //main thread can go do unrelated work (e.g. prepare the next batch's inputs, I/O, ..)
                //before it eventually collects this round's results with WaitForKickedWorkers.
                threadpoolMainThreadKickWorkers(&pool);

                //Simulate the main thread doing unrelated work for a variable amount of time, cycling
                //through 0/short/long delays so we exercise both "workers already finished before we
                //call Wait" and "workers still running when we call Wait".
                unsigned int simulatedOtherWorkMsec = (iterationID % 3) * 250; // 0, 250, 500 ms
                fprintf(stdout,"Main thread doing unrelated work for %u ms before collecting..!\n",simulatedOtherWorkMsec);
                usleep(simulatedOtherWorkMsec * 1000);

                fprintf(stdout,"Main thread waiting for kicked workers to finish..!\n");
                threadpoolMainThreadWaitForKickedWorkersToFinishTimeoutSeconds(&pool,10);
            }
            else
            {
                //After preparing the work they need to do the next function will start the threads and wait forever for them to complete their work
                //it is equivalent to threadpoolMainThreadWaitForWorkersToFinishTimeoutSeconds(&pool,0);
                fprintf(stdout,"Main thread waiting for workers to do tasks..!\n");
                threadpoolMainThreadWaitForWorkersToFinish(&pool);

                //Alternatively the next function has a hard timeout limit, if the wait for a thread takes more time
                //the library will abort, terminating the execution of the process to avoid deadlocks..
                //the given limit should be large and this function exists to prevent deadlocks in a very noticeable way
                //threadpoolMainThreadWaitForWorkersToFinishTimeoutSeconds(&pool,10); //wait for up to 10 sec before stopping program execution
            }

            //At this point the threads have finished and are idle!
            //Let's collect their work!

            fprintf(stdout,"Main thread collecting results..!\n");
            for (contextID=0; contextID<(unsigned int) numberOfThreads; contextID++)
            {
                fprintf(stdout,"Main thread recovered the output of thread %u | Output value : %f\n",contextID,context[contextID].computationOutput);
            }

            //Also display stats for execution
            unsigned long poolFinishTime = GetTickCountMicrosecondsT();
            fprintf(stdout,"Pool of %u threads finished round %u of work in %lu μsec..!\n",pool.numberOfThreads, iterationID, poolFinishTime - poolStartTime);
            fprintf(stdout,"----------------------------------------------------------------------------\n\n");
        }
    }

    fprintf(stdout,"Releasing our thread pool..!\n");
    threadpoolDestroy(&pool);

    free(context);
    context=0;
    }

    fprintf(stdout,"Done with everything..!\n");
}
