//
// FILE            ldSubStatsFlush.c
//
// AUTHOR          Ken Zangelin
//
// Copyright 2026 Seamware
// SPDX-License-Identifier: Apache-2.0
//
#include <stddef.h>                                    // NULL
#include <stdbool.h>                                   // bool
#include <stdint.h>                                    // uint64_t
#include <stdlib.h>                                    // realloc, free

#include "corBase/corMemory.h"                          // corRealloc
#include "corNgsild/LdSubCache.h"                       // LdSubCache, LdSubCacheItem
#include "corNgsild/ldSubCache.h"                       // ldSubCacheRdLock, ldSubCacheUnlock, ldSubCacheItemPin/Unpin
#include "corNgsild/LdPernotCache.h"                    // LdPernotCache, LdPernotItem
#include "corNgsild/ldPernotCache.h"                    // ldPernotCacheRdLock, ldPernotCacheItemPin/Unpin
#include "corNgsild/LdRegCache.h"                       // LdRegCache, LdRegCacheItem
#include "corNgsild/ldRegCache.h"                       // ldRegCacheRdLock, ldRegCacheUnlock
#include "corNgsild/ldSubStatsFlush.h"                  // Own interface



// -----------------------------------------------------------------------------
//
// deltaClaim - what was counted since the last flush, taken by this flush alone: the watermark moves to what is counted now
//
// Two flushes may run at once (the timer's and one asked for): each count goes to the storage in one of them.
//
static int deltaClaim(int* counterP, int* flushedP)
{
  int flushed = __atomic_load_n(flushedP, __ATOMIC_SEQ_CST);

  while (true)
  {
    int counted = __atomic_load_n(counterP, __ATOMIC_SEQ_CST);

    if (__atomic_compare_exchange_n(flushedP, &flushed, counted, false, __ATOMIC_SEQ_CST, __ATOMIC_SEQ_CST) == true)
      return counted - flushed;
  }
}



// -----------------------------------------------------------------------------
//
// ldSubStatsFlush -
//
int ldSubStatsFlush(void*              tenantP,
                    LdSubCache*        cacheP,
                    LdSubStatsFlushFn  flushFn)
{
  if (cacheP == NULL)
    return -1;
  if (flushFn == NULL)
    return 0;                         // storage doesn't support flushing — no-op

  //
  // This runs on the stats thread (and from the admin API), concurrently with requests that
  // create and DELETE subscriptions. It walked the cache with no lock and called the storage
  // layer mid-walk, so a DELETE in between freed the item it was flushing. Holding the rdlock
  // across the storage calls would stall every subscription write for the whole flush, so:
  // under the rdlock, CLAIM what moved (deltaClaim) and PIN those items; flush unlocked; give
  // back what the storage did not take; unpin.
  //
  typedef struct { LdSubCacheItem* itemP; int dSent; int dFailed; uint64_t lastN; uint64_t lastS; uint64_t lastF; } Snap;

  int   snapN   = 0;
  int   snapCap = 0;
  Snap* snapV   = NULL;

  ldSubCacheRdLock(cacheP);
  for (LdSubCacheItem* itemP = cacheP->itemList; itemP != NULL; itemP = itemP->next)
  {
    if ((__atomic_load_n(&itemP->timesSent, __ATOMIC_RELAXED) == __atomic_load_n(&itemP->lastFlushedSent, __ATOMIC_RELAXED)) &&
        (__atomic_load_n(&itemP->timesFailed, __ATOMIC_RELAXED) == __atomic_load_n(&itemP->lastFlushedFailed, __ATOMIC_RELAXED)))
      continue;                        // nothing moved for this item

    if (snapN == snapCap)
    {
      int   newCap = (snapCap == 0) ? 16 : 2 * snapCap;
      Snap* newV   = (Snap*) corRealloc(snapV, newCap * sizeof(Snap));

      if (newV == NULL)
        break;                         // the rest are flushed next time

      snapV   = newV;
      snapCap = newCap;
    }

    ldSubCacheItemPin(itemP);
    snapV[snapN] = (Snap) { itemP, deltaClaim(&itemP->timesSent, &itemP->lastFlushedSent), deltaClaim(&itemP->timesFailed, &itemP->lastFlushedFailed),
                            __atomic_load_n(&itemP->lastNotification, __ATOMIC_RELAXED),
                            __atomic_load_n(&itemP->lastSuccess, __ATOMIC_RELAXED),
                            __atomic_load_n(&itemP->lastFailure, __ATOMIC_RELAXED) };
    snapN++;
  }
  ldSubCacheUnlock(cacheP);

  int touched = 0;

  for (int i = 0; i < snapN; i++)
  {
    Snap* sP = &snapV[i];
    int   rc = flushFn(tenantP, sP->itemP->subId,
                       sP->dSent, sP->dFailed,
                       sP->lastN, sP->lastS, sP->lastF);
    if (rc == 0)
      touched++;
    else
    {
      __atomic_sub_fetch(&sP->itemP->lastFlushedSent,   sP->dSent,   __ATOMIC_SEQ_CST);
      __atomic_sub_fetch(&sP->itemP->lastFlushedFailed, sP->dFailed, __ATOMIC_SEQ_CST);
    }
    // Not stored: given back, for the next flush

    ldSubCacheItemUnpin(sP->itemP);
  }

  free(snapV);

  return touched;
}



