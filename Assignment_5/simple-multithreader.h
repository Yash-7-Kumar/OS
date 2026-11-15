#pragma once
#include <iostream>
#include <list>
#include <functional>
#include <stdlib.h>
#include <cstring>
#include <cstdio>
#include <algorithm>
#include <chrono>
#include <pthread.h>
#include <new>
#include <climits>
#include <exception>

int user_main(int argc, char **argv);

/* SimpleMultithreader internals */

namespace simple_mt {

// Argument handed to every spawned Pthread.
struct ThreadArg {
  const std::function<void(int)> *body; // work to run, parameterised by thread id
  int tid;                              // logical thread id in [1, numThreads-1]
};

// Print an error message and abort the program.
[[noreturn]] static void fatal(const char *msg, int err_code) {
  if (err_code != 0)
    fprintf(stderr, "[SimpleMultithreader] ERROR: %s: %s\n", msg, strerror(err_code));
  else
    fprintf(stderr, "[SimpleMultithreader] ERROR: %s\n", msg);
  exit(EXIT_FAILURE);
}

/* Pthread entry point. Pthreads need a plain C-style function pointer, so a
 * (capturing) lambda cannot be passed directly, we forward through ThreadArg.
 * An exception must never escape a thread (that would call std::terminate),
 * so anything thrown by the user's loop body is reported through fatal(). */
static void *thread_entry(void *p) {
  ThreadArg *a = static_cast<ThreadArg *>(p);
  try {
    (*a->body)(a->tid);
  } catch (const std::exception &ex) {
    char buf[256];
    snprintf(buf, sizeof buf, "exception in worker thread %d: %s", a->tid, ex.what());
    fatal(buf, 0);
  } catch (...) {
    char buf[96];
    snprintf(buf, sizeof buf, "unknown exception in worker thread %d", a->tid);
    fatal(buf, 0);
  }
  return NULL;
}

/* Split 'n' iterations among 'T' threads as evenly as possible.
 * Each thread gets n/T iterations and the first (n % T) threads get one
 * extra, so chunk sizes differ by at most 1. Chunks are contiguous, which
 * keeps memory accesses cache friendly and avoids false sharing.
 * Output: thread 'tid' owns the half-open range [start, end) of 0..n-1. */
static void chunk_range(long long n, int T, int tid, long long &start, long long &end) {
  long long base = n / T;
  long long rem  = n % T;
  start = tid * base + (tid < rem ? tid : rem);
  end   = start + base + (tid < rem ? 1 : 0);
}

/* Validate the common arguments (thread count and the user's lambda). An empty
 * std::function would otherwise throw bad_function_call inside a thread. */
static void check_args(int numThreads, bool lambda_is_empty) {
  if (numThreads < 1) fatal("numThreads must be >= 1", 0);
  if (lambda_is_empty) fatal("parallel_for: lambda is empty (std::function holds no callable)", 0);
}

/* Runs body(tid) for tid = 0..numThreads-1 in parallel and prints the total
 * time. Thread 0 is the CALLING thread, tids 1..numThreads-1 are new Pthreads,
 * so exactly 'numThreads' threads of execution exist. All Pthreads are joined
 * before returning. 'label' only decorates the timing line. */
static void run_in_threads(int numThreads, const std::function<void(int)> &body,
                           const char *label) {
  auto t_begin = std::chrono::steady_clock::now();

  int nspawn = numThreads - 1;
  pthread_t *tids  = NULL;
  ThreadArg *args  = NULL;
  if (nspawn > 0) {
    tids = new (std::nothrow) pthread_t[nspawn];
    args = new (std::nothrow) ThreadArg[nspawn];
    if (!tids || !args) {
      delete[] tids;
      delete[] args;
      char buf[128];
      snprintf(buf, sizeof buf,
               "memory allocation for bookkeeping of %d threads failed", numThreads);
      fatal(buf, 0);
    }
  }

  // Spawn threads 1 to numThreads-1
  int created = 0;
  int create_rc = 0;
  for (int t = 0; t < nspawn; t++) {
    args[t].body = &body;
    args[t].tid  = t + 1;
    create_rc = pthread_create(&tids[t], NULL, thread_entry, &args[t]);
    if (create_rc != 0) break;
    created++;
  }

  // The calling thread does chunk 0 itself (only if all spawns succeeded;
  // otherwise we just clean up below). Exceptions are caught here so that this
  // function never unwinds before the workers are joined: fatal() ends the
  // process instead.
  if (create_rc == 0) {
    try {
      body(0);
    } catch (const std::exception &ex) {
      char buf[256];
      snprintf(buf, sizeof buf, "exception in calling thread: %s", ex.what());
      fatal(buf, 0);
    } catch (...) {
      fatal("unknown exception in calling thread", 0);
    }
  }

  // Join every thread that was actually created (also on the failure path,
  // so we never leave dangling threads that reference our stack).
  int join_failed = 0, join_rc = 0;
  for (int t = 0; t < created; t++) {
    int rc = pthread_join(tids[t], NULL);
    if (rc != 0 && !join_failed) { join_failed = 1; join_rc = rc; }
  }

  // A failed join means a worker may still be running and using tids/args,
  // so report it BEFORE freeing them (fatal() exits without freeing).
  if (join_failed) fatal("pthread_join failed", join_rc);

  delete[] tids;
  delete[] args;

  if (create_rc != 0) {
    char buf[160];
    snprintf(buf, sizeof buf,
             "pthread_create failed (created %d of %d requested worker threads)",
             created, nspawn);
    fatal(buf, create_rc);
  }

  auto t_end = std::chrono::steady_clock::now();
  double ms = std::chrono::duration<double, std::milli>(t_end - t_begin).count();
  printf("[SimpleMultithreader] %s with %d thread(s) took %.3f ms\n", label, numThreads, ms);
}

} // namespace simple_mt

