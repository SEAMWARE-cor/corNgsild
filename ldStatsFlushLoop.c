//
// FILE            ldStatsFlushLoop.c
//
// AUTHOR          Ken Zangelin
//
// Copyright 2026 Seamware
// SPDX-License-Identifier: Apache-2.0
//
#include <errno.h>                                    // ETIMEDOUT
#include <pthread.h>                                  // pthread_*
#include <stdbool.h>                                  // bool
#include <stddef.h>                                   // NULL
#include <time.h>                                     // clock_gettime

#include "corNgsild/ldStatsFlushLoop.h"                // Own interface



static pthread_t          loopThread;
static bool               loopRunning = false;        // under loopMutex
static bool               loopStarted = false;
static int                loopIntervalSec = 0;
static LdStatsFlushAllFn  loopFlushFn = NULL;

//
// The wait between two flushes: on a condition, not nanosleep - ldStatsFlushLoopStop wakes it at once
// instead of waiting out a sleep (a graceful stop joins this thread: up to a second more per stop)
//
static pthread_mutex_t    loopMutex = PTHREAD_MUTEX_INITIALIZER;
static pthread_cond_t     loopCond;
static pthread_once_t     loopOnce  = PTHREAD_ONCE_INIT;

//
// The clock of the wait: macOS has no pthread_condattr_setclock, its conditions wait on the wall clock
//
#ifdef __APPLE__
static const clockid_t    loopClock = CLOCK_REALTIME;
#else
static const clockid_t    loopClock = CLOCK_MONOTONIC;
#endif

static void loopCondInit(void)
{
  pthread_condattr_t attr;

  pthread_condattr_init(&attr);
#ifndef __APPLE__
  pthread_condattr_setclock(&attr, loopClock);
#endif
  pthread_cond_init(&loopCond, &attr);
  pthread_condattr_destroy(&attr);
}



// -----------------------------------------------------------------------------
//
// flushLoopThread - a flush every loopIntervalSec seconds, until ldStatsFlushLoopStop
//
static void* flushLoopThread(void* vP)
{
  (void) vP;

  while (true)
  {
    struct timespec until;
    bool            running;

    clock_gettime(loopClock, &until);
    until.tv_sec += loopIntervalSec;

    pthread_mutex_lock(&loopMutex);
    while ((loopRunning == true) && (pthread_cond_timedwait(&loopCond, &loopMutex, &until) != ETIMEDOUT))
      ;
    running = loopRunning;
    pthread_mutex_unlock(&loopMutex);

    if (running == false)
      break;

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

  pthread_once(&loopOnce, loopCondInit);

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
// ldStatsFlushLoopStop - the thread woken and joined: the flush in hand finished, none runs after this returns
//
void ldStatsFlushLoopStop(void)
{
  if (loopStarted == false)
    return;

  pthread_mutex_lock(&loopMutex);
  loopRunning = false;
  pthread_cond_signal(&loopCond);
  pthread_mutex_unlock(&loopMutex);

  pthread_join(loopThread, NULL);
  loopStarted = false;
}