// -----------------------------------------------------------------------------
//
// ldPernotStatsFlush -
//
int ldPernotStatsFlush(void*              tenantP,
                       LdPernotCache*     cacheP,
                       LdSubStatsFlushFn  flushFn)
{
  if (cacheP == NULL)
    return -1;
  if (flushFn == NULL)
    return 0;

  //
  // As ldSubStatsFlush: claim + pin under the rdlock, flush (storage I/O) unlocked, unpin.
  // It walked the cache with no lock while subscriptions were deleted.
  //
  typedef struct { LdPernotItem* itemP; int dSent; int dFailed; uint64_t lastN; uint64_t lastS; uint64_t lastF; } Snap;

  int   snapN   = 0;
  int   snapCap = 0;
  Snap* snapV   = NULL;

  ldPernotCacheRdLock(cacheP);
  for (LdPernotItem* itemP = cacheP->head; itemP != NULL; itemP = itemP->next)
  {
    if ((__atomic_load_n(&itemP->timesSent, __ATOMIC_RELAXED) == __atomic_load_n(&itemP->lastFlushedSent, __ATOMIC_RELAXED)) &&
        (__atomic_load_n(&itemP->timesFailed, __ATOMIC_RELAXED) == __atomic_load_n(&itemP->lastFlushedFailed, __ATOMIC_RELAXED)))
      continue;                        // nothing moved for this item

    if (snapN == snapCap)
    {
      int   newCap = (snapCap == 0) ? 16 : 2 * snapCap;
      Snap* newV   = (Snap*) corRealloc(snapV, newCap * sizeof(Snap));

      if (newV == NULL)
        break;

      snapV   = newV;
      snapCap = newCap;
    }

    ldPernotCacheItemPin(itemP);
    snapV[snapN] = (Snap) { itemP, deltaClaim(&itemP->timesSent, &itemP->lastFlushedSent), deltaClaim(&itemP->timesFailed, &itemP->lastFlushedFailed),
                            __atomic_load_n(&itemP->lastNotification, __ATOMIC_RELAXED),
                            __atomic_load_n(&itemP->lastSuccess, __ATOMIC_RELAXED),
                            __atomic_load_n(&itemP->lastFailure, __ATOMIC_RELAXED) };
    snapN++;
  }
  ldPernotCacheUnlock(cacheP);

  int touched = 0;

  for (int i = 0; i < snapN; i++)
  {
    Snap* sP = &snapV[i];
    int   rc = flushFn(tenantP, sP->itemP->subId,
                       sP->dSent, sP->dFailed,
                       sP->lastN, sP->lastS, sP->lastF);
    if (rc == 0)
      touched++;
    else
    {
      __atomic_sub_fetch(&sP->itemP->lastFlushedSent,   sP->dSent,   __ATOMIC_SEQ_CST);
      __atomic_sub_fetch(&sP->itemP->lastFlushedFailed, sP->dFailed, __ATOMIC_SEQ_CST);
    }

    ldPernotCacheItemUnpin(sP->itemP);
  }

  free(snapV);

  return touched;
}



// -----------------------------------------------------------------------------
//
// ldRegStatsFlush -
//
// Unlike a subscription's, the storage calls are made under the cache's rdlock: a registration PATCH (wrlock) reads the
// stored document, merges and stores it whole - a flush between its read and its write would be overwritten with the
// counters it read. Holding the rdlock keeps the flush out of that window; it holds back only the registration writes
// (create, PATCH, delete), rare, not the forwards, which read the cache under the rdlock too.
//
int ldRegStatsFlush(void* tenantP, LdRegCache* cacheP, LdSubStatsFlushFn flushFn)
{
  if (cacheP == NULL)
    return -1;
  if (flushFn == NULL)
    return 0;

  int written = 0;

  ldRegCacheRdLock(cacheP);
  for (LdRegCacheItem* itemP = cacheP->itemList; itemP != NULL; itemP = itemP->next)
  {
    uint64_t success = __atomic_load_n(&itemP->lastSuccess, __ATOMIC_RELAXED);
    uint64_t failure = __atomic_load_n(&itemP->lastFailure, __ATOMIC_RELAXED);
    uint64_t flushedSuccess = __atomic_load_n(&itemP->lastFlushedSuccess, __ATOMIC_RELAXED);
    uint64_t flushedFailure = __atomic_load_n(&itemP->lastFlushedFailure, __ATOMIC_RELAXED);
    int      dSent   = deltaClaim(&itemP->timesSent,   &itemP->lastFlushedSent);
    int      dFailed = deltaClaim(&itemP->timesFailed, &itemP->lastFlushedFailed);

    if ((dSent == 0) && (dFailed == 0) && (success == flushedSuccess) && (failure == flushedFailure))
      continue;

    if (flushFn(tenantP, itemP->regId, dSent, dFailed, 0,
                (success != flushedSuccess) ? success : 0,
                (failure != flushedFailure) ? failure : 0) != 0)
    {
      // Not stored: given back, for the next flush
      __atomic_sub_fetch(&itemP->lastFlushedSent,   dSent,   __ATOMIC_SEQ_CST);
      __atomic_sub_fetch(&itemP->lastFlushedFailed, dFailed, __ATOMIC_SEQ_CST);
      continue;
    }

    __atomic_store_n(&itemP->lastFlushedSuccess, success, __ATOMIC_RELAXED);
    __atomic_store_n(&itemP->lastFlushedFailure, failure, __ATOMIC_RELAXED);
    written++;
  }
  ldRegCacheUnlock(cacheP);

  return written;
}
