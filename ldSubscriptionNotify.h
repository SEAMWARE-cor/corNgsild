#ifndef CORNGSILD_LDSUBSCRIPTIONNOTIFY_H_
#define CORNGSILD_LDSUBSCRIPTIONNOTIFY_H_

//
// FILE            ldSubscriptionNotify.h
//
// AUTHOR          Ken Zangelin
//
// Copyright 2026 Seamware
// SPDX-License-Identifier: Apache-2.0
//
// Subscription matching and notification delivery.
//
// The service routine defers work via ldNotifyDefer(); after the HTTP
// response has been sent, the post-response hook calls
// ldSubscriptionNotifyBatch() which matches every deferred entry
// against every subscription in the cache, then emits one notification
// per sub — whose `data[]` array carries every matched entity in the
// order they were deferred.
//
#include "corNgsild/ldTenantCaches.h"                   // LdTenantCachesFn
#include <stdbool.h>
#include <stdint.h>                                    // uint64_t
#include <string.h>                                    // strcmp (for inline helpers)

#include "corAlloc/CorAlloc.h"                       // CorAlloc
#include "corTree/CorNode.h"

#include "corNgsild/ldEntityMerge.h"                    // LdMergeReport
#include "corNgsild/LdSubCache.h"                       // LdSubCache



// -----------------------------------------------------------------------------
//
// LdNotifyOp - the type of entity operation that triggered the notification
//
typedef enum LdNotifyOp
{
  LdNotifyEntityCreate,
  LdNotifyEntityUpdate,
  LdNotifyEntityDelete
} LdNotifyOp;



// -----------------------------------------------------------------------------
//
// LdTrigger - bitmask for notificationTrigger
//
#define LD_TRIGGER_ENTITY_CREATED     0x01
#define LD_TRIGGER_ENTITY_UPDATED     0x02
#define LD_TRIGGER_ENTITY_DELETED     0x04
#define LD_TRIGGER_ATTR_CREATED       0x08
#define LD_TRIGGER_ATTR_MODIFIED      0x10
#define LD_TRIGGER_ATTR_DELETED       0x20

// Default per § 5.2.6.5.2: attributeCreated + attributeUpdated only.
#define LD_TRIGGER_DEFAULT            (LD_TRIGGER_ATTR_CREATED | LD_TRIGGER_ATTR_MODIFIED)



// -----------------------------------------------------------------------------
//
// ldTriggerFromString - convert a trigger string to bitmask value (0 if unknown)
//
static inline int ldTriggerFromString(const char* s)
{
  if (strcmp(s, "entityCreated")    == 0) return LD_TRIGGER_ENTITY_CREATED;
  if (strcmp(s, "entityUpdated")    == 0) return LD_TRIGGER_ENTITY_UPDATED;
  if (strcmp(s, "entityDeleted")    == 0) return LD_TRIGGER_ENTITY_DELETED;
  if (strcmp(s, "attributeCreated") == 0) return LD_TRIGGER_ATTR_CREATED;
  if (strcmp(s, "attributeUpdated") == 0) return LD_TRIGGER_ATTR_MODIFIED;  // spec says "Updated", report says "Modified"
  if (strcmp(s, "attributeDeleted") == 0) return LD_TRIGGER_ATTR_DELETED;
  return 0;
}



// -----------------------------------------------------------------------------
//
// ldTriggerFromReport - convert a merge report reason to bitmask value
//
static inline int ldTriggerFromReport(const char* reason)
{
  if (strcmp(reason, "attributeCreated")  == 0) return LD_TRIGGER_ATTR_CREATED;
  if (strcmp(reason, "attributeModified") == 0) return LD_TRIGGER_ATTR_MODIFIED;
  if (strcmp(reason, "attributeDeleted")  == 0) return LD_TRIGGER_ATTR_DELETED;
  return 0;
}



// -----------------------------------------------------------------------------
//
// LdNotifyPendingEntry - one entity change captured for later sub dispatch.
//
// Populated by ldNotifyDefer(), consumed by ldSubscriptionNotifyBatch().
// entityP must live until the post-response hook runs (request arena).
// `report` is copied by value so callers can let their LdMergeReport go
// out of scope after the defer call.
//
typedef struct LdNotifyPendingEntry
{
  CorNode*       entityP;
  LdNotifyOp     op;
  bool           hasReport;
  LdMergeReport  report;
  int            reasonsMask;   // OR of LD_TRIGGER_ATTR_* for report.changes — computed
                                // once at defer time so the per-sub trigger check is a
                                // single AND (subs × changes strcmps otherwise)
  uint64_t       deletedAtNs;    // epoch-ns when op == LdNotifyEntityDelete; 0 otherwise
  unsigned char* changeLevelV;   // the LdNotifyOn level of each of report.changes, in order (ldNotifyChangeLevel) -
                                 // computed (request arena) when the first subscription with a notifyOn asks; NULL before
  bool           forced;         // NGSIv2's options=forcedUpdate (corNgsild.forcedUpdate at defer time): an update that
                                 // notifies as a change whatever it changed
} LdNotifyPendingEntry;



