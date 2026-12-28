//
// FILE            ldSubStatsFlushTest.c
//
// AUTHOR          Ken Zangelin
//
// Copyright 2026 Seamware
// SPDX-License-Identifier: Apache-2.0
//
#include "corNgsild/ldRegCache.h"                        // ldRegCacheItemAdd
#include "corNgsild/ldPernotCache.h"                     // ldPernotCacheItemAdd
#include "corNgsild/ldSubStatsFlush.h"                   // ldSubStatsFlush

#include "testNgsild.C.h"                                // testInit, J
#include "mocks.h"                                       // reallocMock



//
// The store: $inc on two counters, the times as given
//
typedef struct Stored
{
  int       calls;
  int       sent;
  int       failed;
  uint64_t  lastN;
  uint64_t  lastS;
  uint64_t  lastF;
} Stored;

static Stored storeV[100];
static int    storeRc = 0;
static int    storeMs = 0;

static int flush(void* tenantP, const char* id, int dSent, int dFailed, uint64_t lastN, uint64_t lastS, uint64_t lastF)
{
  Stored* sP = &storeV[atoi(strrchr(id, ':') + 1)];

  if (storeMs != 0)
    usleep(storeMs * 1000);

  __atomic_add_fetch(&sP->calls, 1, __ATOMIC_SEQ_CST);
  if (storeRc != 0)
    return storeRc;

  __atomic_add_fetch(&sP->sent,   dSent,   __ATOMIC_SEQ_CST);
  __atomic_add_fetch(&sP->failed, dFailed, __ATOMIC_SEQ_CST);
  __atomic_store_n(&sP->lastN, lastN, __ATOMIC_SEQ_CST);
  __atomic_store_n(&sP->lastS, lastS, __ATOMIC_SEQ_CST);
  __atomic_store_n(&sP->lastF, lastF, __ATOMIC_SEQ_CST);
  return 0;
}

static CorNode* sub(int i)
{
  char json[256];

  snprintf(json, sizeof(json), "{'id':'urn:S:%d','timeInterval':5,'notification':{'endpoint':{'uri':'http://a'},'timesSent':10,'timesFailed':2}}", i);
  return J(json);
}

#if defined(__linux__)    // mocks
static void* noMemory(void* p, size_t size) { return NULL; }
#endif  // mocks


COR_TEST(subscriptionDeltas)
{
  LdSubCacheItem* itemV[40];

  testInit();

  LdSubCache* cacheP = ldSubCacheCreate();

  for (int i = 0; i < 40; i++)
    itemV[i] = ldSubCacheItemAdd(cacheP, sub(i), NULL, LdFormatUnset);

  COR_CHECK_INT(ldSubStatsFlush(NULL, NULL,   flush), -1);
  COR_CHECK_INT(ldSubStatsFlush(NULL, cacheP, NULL),  0);
  COR_CHECK_INT(ldSubStatsFlush(NULL, cacheP, flush), 0);          // as stored: nothing to flush

  for (int i = 0; i < 40; i++)
  {
    itemV[i]->timesSent       += i;
    itemV[i]->timesFailed     += (i == 39) ? 1 : 0;
    itemV[i]->lastNotification = 100 + i;
    itemV[i]->lastSuccess      = 200 + i;
    itemV[i]->lastFailure      = 300 + i;
  }

  storeRc = -1;                                                    // the store is down: the same deltas next time
  COR_CHECK_INT(ldSubStatsFlush(NULL, cacheP, flush), 0);
  storeRc = 0;
  COR_CHECK_INT(ldSubStatsFlush(NULL, cacheP, flush), 39);
  COR_CHECK_INT(ldSubStatsFlush(NULL, cacheP, flush), 0);

  COR_CHECK_INT(storeV[0].calls, 0);
  COR_CHECK_INT(storeV[39].sent,   39);
  COR_CHECK_INT(storeV[39].failed, 1);
  COR_CHECK_INT(storeV[39].lastN,  139);
  COR_CHECK_INT(storeV[39].lastS,  239);
  COR_CHECK_INT(storeV[39].lastF,  339);

  for (int i = 0; i < 40; i++)
    COR_CHECK_INT(itemV[i]->refCount, 0);

  ldSubCacheRelease(cacheP);
}



COR_TEST(periodicDeltas)
{
  LdPernotItem* itemV[20];

  testInit();

  LdPernotCache* cacheP = ldPernotCacheCreate();

  for (int i = 0; i < 20; i++)
  {
    itemV[i] = ldPernotCacheItemAdd(cacheP, sub(i), NULL, "");
    itemV[i]->timesSent       += i;
    itemV[i]->lastNotification = 100 + i;
  }

  COR_CHECK_INT(ldPernotStatsFlush(NULL, NULL,   flush), -1);
  COR_CHECK_INT(ldPernotStatsFlush(NULL, cacheP, NULL),  0);
  storeRc = -1;
  COR_CHECK_INT(ldPernotStatsFlush(NULL, cacheP, flush), 0);
  storeRc = 0;
  COR_CHECK_INT(ldPernotStatsFlush(NULL, cacheP, flush), 19);
  COR_CHECK_INT(ldPernotStatsFlush(NULL, cacheP, flush), 0);
  COR_CHECK_INT(storeV[19].sent,  19);
  COR_CHECK_INT(storeV[19].lastN, 119);
  COR_CHECK_INT(itemV[19]->refCount, 0);

  ldPernotCacheRelease(cacheP);
}



