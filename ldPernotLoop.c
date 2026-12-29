//
// FILE            ldPernotLoop.c
//
// AUTHOR          Ken Zangelin
//
// Copyright 2026 Seamware
// SPDX-License-Identifier: Apache-2.0
//
#include <stdbool.h>                                   // bool
#include <stdint.h>                                    // uint64_t
#include <string.h>                                    // strlen

#include "corAlloc/CorAlloc.h"                         // CorAlloc, corAlloc
#include "corTree/CorNode.h"                           // CorNode
#include "corRest/corRestClient.h"                       // CorRestClientRequest, corRestClientSend

#include "corNgsild/CorNgsild.h"                         // ldDefaultCooldownNs, corNgsild
#include "corNgsild/ldTenantHeader.h"                    // ldTenantHeaderAdd, ldSnapshotHeaderAdd
#include "corNgsild/ldReceiverInfoHeaders.h"             // ldReceiverInfoHeadersAdd
#include "corNgsild/ldPernotCache.h"                     // ldPernotCacheRdLock, ldPernotCacheItemPin
#include "corNgsild/LdPernotCache.h"                     // LdPernotCache, LdPernotItem
#include "corNgsild/ldPeriodicLoop.h"                    // ldPeriodicLoopRegister
#include "corNgsild/ldSubscriptionNotify.h"              // ldNotificationText
#include "corNgsild/ldNotifyStream.h"                    // ldNotifyIsEventStream, ldNotifyStreamHand
#include "corNgsild/ldNotifyTransport.h"                 // ldNotifyIsHttp, ldNotifyTransportSend
#include "corNgsild/ldPernotLoop.h"                     // Own interface



static LdPernotCachesFn    loopCachesFn = NULL;
static LdPernotQueryFunc   loopQueryFn  = NULL;



// -----------------------------------------------------------------------------
//
// PernotSent - what became of a periodic notification
//
typedef enum PernotSent
{
  PernotNothing,           // no entity left that the subscriber may read: not sent
  PernotOk,
  PernotFailed
} PernotSent;



// -----------------------------------------------------------------------------
//
// pernotSendNotification - build + send a periodic notification for one sub
//
// Rendered as a change-driven notification of the same subscription is (ldNotificationText): format, attributes, pick, omit,
// datasetId, lang, sysAttrs, join, the media type and the @context. Allocated in the arenas of the engine's thread, which
// resets them before the next tick.
//
static PernotSent pernotSendNotification(LdPernotItem* itemP, CorNode* entityArray, CorAlloc* kaP)
{
  if ((itemP->endpointUri == NULL) || (itemP->subP == NULL))
    return PernotFailed;

  LdNotificationText text;

  corNgsild.tenantP    = itemP->tenantP;
  corNgsild.tenantName = itemP->tenantName;

  if (ldNotificationText(itemP->subP, entityArray, &text) == false)
    return PernotNothing;

#if COR_WITH_EVENT_STREAM
  // urn:ngsi-ld:self: the Notification to the stream (ldNotifyStream.h)
  if (ldNotifyIsEventStream(itemP->endpointUri))
    return ldNotifyStreamHand(itemP->tenantP, itemP->subId, false, text.body) ? PernotOk : PernotFailed;
#endif

  //
  // Anything but HTTP (§ 7 - mqtt[s]://, a transport's connection) - delivered by the transport the
  // application installed for the scheme, as for a change-driven Subscription (ldSubscriptionNotify)
  //
  if (ldNotifyIsHttp(itemP->endpointUri) == false)
  {
    bool ok = ldNotifyTransportSend(itemP->endpointUri, text.body, text.contentType, text.link, itemP->receiverInfo, itemP->notifierInfo);
    return ok ? PernotOk : PernotFailed;
  }

  // Send via HTTP
  CorRestClientRequest  req;
  CorRestClientResponse resp;

  corRestClientRequestInit(&req, CorVerbPost, itemP->endpointUri, kaP);
  corRestClientRequestHeader(&req, "Content-Type", text.contentType);
  ldTenantHeaderAdd(&req, itemP->tenantName);
  ldSnapshotHeaderAdd(&req, corNgsild.snapshotId);   // the visited cache's Snapshot - set by the broker's visitor

  if (text.format != NULL)
    corRestClientRequestHeader(&req, "Ngsild-Attribute-Format", text.format);

  if ((text.link != NULL) && (text.ctxInBody == false))
    corRestClientRequestHeader(&req, "Link", text.link);

  // § 5.2.6.6.1 endpoint.receiverInfo (ldReceiverInfoHeaders.h) - a periodic tick has no triggering request
  ldReceiverInfoHeadersAdd(&req, itemP->receiverInfo, false);

  corRestClientRequestBody(&req, text.body, strlen(text.body));
  // § 5.2.6.6.1 endpoint.timeout — per-sub override; default 10s
  int reqTmoMs = (itemP->timeoutMs > 0) ? itemP->timeoutMs : 10000;
  corRestClientRequestTimeout(&req, 5000, reqTmoMs);

  int  rc = corRestClientSend(&req, &resp);
  bool ok = (rc == 0) && (resp.statusCode >= 200) && (resp.statusCode < 300);

  corRestClientResponseCleanup(&resp);
  corRestClientRequestCleanup(&req);     // the header vector, malloc'd when receiverInfo made it outgrow the inline one

  return ok ? PernotOk : PernotFailed;
}



// -----------------------------------------------------------------------------
//
// pernotTickCache - one tenant's cache: fires any due item (called from pernotTick, once per
// second, for every tenant). `kaP` is scratch from the engine; reset before every tick.
//
static void pernotTickOne(LdPernotItem* itemP, uint64_t now, CorAlloc* kaP);