// -----------------------------------------------------------------------------
//
// ldSubscriptionNotifyBatch - match pending entries against every sub and
// emit one notification per sub with data[] of its matches.
//
// For each subscription in cacheP:
//   - run the per-sub static checks (status / expiration / throttling) once;
//   - walk pendingV, applying per-entry matching (trigger, entities, watchedAttrs,
//     scopeQ, q, geoQ) using each entry's own op + merge report;
//   - if any match, collect them in encounter-order and emit ONE HTTP
//     notification whose data[] carries the per-entry transformed entities.
//
// pendingN == 1 is the single-entity case — still valid, produces the same
// notification shape as the pre-batch implementation (one data[] of one).
//
// -----------------------------------------------------------------------------
//
// LdNotifyFilterHook - the broker's last word on a notification's entities (its auth plugin): every entity
// of 'dataArrayP' - the notification's data, the linked entities of a join included - the subscriber may
// not read is removed (kaP: the arena the notification is built in). A notification left with none is not
// sent. While a hook is set, join=inline is not done (its nested entities could not be decided one by one).
// NULL (the default): every entity goes out.
//
typedef void (*LdNotifyFilterHook)(void* tenantP, const char* subId, CorNode* dataArrayP, CorAlloc* kaP);

extern LdNotifyFilterHook ldNotifyFilterHook;



// -----------------------------------------------------------------------------
//
// LdSubStatusHook - the broker stores the status corNgsild gave a subscription itself (itemP->status): stopped
// (LdSubStatusStopped, x-ngsiv2-maxFailsLimit reached) or paused (LdSubStatusPaused, oneshot notified) - isActive false
// and the status in its stored document. tenantP: the tenant notifying.
// NULL: not stored - the subscription is notified again after a restart.
//
typedef void (*LdSubStatusHook)(LdSubCacheItem* itemP, void* tenantP);

extern LdSubStatusHook ldSubStatusHook;



// -----------------------------------------------------------------------------
//
// ldSubscriptionNotifyBatch -
//
extern void ldSubscriptionNotifyBatch(LdSubCache*           cacheP,
                                      LdNotifyPendingEntry* pendingV,
                                      int                   pendingN);



// -----------------------------------------------------------------------------
//
// ldSubscriptionNotifyAssembled - notify one (pinned) subscription of entities the broker assembled from every
// source (split entities, storage shape): its q, geoQ and scopeQ applied, rendered as its own notification.
// Returns the number of entities notified.
//
extern int ldSubscriptionNotifyAssembled(LdSubCache* cacheP, LdSubCacheItem* itemP, CorNode** entityV, int entityN);



// -----------------------------------------------------------------------------
//
// LdNotificationText / ldNotificationText - a notification of itemP with the entities of entityArrayP, as text
//
// The entities are as stored, and all of them are the subscription's: no filter is applied but ldNotifyFilterHook. For a sender
// of its own - the periodic subscriptions' (ldPernotLoop). Everything is allocated in corRest.kalloc. corNgsild.tenantP is the
// subscription's tenant. Returns false when no entity is left to notify.
//
typedef struct LdNotificationText
{
  const char* body;
  const char* contentType;
  const char* link;          // the Link header of the @context (NULL: none)
  bool        ctxInBody;     // the @context is in the body: no Link header over HTTP
  const char* format;        // the Ngsild-Attribute-Format header (NULL: none, the default format)
} LdNotificationText;

extern bool ldNotificationText(LdSubCacheItem* itemP, CorNode* entityArrayP, LdNotificationText* textP);



// -----------------------------------------------------------------------------
//
// ldSubscriptionUpdateMayMatch - could an update of the entity notify any subscription
//
// What a PATCH knows before it reads the entity back: its id, its type and the change report. The
// checks of ldSubscriptionNotifyBatch that need nothing more - status, trigger, entities, watched
// attributes - and nothing else: a subscription with a scopeQ, a q or a geoQ that passes them may
// match (those need the entity, and are checked on it by the batch). false: no subscription can be
// notified, the entity need not be read for one.
//
// entityTypeP: the entity's "type" as the store holds it (expanded, string or array).
//
extern bool ldSubscriptionUpdateMayMatch(LdSubCache* cacheP, const char* entityId, CorNode* entityTypeP, LdMergeReport* reportP);



// -----------------------------------------------------------------------------
//
// LdThrottleRetrieveFunc - broker hook: retrieve one entity (storage shape) by
// id for the throttle flush, from the subscription's tenant. The lib has no DB
// access; the broker supplies this. allocP is the flush scratch allocator.
// Returns NULL if the entity is gone.
//
typedef CorNode* (*LdThrottleRetrieveFunc)(void* tenantP, const char* entityId, void* allocP);



// -----------------------------------------------------------------------------
//
// ldThrottleFlushStart - register the § 5.2.6.5.2 throttling coalesce-to-latest
// flush with the periodic loop. cachesFn walks every tenant's caches (see
// ldTenantCaches.h); retrieveFn re-queries an entity's latest state at flush time.
//
extern void ldThrottleFlushStart(LdTenantCachesFn cachesFn, LdThrottleRetrieveFunc retrieveFn);

#endif  // CORNGSILD_LDSUBSCRIPTIONNOTIFY_H_