COR_TEST(registrationDeltas)
{
  testInit();

  LdRegCache*     cacheP = ldRegCacheCreate();
  LdRegCacheItem* itemP  = ldRegCacheItemAdd(cacheP, J("{'id':'urn:R:7','endpoint':'http://a','information':[{'entities':[{'type':'T'}]}]}"), &corRest.kalloc);

  COR_CHECK_INT(ldRegStatsFlush(NULL, NULL,   flush), -1);
  COR_CHECK_INT(ldRegStatsFlush(NULL, cacheP, NULL),  0);
  COR_CHECK_INT(ldRegStatsFlush(NULL, cacheP, flush), 0);

  itemP->timesSent   = 3;
  itemP->timesFailed = 1;
  itemP->lastSuccess = 55;
  storeRc = -1;
  COR_CHECK_INT(ldRegStatsFlush(NULL, cacheP, flush), 0);
  storeRc = 0;
  COR_CHECK_INT(ldRegStatsFlush(NULL, cacheP, flush), 1);
  COR_CHECK_INT(ldRegStatsFlush(NULL, cacheP, flush), 0);
  COR_CHECK_INT(storeV[7].sent, 3);
  COR_CHECK_INT(storeV[7].failed, 1);
  COR_CHECK_INT(storeV[7].lastS, 55);
  COR_CHECK_INT(storeV[7].lastF, 0);

  itemP->lastFailure = 66;                                         // a time alone: written, the other one left as it is
  COR_CHECK_INT(ldRegStatsFlush(NULL, cacheP, flush), 1);
  COR_CHECK_INT(storeV[7].sent, 3);
  COR_CHECK_INT(storeV[7].lastS, 0);
  COR_CHECK_INT(storeV[7].lastF, 66);

  ldRegCacheRelease(cacheP);
}



#if defined(__linux__)    // mocks
//
// Out of memory: what does not fit waits for the next flush
//
COR_TEST(flushOutOfMemory)
{
  testInit();

  LdSubCache*    subCacheP    = ldSubCacheCreate();
  LdPernotCache* pernotCacheP = ldPernotCacheCreate();

  ldSubCacheItemAdd(subCacheP, sub(1), NULL, LdFormatUnset)->timesSent++;
  ldPernotCacheItemAdd(pernotCacheP, sub(2), NULL, "")->timesSent++;

  reallocMock = noMemory;
  COR_CHECK_INT(ldSubStatsFlush(NULL, subCacheP, flush), 0);
  COR_CHECK_INT(ldPernotStatsFlush(NULL, pernotCacheP, flush), 0);
  reallocMock = NULL;
  COR_CHECK_INT(ldSubStatsFlush(NULL, subCacheP, flush), 1);
  COR_CHECK_INT(ldPernotStatsFlush(NULL, pernotCacheP, flush), 1);

  ldSubCacheRelease(subCacheP);
  ldPernotCacheRelease(pernotCacheP);
}
#endif  // mocks


//
// Two flushes at the same time - the timer's and one asked for: the store has every notification once
//
static LdSubCache*    raceSubsP;
static LdPernotCache* racePernotP;
static LdRegCache*    raceRegsP;

static void* flusher(void* vP)
{
  ldSubStatsFlush(NULL, raceSubsP, flush);
  ldPernotStatsFlush(NULL, racePernotP, flush);
  ldRegStatsFlush(NULL, raceRegsP, flush);
  return NULL;
}

COR_TEST(twoFlushesCountOnce)
{
  pthread_t tidV[4];

  testInit();
  raceSubsP   = ldSubCacheCreate();
  racePernotP = ldPernotCacheCreate();
  ldSubCacheItemAdd(raceSubsP, sub(1), NULL, LdFormatUnset)->timesSent += 5;
  ldPernotCacheItemAdd(racePernotP, sub(2), NULL, "")->timesFailed += 3;

  raceRegsP = ldRegCacheCreate();
  ldRegCacheItemAdd(raceRegsP, J("{'id':'urn:R:3','endpoint':'http://a','information':[{'entities':[{'type':'T'}]}]}"), &corRest.kalloc)->timesSent = 7;

  storeMs = 50;
  for (int i = 0; i < 4; i++)
    pthread_create(&tidV[i], NULL, flusher, NULL);
  for (int i = 0; i < 4; i++)
    pthread_join(tidV[i], NULL);

  COR_CHECK_INT(storeV[1].sent, 5);
  COR_CHECK_INT(storeV[2].failed, 3);
  COR_CHECK_INT(storeV[3].sent, 7);

  ldSubCacheRelease(raceSubsP);
  ldPernotCacheRelease(racePernotP);
  ldRegCacheRelease(raceRegsP);
}
