//
// FILE            ldThrottleDirtyTest.c
//
// AUTHOR          Ken Zangelin
//
// Copyright 2026 Seamware
// SPDX-License-Identifier: Apache-2.0
//
#include <pthread.h>                    // pthread_mutex_init, pthread_mutex_trylock

#include "testNgsild.B.h"               // bInit, bTree, bText

#include "corNgsild/LdSubCache.h"       // LdSubCacheItem, LdThrottleEntry
#include "corNgsild/ldSubscriptionNotify.h"  // LdNotifyEntityUpdate, LdNotifyEntityDelete
#include "corNgsild/ldThrottleDirty.h"  // ldThrottleDirty*



static LdSubCacheItem* itemNew(void)
{
  bInit();
  LdSubCacheItem* itemP = (LdSubCacheItem*) calloc(1, sizeof(LdSubCacheItem));
  pthread_mutex_init(&itemP->dirtyLock, NULL);
  return itemP;
}

static bool lockFree(LdSubCacheItem* itemP)
{
  if (pthread_mutex_trylock(&itemP->dirtyLock) != 0)
    return false;
  pthread_mutex_unlock(&itemP->dirtyLock);
  return true;
}

COR_TEST(coalesced)                                     // one entry per entity, however many changes
{
  LdSubCacheItem* itemP = itemNew();
  char            id[]  = "urn:E1";

  ldThrottleDirtyUpsert(itemP, id, 1, LdNotifyEntityUpdate, 0, NULL);
  id[5] = '2';
  ldThrottleDirtyUpsert(itemP, id, 2, LdNotifyEntityUpdate, 0, bTree("{'a':1}"));
  ldThrottleDirtyUpsert(itemP, "urn:E1", 4, LdNotifyEntityUpdate, 0, NULL);
  ldThrottleDirtyUpsert(itemP, NULL, 4, LdNotifyEntityUpdate, 0, NULL);
  ldThrottleDirtyUpsert(NULL, "urn:E1", 4, LdNotifyEntityUpdate, 0, NULL);

  LdThrottleEntry* v;
  int              n;
  ldThrottleDirtyDrain(itemP, &v, &n);
  COR_CHECK_INT(n, 2);
  COR_CHECK_STR(v[0].entityId, "urn:E1");
  COR_CHECK_INT(v[0].reasonsMask, 5);
  COR_CHECK_INT(v[0].op, LdNotifyEntityUpdate);
  COR_CHECK_STR(v[1].entityId, "urn:E2");
  COR_CHECK(v[1].deleteState == NULL);                  // an entity that is there is read when the notification is sent
  ldThrottleDirtyEntriesFree(v, n);

  ldThrottleDirtyDrain(itemP, &v, &n);
  COR_CHECK_INT(n, 0);
  COR_CHECK(v == NULL);
  ldThrottleDirtyEntriesFree(v, n);
  ldThrottleDirtyFree(itemP);
  COR_CHECK(lockFree(itemP));
  free(itemP);
}

COR_TEST(deleteWins)
{
  LdSubCacheItem* itemP   = itemNew();
  CorNode*        entityP = bTree("{'id':'urn:E1','^P':1}");

  ldThrottleDirtyUpsert(itemP, "urn:E1", 1, LdNotifyEntityUpdate, 0, NULL);
  ldThrottleDirtyUpsert(itemP, "urn:E1", 2, LdNotifyEntityDelete, 77, entityP);
  entityP->value.head->next->value.i = 2;               // the state is a copy
  ldThrottleDirtyUpsert(itemP, "urn:E1", 4, LdNotifyEntityUpdate, 0, NULL);
  COR_CHECK_INT(itemP->dirtyN, 1);
  COR_CHECK_INT(itemP->dirtyV[0].op, LdNotifyEntityDelete);
  COR_CHECK_INT(itemP->dirtyV[0].deletedAtNs, 77);
  COR_CHECK_INT(itemP->dirtyV[0].reasonsMask, 7);
  COR_CHECK_STR(bText(itemP->dirtyV[0].deleteState), "{'id':'urn:E1','^P':1}");

  ldThrottleDirtyUpsert(itemP, "urn:E1", 0, LdNotifyEntityDelete, 78, entityP);         // created again, deleted again
  COR_CHECK_INT(itemP->dirtyV[0].deletedAtNs, 78);
  COR_CHECK_STR(bText(itemP->dirtyV[0].deleteState), "{'id':'urn:E1','^P':2}");
  ldThrottleDirtyUpsert(itemP, "urn:E1", 0, LdNotifyEntityDelete, 79, NULL);
  COR_CHECK(itemP->dirtyV[0].deleteState == NULL);
  ldThrottleDirtyUpsert(itemP, "urn:E1", 0, LdNotifyEntityDelete, 79, entityP);
  ldThrottleDirtyFree(itemP);                           // and what is in it
  COR_CHECK(itemP->dirtyV == NULL);
  COR_CHECK_INT(itemP->dirtyN, 0);
  free(itemP);
}

COR_TEST(manyEntities)
{
  LdSubCacheItem* itemP = itemNew();
  char            id[32];

  for (int round = 0; round < 2; round++)
  {
    for (int i = 0; i < 100; i++)
    {
      snprintf(id, sizeof(id), "urn:E%d", i);
      ldThrottleDirtyUpsert(itemP, id, 1 << round, LdNotifyEntityUpdate, 0, NULL);
    }
  }
  COR_CHECK_INT(itemP->dirtyN, 100);
  COR_CHECK_STR(itemP->dirtyV[99].entityId, "urn:E99");
  COR_CHECK_INT(itemP->dirtyV[99].reasonsMask, 3);
  ldThrottleDirtyFree(itemP);
  free(itemP);
}

#if defined(__linux__)    // mocks
static void* noRealloc(void* p, size_t size)
{
  (void) p;
  (void) size;
  return NULL;
}

static void* noMalloc(size_t size)
{
  (void) size;
  return NULL;
}

COR_TEST(outOfMemory)                                   // what is there stays, and the lock is not kept
{
  LdSubCacheItem* itemP = itemNew();
  char            id[32];

  for (int i = 0; i < 8; i++)
  {
    snprintf(id, sizeof(id), "urn:E%d", i);
    ldThrottleDirtyUpsert(itemP, id, 1, LdNotifyEntityUpdate, 0, NULL);
  }
  reallocMock = noRealloc;
  ldThrottleDirtyUpsert(itemP, "urn:E8", 1, LdNotifyEntityUpdate, 0, NULL);
  ldThrottleDirtyUpsert(itemP, "urn:E7", 2, LdNotifyEntityUpdate, 0, NULL);
  reallocMock = NULL;
  mallocMock  = noMalloc;
  LdSubCacheItem* otherP = itemNew();
  ldThrottleDirtyUpsert(otherP, "urn:E1", 1, LdNotifyEntityUpdate, 0, NULL);
  mallocMock  = NULL;
  COR_CHECK_INT(otherP->dirtyN, 0);
  COR_CHECK(lockFree(otherP));
  ldThrottleDirtyFree(otherP);
  free(otherP);
  COR_CHECK_INT(itemP->dirtyN, 8);
  COR_CHECK_INT(itemP->dirtyV[7].reasonsMask, 3);
  COR_CHECK(lockFree(itemP));
  ldThrottleDirtyUpsert(itemP, "urn:E8", 1, LdNotifyEntityUpdate, 0, NULL);
  COR_CHECK_INT(itemP->dirtyN, 9);
  ldThrottleDirtyFree(itemP);
  free(itemP);
}
#endif  // mocks
