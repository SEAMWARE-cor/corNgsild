//
// FILE            ldStatsFlushLoop.c
//
// AUTHOR          Ken Zangelin
//
// Copyright 2026 Seamware
// SPDX-License-Identifier: Apache-2.0
//
#include <pthread.h>                                  // pthread_create, pthread_join
#include <stdbool.h>                                  // bool
#include <stddef.h>                                   // NULL
#include <time.h>                                     // nanosleep

#include "corNgsild/ldStatsFlushLoop.h"                // Own interface



static pthread_t          loopThread;
static bool               loopRunning = false;
static bool               loopStarted = false;
static int                loopIntervalSec = 0;
static LdStatsFlushAllFn  loopFlushFn = NULL;



// -----------------------------------------------------------------------------
//
// flushLoopThread -
//
static void* flushLoopThread(void* vP)
{
  (void) vP;

  // Sleep in 1-second slices so a stop request takes effect quickly
  // (up to 1 second latency), regardless of the configured interval.
  struct timespec slice = { 1, 0 };
  int elapsed = 0;

  while (__atomic_load_n(&loopRunning, __ATOMIC_ACQUIRE) == true)
  {
    nanosleep(&slice, NULL);
    if (__atomic_load_n(&loopRunning, __ATOMIC_ACQUIRE) == false) break;

    elapsed++;
    if (elapsed < loopIntervalSec)
      continue;
    elapsed = 0;

    if (loopFlushFn != NULL)
      loopFlushFn();
  }
  return NULL;
}



// -----------------------------------------------------------------------------
//
// ldStatsFlushLoopStart -
//
void ldStatsFlushLoopStart(int intervalSec, LdStatsFlushAllFn flushFn)
{
  if (loopStarted)      return;
  if (intervalSec <= 0) return;
  if (flushFn == NULL)  return;

  loopIntervalSec = intervalSec;
  loopFlushFn     = flushFn;
  loopRunning     = true;

  if (pthread_create(&loopThread, NULL, flushLoopThread, NULL) == 0)
    loopStarted = true;                               // joined by ldStatsFlushLoopStop
  else
    loopRunning = false;
}



// -----------------------------------------------------------------------------
//
// ldStatsFlushLoopStop -
//
void ldStatsFlushLoopStop(void)
{
  if (loopStarted == false)
    return;

  __atomic_store_n(&loopRunning, false, __ATOMIC_RELEASE);
  pthread_join(loopThread, NULL);                     // the flush in hand finished: none runs after this returns
  loopStarted = false;
}
