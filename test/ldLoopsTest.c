//
// FILE            ldLoopsTest.c
//
// AUTHOR          Ken Zangelin
//
// Copyright 2026 Seamware
// SPDX-License-Identifier: Apache-2.0
//
// The background threads: ldStatsFlushLoop.c, ldPeriodicLoop.c
//
#include <time.h>                                        // clock_gettime

#include "corNgsild/ldStatsFlushLoop.h"                  // ldStatsFlushLoopStart
#include "corNgsild/ldPeriodicLoop.h"                    // ldPeriodicLoopStart

#include "testNgsild.C.h"                                // testInit
#include "mocks.h"                                       // pthread_createMock



static int flushes;

static void flush(void)
{
  __atomic_add_fetch(&flushes, 1, __ATOMIC_SEQ_CST);
}

static double seconds(void)
{
  struct timespec ts;
  clock_gettime(CLOCK_MONOTONIC, &ts);
  return ts.tv_sec + ts.tv_nsec / 1e9;
}

#if defined(__linux__)    // mocks
static int noThread(pthread_t* tidP, const pthread_attr_t* attrP, void* (*func)(void*), void* arg)
{
  return 11;    // EAGAIN
}
#endif  // mocks


COR_TEST(flushEverySecondAndStopAtOnce)
{
  double start = seconds();

  ldStatsFlushLoopStop();                                // not started
  ldStatsFlushLoopStart(0, flush);
  ldStatsFlushLoopStart(1, NULL);
  ldStatsFlushLoopStop();                                // still not

  ldStatsFlushLoopStart(1, flush);
  ldStatsFlushLoopStart(1, flush);                       // one thread
  while ((__atomic_load_n(&flushes, __ATOMIC_SEQ_CST) < 1) && (seconds() < start + 10))
    usleep(10000);

  double flushed = seconds();
  COR_CHECK(flushed - start >= 0.99);
  ldStatsFlushLoopStop();
  COR_CHECK_INT(flushes, 1);

  // A long interval is not waited out
  ldStatsFlushLoopStart(3600, flush);
  usleep(20000);
  start = seconds();
  ldStatsFlushLoopStop();
  COR_CHECK(seconds() - start < 5);
  COR_CHECK_INT(flushes, 1);
}



#if defined(__linux__)    // mocks
COR_TEST(flushLoopWithoutAThread)
{
  pthread_createMock = noThread;
  ldStatsFlushLoopStart(1, flush);
  ldStatsFlushLoopStop();                                // nothing to join
  pthread_createMock = NULL;
  ldStatsFlushLoopStart(1, flush);
  ldStatsFlushLoopStop();
  COR_CHECK_INT(flushes, 0);
}
#endif  // mocks


static char order[64];
static int  ticks;
static int  bad;

static void tick(void* ctx, uint64_t now, CorAlloc* kaP)
{
  if (__atomic_load_n(&ticks, __ATOMIC_SEQ_CST) >= 6)
    return;

  strcat(order, (const char*) ctx);
  if ((corRest.requestStartTime != now) || (corRest.kallocP != &corRest.kalloc))
    __atomic_add_fetch(&bad, 1, __ATOMIC_SEQ_CST);

  //
  // More than the buffers on the stack hold: each thread end gives it back (valgrind)
  //
  if ((corAlloc(kaP, 20000) == NULL) || (corAlloc(corRest.kallocP, 300000) == NULL))
    __atomic_add_fetch(&bad, 1, __ATOMIC_SEQ_CST);

  __atomic_add_fetch(&ticks, 1, __ATOMIC_SEQ_CST);
}



COR_TEST(tickOrderAndRestart)
{
  double start = seconds();

  ldPeriodicLoopStop();                                  // not started
  ldPeriodicLoopRegister(NULL, NULL);
  ldPeriodicLoopRegister(tick, (void*) "a");
  ldPeriodicLoopRegister(tick, (void*) "b");

  COR_CHECK_INT(ldPeriodicLoopStart(), 0);
  COR_CHECK_INT(ldPeriodicLoopStart(), 0);

  while ((__atomic_load_n(&ticks, __ATOMIC_SEQ_CST) < 4) && (seconds() < start + 10))
    usleep(10000);
  ldPeriodicLoopStop();
  COR_CHECK_STR(order, "abab");
  COR_CHECK(seconds() - start >= 0.99);

  COR_CHECK_INT(ldPeriodicLoopStart(), 0);
  start = seconds();
  while ((__atomic_load_n(&ticks, __ATOMIC_SEQ_CST) < 6) && (seconds() < start + 10))
    usleep(1000);
  ldPeriodicLoopStop();
  COR_CHECK_STR(order, "ababab");
  COR_CHECK_INT(bad, 0);
}



#if defined(__linux__)    // mocks
COR_TEST(periodicLoopWithoutAThread)
{
  pthread_createMock = noThread;
  COR_CHECK_INT(ldPeriodicLoopStart(), -1);
  ldPeriodicLoopStop();
}
#endif  // mocks


static int eight;

static void count(void* ctx, uint64_t now, CorAlloc* kaP)
{
  __atomic_add_fetch(&eight, 1, __ATOMIC_SEQ_CST);
}

COR_TEST(eightSourcesAndNoMore)
{
  for (int i = 0; i < 9; i++)
    ldPeriodicLoopRegister(count, NULL);

  ldPeriodicLoopStart();
  usleep(200000);
  ldPeriodicLoopStop();
  COR_CHECK_INT(eight, 8);
}
