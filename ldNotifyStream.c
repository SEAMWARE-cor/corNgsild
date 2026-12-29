//
// FILE            ldNotifyStream.c
//
// AUTHOR          Ken Zangelin
//
// Copyright 2026 Seamware
// SPDX-License-Identifier: Apache-2.0
//
#include <stdbool.h>                                     // bool
#include <stddef.h>                                      // NULL
#include <string.h>                                      // strcmp

#include "corNgsild/LdSubCache.h"                        // LdSubCache, LdSubCacheItem
#include "corNgsild/ldSubCache.h"                        // ldSubCacheRdLock, ldSubCacheItemLookup
#include "corNgsild/CorNgsild.h"                         // corNgsild
#include "corNgsild/ldNotifyStatsHook.h"                 // ldNotifyStatsHookInvoke
#include "corNgsild/ldNotifyStream.h"                    // Own interface

#if COR_WITH_EVENT_STREAM
// -----------------------------------------------------------------------------
//
// The application's hook - set once at startup, read by every notifying thread after that
//
static LdNotifyStreamPut streamPut = NULL;



// -----------------------------------------------------------------------------
//
// ldNotifyStreamSet -
//
void ldNotifyStreamSet(LdNotifyStreamPut putFn)
{
  streamPut = putFn;
}



// -----------------------------------------------------------------------------
//
// ldNotifyIsEventStream -
//
bool ldNotifyIsEventStream(const char* uri)
{
  return (uri != NULL) && (strcmp(uri, "urn:ngsi-ld:self") == 0);
}



// -----------------------------------------------------------------------------
//
// ldNotifyStreamOn -
//
bool ldNotifyStreamOn(void)
{
  return streamPut != NULL;
}



// -----------------------------------------------------------------------------
//
// ldNotifyStreamHand -
//
bool ldNotifyStreamHand(void* tenantP, const char* subId, bool csrSub, const char* json)
{
  return (streamPut != NULL) && (streamPut(tenantP, subId, csrSub, json) == true);
}



// -----------------------------------------------------------------------------
//
// ldNotifyStreamPut -
//
// Kept: nothing is counted yet - the stream counts it when it writes it (ldNotifyStreamSent). Not kept:
// a failure, with its cooldown, as for any binding.
//
void ldNotifyStreamPut(LdSubCacheItem* itemP, bool csrSub, const char* json, uint64_t now)
{
  if (ldNotifyStreamHand(corNgsild.tenantP, itemP->subId, csrSub, json) == true)
    return;

  __atomic_add_fetch(&itemP->timesSent, 1, __ATOMIC_RELAXED);      // several threads notify the same subscription
  __atomic_add_fetch(&itemP->timesFailed, 1, __ATOMIC_RELAXED);
  __atomic_store_n(&itemP->lastNotification, now, __ATOMIC_RELAXED);
  __atomic_store_n(&itemP->lastFailure, now, __ATOMIC_RELAXED);

  ldNotifyStatsHookInvoke(csrSub, false);
}



// -----------------------------------------------------------------------------
//
// ldNotifyStreamSent -
//
void ldNotifyStreamSent(LdSubCache* cacheP, const char* subId, bool csrSub, int n, uint64_t when)
{
  if ((cacheP == NULL) || (n <= 0))
    return;

  ldSubCacheRdLock(cacheP);

  LdSubCacheItem* itemP = ldSubCacheItemLookup(cacheP, subId);

  if (itemP != NULL)
  {
    __atomic_add_fetch(&itemP->timesSent, n, __ATOMIC_RELAXED);
    __atomic_store_n(&itemP->lastNotification, when, __ATOMIC_RELAXED);
    __atomic_store_n(&itemP->lastSuccess, when, __ATOMIC_RELAXED);
  }

  ldSubCacheUnlock(cacheP);

  for (int i = 0; i < n; i++)
    ldNotifyStatsHookInvoke(csrSub, true);
}
#endif