/* PUBLIC APIS*/

/* 1-D parallel loop: executes lambda(i) for every i in [low, high),
 * splitting the iteration space across 'numThreads' threads. */
inline void parallel_for(int low, int high, std::function<void(int)> &&lambda, int numThreads) {
  simple_mt::check_args(numThreads, !lambda);
  if (high < low) simple_mt::fatal("parallel_for: high < low", 0);

  const long long n = (long long)high - (long long)low;

  std::function<void(int)> body = [&](int tid) {
    long long s, e;
    simple_mt::chunk_range(n, numThreads, tid, s, e);
    for (long long k = s; k < e; k++) lambda((int)(low + k));
  };
  simple_mt::run_in_threads(numThreads, body, "parallel_for (1D)");
}

/* 2-D parallel loop: executes lambda(i, j) for every i in [low1, high1) and
 * j in [low2, high2). The (i, j) space is flattened into one row-major index
 * space and split evenly, so work stays balanced even when the outer loop has
 * fewer iterations than there are threads. */
inline void parallel_for(int low1, int high1, int low2, int high2,
                  std::function<void(int, int)> &&lambda, int numThreads) {
  simple_mt::check_args(numThreads, !lambda);
  if (high1 < low1) simple_mt::fatal("parallel_for: high1 < low1", 0);
  if (high2 < low2) simple_mt::fatal("parallel_for: high2 < low2", 0);

  const long long width = (long long)high2 - (long long)low2;
  const long long rows  = (long long)high1 - (long long)low1;
  // The flattened index space has rows*width elements; reject it if that
  // product would overflow a long long (possible with extreme int bounds).
  if (width > 0 && rows > LLONG_MAX / width)
    simple_mt::fatal("parallel_for: 2-D iteration space too large (rows*cols overflows 64 bits)", 0);
  const long long total = rows * width;

  std::function<void(int)> body = [&](int tid) {
    long long s, e;
    simple_mt::chunk_range(total, numThreads, tid, s, e);
    // Empty chunk (more threads than work). width == 0 is safe too: it makes
    // total == 0, so every chunk is empty and we return here, before the
    // division/modulo by width below.
    if (s >= e) return;
    // Recover starting (i, j) once, then walk incrementally (no division/modulo
    // in the hot loop).
    int i = (int)(low1 + s / width);
    int j = (int)(low2 + s % width);
    for (long long k = s; k < e; k++) {
      lambda(i, j);
      if (++j == high2) { j = low2; i++; }
    }
  };
  simple_mt::run_in_threads(numThreads, body, "parallel_for (2D)");
}

/* Demonstration on how to pass lambda as parameter.
 * "&&" means r-value reference. You may read about it online.
 */
inline void demonstration(std::function<void()> && lambda) {
  lambda();
}

int main(int argc, char **argv) {
  /* 
   * Declaration of a sample C++ lambda function
   * that captures variable 'x' by value and 'y'
   * by reference. Global variables are by default
   * captured by reference and are not to be supplied
   * in the capture list. Only local variables must be 
   * explicity captured if they are used inside lambda.
   */
  int x=5,y=1;
  // Declaring a lambda expression that accepts void type parameter
  auto /*name*/ lambda1 = /*capture list*/[/*by value*/ x, /*by reference*/ &y](void) {
    /* Any changes to 'x' will throw compilation error as x is captured by value */
    y = 5;
    std::cout<<"====== Welcome to Assignment-"<<y<<" of the CSE231(A) ======\n";
    /* you can have any number of statements inside this lambda body */
  };
  // Executing the lambda function
  demonstration(lambda1); // the value of x is still 5, but the value of y is now 5

  int rc = user_main(argc, argv);
 
  auto /*name*/ lambda2 = [/*nothing captured*/]() {
    std::cout<<"====== Hope you enjoyed CSE231(A) ======\n";
    /* you can have any number of statements inside this lambda body */
  };
  demonstration(lambda2);
  return rc;
}

#define main user_main