static void pernotTickCache(LdPernotCache* cacheP, uint64_t now, CorAlloc* kaP)
{
  if (cacheP == NULL || loopQueryFn == NULL) return;

  //
  // This walked the cache with no lock at all, and kept each item across a database query and
  // an HTTP send (up to 10 s) - while a DELETE /subscriptions, or the HA thread, freed it. Now:
  // under the rdlock, the due items are picked and PINNED; the query and the send run unlocked;
  // then unpin. A removed item stays alive until its last unpin.
  //
  int            dueN = 0;
  int            cap  = 0;
  LdPernotItem** dueV = NULL;

  ldPernotCacheRdLock(cacheP);
  for (LdPernotItem* itemP = cacheP->head; itemP != NULL; itemP = itemP->next)
  {
    if (dueN == cap)
    {
      int            newCap = (cap == 0) ? 16 : 2 * cap;
      LdPernotItem** newV   = (LdPernotItem**) corAlloc(kaP, newCap * sizeof(LdPernotItem*));

      if (newV == NULL)
        break;                   // the rest next tick

      for (int i = 0; i < dueN; i++) newV[i] = dueV[i];
      dueV = newV;
      cap  = newCap;
    }

    ldPernotCacheItemPin(itemP);
    dueV[dueN++] = itemP;
  }
  ldPernotCacheUnlock(cacheP);

  for (int d = 0; d < dueN; d++)
  {
    LdPernotItem* itemP = dueV[d];

    pernotTickOne(itemP, now, kaP);
    ldPernotCacheItemUnpin(itemP);
  }
}



// -----------------------------------------------------------------------------
//
// pernotTickOne - one (pinned) item: due? then query and notify
//
static void pernotTickOne(LdPernotItem* itemP, uint64_t now, CorAlloc* kaP)
{
  if (itemP->state == LdPernotPaused || itemP->state == LdPernotExpired)
    return;

  if (itemP->expiresAt > 0 && itemP->expiresAt <= now)
  {
    itemP->state = LdPernotExpired;
    return;
  }

  if (itemP->state == LdPernotErroneous)
  {
    // § 5.2.6.6.1 endpoint.cooldown (else --cooldownMillis) — minimum delay before retrying after a failure.
    // A PATCH ends it: a failure before the subscription's modifiedAt (only a PATCH bumps it) counts not
    uint64_t cool = (itemP->cooldownNs != 0) ? itemP->cooldownNs : ldDefaultCooldownNs;
    if ((itemP->lastFailure >= itemP->modifiedAt) && ((itemP->lastFailure > now) || (now - itemP->lastFailure < cool)))
      return;
    itemP->state = LdPernotActive;
  }

  uint64_t intervalNs = (uint64_t) itemP->timeInterval * 1000000000ULL;
  uint64_t last       = (itemP->lastCheck > itemP->lastNotification) ? itemP->lastCheck : itemP->lastNotification;
  if (last + intervalNs > now)
    return;

  // Atomic: a PATCH takes them over, a GET shows them, the statistics are flushed - from other threads
  __atomic_store_n(&itemP->lastCheck, now, __ATOMIC_RELAXED);

  CorNode*   entityArray = loopQueryFn(itemP->tenantP, itemP, kaP);
  PernotSent sent        = PernotNothing;

  if (entityArray != NULL && entityArray->value.head != NULL)
    sent = pernotSendNotification(itemP, entityArray, kaP);

  if (sent == PernotNothing)
  {
    __atomic_add_fetch(&itemP->noMatch, 1, __ATOMIC_RELAXED);              // § 10.5.7: no matching Entities, no Notification - and none counted
    return;
  }

  __atomic_store_n(&itemP->lastNotification, now, __ATOMIC_RELAXED);
  __atomic_add_fetch(&itemP->timesSent, 1, __ATOMIC_RELAXED);

  if (sent == PernotOk)
    __atomic_store_n(&itemP->lastSuccess, now, __ATOMIC_RELAXED);
  else
  {
    // § 5.2.6.6.1: "Once a failure has occurred" - the first failure starts the cooldown
    __atomic_add_fetch(&itemP->timesFailed, 1, __ATOMIC_RELAXED);
    __atomic_store_n(&itemP->lastFailure, now, __ATOMIC_RELAXED);
    itemP->state       = LdPernotErroneous;
  }
}



// -----------------------------------------------------------------------------
//
// ldPernotLoopStart / ldPernotLoopStop -
//
// Now thin wrappers: register the pernot tick with the shared engine,
// store the cacheP + query callback. The thread itself comes from the
// engine, started by the broker app once at boot via ldPeriodicLoopStart.
//
// Stop is a no-op — the engine outlives any single consumer.
//
typedef struct { uint64_t now; CorAlloc* kaP; } TickArg;

static void tickVisit(LdPernotCache* cacheP, void* arg)
{
  TickArg* tP = (TickArg*) arg;
  pernotTickCache(cacheP, tP->now, tP->kaP);
}

//
// pernotTick - the engine's tick: every tenant's cache
//
static void pernotTick(void* ctx, uint64_t now, CorAlloc* kaP)
{
  (void) ctx;

  if (loopCachesFn == NULL)
    return;

  TickArg arg = { now, kaP };
  loopCachesFn(tickVisit, &arg);
}



void ldPernotLoopStart(LdPernotCachesFn cachesFn, LdPernotQueryFunc queryFn)
{
  loopCachesFn = cachesFn;
  loopQueryFn  = queryFn;
  ldPeriodicLoopRegister(pernotTick, NULL);
}



void ldPernotLoopStop(void)
{
  // Engine shutdown is owned by the broker app via ldPeriodicLoopStop.
}
