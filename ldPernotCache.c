//
// FILE            ldPernotCache.c
//
// AUTHOR          Ken Zangelin
//
// Copyright 2026 Seamware
// SPDX-License-Identifier: Apache-2.0
//
#include <regex.h>                                     // regex_t, regcomp, regfree
#include <stdio.h>                                     // snprintf
#include <limits.h>                                    // INT_MAX
#include <stdlib.h>                                    // calloc, malloc, free
#include <string.h>                                    // strcmp, strdup

#include "corBase/corMemory.h"                         // corMalloc, corCalloc, corStrdup
#include "corAlloc/CorAlloc.h"                         // CorAlloc, corAlloc
#include "corAlloc/corAllocBufferInit.h"               // corAllocBufferInit
#include "corAlloc/corAllocBufferReset.h"              // corAllocBufferReset
#include "corAlloc/corAlloc.h"                         // corAlloc
#include "corJson/corJsonRender.h"                     // corJsonFastRender
#include "corJson/corJsonRenderSize.h"                 // corJsonFastRenderSize
#include "corJsonld/corLdExpand.h"                       // corLdExpand, corLdAlreadyExpanded
#include "corTree/CorNode.h"                           // CorNode
#include "corTree/corTreeLookup.h"                     // corTreeLookup
#include "corTree/corTreeClone.h"                      // corTreeClone
#include "corTree/corTreeBuilder.h"                    // corTreeChildRemove
#include "corTree/corTreeFree.h"                       // corTreeFree

#include "corNgsild/LdVocab.h"                          // LD_VOCAB_*
#include "corNgsild/LdPernotCache.h"                    // LdPernotCache, LdPernotItem
#include "corNgsild/ldSubCache.h"                      // ldSubContext, ldSubCacheItemBuild
#include "corNgsild/ldPernotCache.h"                    // Own interface
#include "corNgsild/ldCheckDateTime.h"                  // ldIsoToNanoseconds
#include "corNgsild/ldQParse.h"                         // ldQParse
#include "corNgsild/LdScopeExpr.h"                      // ldScopeExprParseStored
#include "corNgsild/LdGeoRel.h"                         // ldGeoRelParse
#include "corNgsild/ldGeopropertyAny.h"                 // ldGeopropertyAny
#include "corNgsild/ldTypes.h"                          // ldFormatIsV2



// -----------------------------------------------------------------------------
//
// stringArrayExtract - build NULL-terminated string array from a CorArray of strings
//
static char** stringArrayExtract(CorNode* arrayP)
{
  if (arrayP == NULL || arrayP->type != CorArray)
    return NULL;

  int count = 0;
  for (CorNode* p = arrayP->value.head; p != NULL; p = p->next)
    if (p->type == CorString) count++;
  if (count == 0)
    return NULL;

  char** v = (char**) corMalloc((count + 1) * sizeof(char*));
  int ix = 0;
  for (CorNode* p = arrayP->value.head; p != NULL; p = p->next)
    if (p->type == CorString)
      v[ix++] = p->value.s;
  v[ix] = NULL;
  return v;
}



// -----------------------------------------------------------------------------
//
// entitySelectorsExtractPernot - same as ldSubCache's but local
//
static LdSubEntitySelector* entitySelectorsExtractPernot(CorNode* entitiesP)
{
  if (entitiesP == NULL || entitiesP->type != CorArray)
    return NULL;

  LdSubEntitySelector* head = NULL;
  LdSubEntitySelector* tail = NULL;

  for (CorNode* entP = entitiesP->value.head; entP != NULL; entP = entP->next)
  {
    if (entP->type != CorObject) continue;

    CorNode* typeP     = corTreeLookup(entP, "type");
    CorNode* idP       = corTreeLookup(entP, "id");
    CorNode* idPatternP = corTreeLookup(entP, "idPattern");

    LdSubEntitySelector* esP = (LdSubEntitySelector*) corCalloc(1, sizeof(LdSubEntitySelector));
    esP->type = (typeP != NULL && typeP->type == CorString) ? typeP->value.s : NULL;
    esP->id   = (idP   != NULL && idP->type   == CorString) ? idP->value.s  : NULL;

    if (idPatternP != NULL && idPatternP->type == CorString)
    {
      LdSubIdPattern* ripP = (LdSubIdPattern*) corCalloc(1, sizeof(LdSubIdPattern));
      if (regcomp(&ripP->regex, idPatternP->value.s, REG_EXTENDED | REG_NOSUB) == 0)
        esP->idPatternList = ripP;
      else
        free(ripP);
    }

    if (tail == NULL) head = esP;
    else              tail->next = esP;
    tail = esP;
  }
  return head;
}



// -----------------------------------------------------------------------------
//
// entitySelectorsFree -
//
static void entitySelectorsFree(LdSubEntitySelector* head)
{
  while (head != NULL)
  {
    LdSubEntitySelector* next = head->next;
    for (LdSubIdPattern* ripP = head->idPatternList; ripP != NULL; )
    {
      LdSubIdPattern* nextR = ripP->next;
      regfree(&ripP->regex);
      free(ripP);
      ripP = nextR;
    }
    free(head);
    head = next;
  }
}



// -----------------------------------------------------------------------------
//
// itemFree - everything an item owns, and the item
//
static void itemFree(LdPernotItem* p)
{
  if (p->subP != NULL) ldSubCacheItemFree(p->subP);
  corAllocBufferReset(&p->alloc, false);   // q, scopeQ, geoQ - and what subP parsed
  free(p->subId);
  if (p->subTree)     corTreeFree(p->subTree);
  entitySelectorsFree(p->entitySelectors);
  if (p->notifAttrsV) free(p->notifAttrsV);
  if (p->datasetIdV)  free(p->datasetIdV);
  free(p);
}



// -----------------------------------------------------------------------------
//
// reapRetired - free the removed items nobody has pinned any more (caller holds the wrlock)
//
static void reapRetired(LdPernotCache* cacheP)
{
  LdPernotItem* p    = cacheP->retiredList;
  LdPernotItem* prev = NULL;

  while (p != NULL)
  {
    LdPernotItem* next = p->next;

    if (__atomic_load_n(&p->refCount, __ATOMIC_SEQ_CST) == 0)
    {
      if (prev == NULL) cacheP->retiredList = next;
      else              prev->next          = next;
      itemFree(p);
    }
    else
      prev = p;

    p = next;
  }
}



// -----------------------------------------------------------------------------
//
// Locking and pinning - see ldPernotCache.h
//
void ldPernotCacheRdLock(LdPernotCache* cacheP)  { if (cacheP != NULL) pthread_rwlock_rdlock(&cacheP->lock); }
void ldPernotCacheUnlock(LdPernotCache* cacheP)  { if (cacheP != NULL) pthread_rwlock_unlock(&cacheP->lock); }
void ldPernotCacheItemPin(LdPernotItem* itemP)   { if (itemP != NULL) __atomic_add_fetch(&itemP->refCount, 1, __ATOMIC_SEQ_CST); }
void ldPernotCacheItemUnpin(LdPernotItem* itemP) { if (itemP != NULL) __atomic_sub_fetch(&itemP->refCount, 1, __ATOMIC_SEQ_CST); }

LdPernotItem* ldPernotCacheItemLookupPinned(LdPernotCache* cacheP, const char* subId)
{
  if (cacheP == NULL)
    return NULL;

  pthread_rwlock_rdlock(&cacheP->lock);
  LdPernotItem* itemP = ldPernotCacheItemLookup(cacheP, subId);
  if (itemP != NULL)
    ldPernotCacheItemPin(itemP);
  pthread_rwlock_unlock(&cacheP->lock);

  return itemP;
}



// ldPernotCacheCreate
LdPernotCache* ldPernotCacheCreate(void)
{
  LdPernotCache* cacheP = (LdPernotCache*) corCalloc(1, sizeof(LdPernotCache));
  if (cacheP == NULL)
    return NULL;
  pthread_rwlock_init(&cacheP->lock, NULL);
  corAllocBufferInit(&cacheP->alloc, cacheP->allocBuf, sizeof(cacheP->allocBuf), 4096, NULL, "pernot-cache");
  return cacheP;
}



// ldPernotCacheItemAdd
static LdPernotItem* itemBuild(CorNode* subTree, void* tenantP, const char* tenantName)
{
  LdPernotItem* itemP = (LdPernotItem*) corCalloc(1, sizeof(LdPernotItem));
  if (itemP == NULL)
    return NULL;

  corAllocBufferInit(&itemP->alloc, itemP->allocBuf, sizeof(itemP->allocBuf), 4096, NULL, "pernot-item");

  CorNode* idP = corTreeLookup(subTree, "id");
  itemP->subId   = (idP != NULL && idP->type == CorString) ? corStrdup(idP->value.s) : NULL;
  itemP->subTree = corTreeClone(NULL, subTree);

  // timeInterval
  CorNode* tiP = corTreeLookup(itemP->subTree, "timeInterval");
  if (tiP != NULL && (tiP->type == CorInt || tiP->type == CorFloat))
  {
    double seconds = (tiP->type == CorInt) ? (double) tiP->value.i : tiP->value.f;

    if (seconds >= INT_MAX)
      itemP->timeInterval = INT_MAX;
    else if (seconds > 0)
      itemP->timeInterval = (int) seconds + ((seconds > (int) seconds) ? 1 : 0);
  }

  // Entity selectors
  CorNode* entitiesP = corTreeLookup(itemP->subTree, LD_VOCAB_ENTITIES);
  itemP->entitySelectors = entitySelectorsExtractPernot(entitiesP);

  // Notification attrs + datasetId
  CorNode* notifP    = corTreeLookup(itemP->subTree, LD_VOCAB_NOTIFICATION);
  CorNode* notifAttrs = (notifP != NULL) ? corTreeLookup(notifP, LD_VOCAB_ATTRIBUTES) : NULL;
  itemP->notifAttrsV = stringArrayExtract(notifAttrs);

  CorNode* datasetIdP = corTreeLookup(itemP->subTree, LD_VOCAB_DATASET_ID);
  itemP->datasetIdV  = stringArrayExtract(datasetIdP);

  //
  // q, scopeQ, geoQ - parsed HERE, from the stored tree, as the subscription cache does. q was
  // taken from the caller instead, and no caller had one to give (the create path's lookup never
  // found it, the startup and HA loads passed NULL); scopeQ and geoQ were TODOs. All three were
  // ignored: a periodic subscription notified every entity of its types.
  //
  CorNode* qP = corTreeLookup(itemP->subTree, "q");
  if (qP != NULL && qP->type == CorString)
    itemP->qExpr = ldQParseStored(qP->value.s, &itemP->alloc);   // stored resolved - nothing expanded again

  CorNode* scopeQP = corTreeLookup(itemP->subTree, "scopeQ");
  if (scopeQP != NULL && scopeQP->type == CorString)
    itemP->scopeExpr = ldScopeExprParseStored(scopeQP->value.s, &itemP->alloc);

  CorNode* geoQP = corTreeLookup(itemP->subTree, "geoQ");
  if (geoQP != NULL && geoQP->type == CorObject)
  {
    CorNode* georelP  = corTreeLookup(geoQP, "georel");
    CorNode* geomP    = corTreeLookup(geoQP, "geometry");
    CorNode* coordsP  = corTreeLookup(geoQP, "coordinates");
    CorNode* geopropP = corTreeLookup(geoQP, "geoproperty");

    if (georelP != NULL && georelP->type == CorString)
      itemP->geoRel = ldGeoRelParse(georelP->value.s, &itemP->alloc);

    if (geomP != NULL && geomP->type == CorString)
      itemP->geoGeometry = geomP->value.s;                  // in subTree - lives with the item

    if (coordsP != NULL && coordsP->type == CorString)
      itemP->geoCoordinates = coordsP->value.s;
    else if (coordsP != NULL && coordsP->type == CorArray)
    {
      // GeoJSON form ([[[lon,lat],...]]) - the query wants the JSON-array string
      int   len = corJsonFastRenderSize(coordsP) + 1;
      char* buf = (char*) corAlloc(&itemP->alloc, len);
      if (buf != NULL)
      {
        corJsonFastRender(coordsP, buf);
        itemP->geoCoordinates = buf;
      }
    }

    if (geopropP != NULL && geopropP->type == CorString)
      itemP->geoProperty = ((ldGeopropertyAny(geopropP->value.s) == true) || corLdAlreadyExpanded(geopropP->value.s))   // "*": any GeoProperty
                           ? geopropP->value.s
                           : corLdExpand(ldSubContext(itemP->subTree, &itemP->alloc), geopropP->value.s, &itemP->alloc, NULL, NULL);
    else
    {
      //
      // The default, spelled the way the store spells it: as GET /entities computes it - through
      // the core context, which rewrites its own terms to their short names. The literal IRI this
      // used to be matches no stored attribute, so a geoQ without geoproperty matched nothing.
      //
      itemP->geoProperty = corLdExpand(NULL, "location", &itemP->alloc, NULL, NULL);
    }
  }

  // Notification endpoint
  CorNode* endpointP = (notifP != NULL) ? corTreeLookup(notifP, LD_VOCAB_ENDPOINT) : NULL;
  CorNode* uriP     = (endpointP != NULL) ? corTreeLookup(endpointP, LD_VOCAB_URI) : NULL;
  itemP->endpointUri = (uriP != NULL && uriP->type == CorString) ? uriP->value.s : NULL;

  // § 5.2.6.6.1 endpoint.cooldown — minimum ms before retrying after failure.
  CorNode* coolP = (endpointP != NULL) ? corTreeLookup(endpointP, "cooldown") : NULL;
  if (coolP != NULL && (coolP->type == CorInt || coolP->type == CorFloat))
  {
    double ms = (coolP->type == CorInt) ? (double) coolP->value.i : coolP->value.f;
    if (ms > 0)
      itemP->cooldownNs = (ms < 1e12) ? (uint64_t) (ms * 1000000.0) : 1000000000000000000ULL;   // 1e12 ms: 31 years
  }

  // modifiedAt - bumped only by a PATCH: a failure before it runs no cooldown (ldPernotLoop)
  CorNode* modAtP = corTreeLookup(subTree, LD_VOCAB_MODIFIED_AT);
  if (modAtP != NULL)
  {
    if      (modAtP->type == CorInt)    itemP->modifiedAt = (uint64_t) modAtP->value.i;
    else if (modAtP->type == CorString) itemP->modifiedAt = ldIsoToNanoseconds(modAtP->value.s);
  }

  // § 5.2.6.6.1 endpoint.timeout — max ms to wait for a notification reply.
  CorNode* tmoP = (endpointP != NULL) ? corTreeLookup(endpointP, "timeout") : NULL;
  if (tmoP != NULL && (tmoP->type == CorInt || tmoP->type == CorFloat))
  {
    double ms = (tmoP->type == CorInt) ? (double) tmoP->value.i : tmoP->value.f;
    if (ms > 0)
      itemP->timeoutMs = (ms < INT_MAX) ? (int) ms : INT_MAX;
  }

  // § 5.2.6.6.1 endpoint.receiverInfo — KeyValuePair[] forwarded as outbound headers.
  CorNode* riP = (endpointP != NULL) ? corTreeLookup(endpointP, "receiverInfo") : NULL;
  if (riP != NULL && riP->type == CorArray)
    itemP->receiverInfo = riP;

  // § 5.2.6.6.1 endpoint.notifierInfo — KeyValuePair[], the settings of a transport that is not HTTP
  CorNode* niP = (endpointP != NULL) ? corTreeLookup(endpointP, "notifierInfo") : NULL;
  if ((niP != NULL) && (niP->type == CorArray))
    itemP->notifierInfo = niP;

  // § 5.2.6.7.3 notification.join + notification.joinLevel — linked-entity retrieval (§ 7.7)
  CorNode* joinP     = (notifP != NULL) ? corTreeLookup(notifP, "join") : NULL;
  CorNode* joinLevelP = (notifP != NULL) ? corTreeLookup(notifP, "joinLevel") : NULL;
  if (joinP != NULL && joinP->type == CorString)
    itemP->notifJoin = joinP->value.s;
  if (joinLevelP != NULL && joinLevelP->type == CorInt && joinLevelP->value.i > 0)
    itemP->notifJoinLevel = (int) joinLevelP->value.i;

  CorNode* formatP = (notifP != NULL) ? corTreeLookup(notifP, LD_VOCAB_FORMAT) : NULL;
  itemP->format = (formatP != NULL && formatP->type == CorString) ? formatP->value.s : NULL;

  // User-provided `jsonldContext` wins; otherwise fall back to broker-filled
  // `_jcResolved`. Same convention as the regular sub cache.
  CorNode* jcP = corTreeLookup(itemP->subTree, "jsonldContext");
  if (jcP == NULL || jcP->type != CorString)
    jcP = corTreeLookup(itemP->subTree, "_jcResolved");
  itemP->contextUrl = (jcP != NULL && jcP->type == CorString) ? jcP->value.s : NULL;

  // State
  CorNode* statusP = corTreeLookup(itemP->subTree, LD_VOCAB_STATUS);
  char* statusStr = (statusP != NULL && statusP->type == CorString) ? statusP->value.s : "active";
  if (strcmp(statusStr, "paused") == 0)
    itemP->state = LdPernotPaused;
  else
    itemP->state = LdPernotActive;

  // Expiration
  CorNode* expiresP = corTreeLookup(itemP->subTree, LD_VOCAB_EXPIRES_AT);
  if (expiresP != NULL && expiresP->type == CorString)
    itemP->expiresAt = ldIsoToNanoseconds(expiresP->value.s);

  itemP->tenantP = tenantP;
  if (tenantName != NULL)
    snprintf(itemP->tenantName, sizeof(itemP->tenantName), "%s", tenantName);

  //
  // Stats fields — present when this item came from a mongo-load (a prior
  // flush persisted them). Extract into cache fields and remove from the
  // stored subTree so the GET-response injector owns the final values.
  //
  if (notifP != NULL && notifP->type == CorObject)
  {
    CorNode* tsP = corTreeLookup(notifP, "timesSent");
    CorNode* tfP = corTreeLookup(notifP, "timesFailed");
    CorNode* lnP = corTreeLookup(notifP, "lastNotification");
    CorNode* lsP = corTreeLookup(notifP, "lastSuccess");
    CorNode* lfP = corTreeLookup(notifP, "lastFailure");

    if (tsP != NULL && tsP->type == CorInt) itemP->timesSent  = (int) tsP->value.i;
    if (tfP != NULL && tfP->type == CorInt) itemP->timesFailed = (int) tfP->value.i;
    if (lnP != NULL)
    {
      if      (lnP->type == CorInt)   itemP->lastNotification = (uint64_t) lnP->value.i;
      else if (lnP->type == CorString) itemP->lastNotification = ldIsoToNanoseconds(lnP->value.s);
    }
    if (lsP != NULL)
    {
      if      (lsP->type == CorInt)   itemP->lastSuccess = (uint64_t) lsP->value.i;
      else if (lsP->type == CorString) itemP->lastSuccess = ldIsoToNanoseconds(lsP->value.s);
    }
    if (lfP != NULL)
    {
      if      (lfP->type == CorInt)   itemP->lastFailure = (uint64_t) lfP->value.i;
      else if (lfP->type == CorString) itemP->lastFailure = ldIsoToNanoseconds(lfP->value.s);
    }

    itemP->lastFlushedSent   = itemP->timesSent;
    itemP->lastFlushedFailed = itemP->timesFailed;

    // corTreeChildRemove only unlinks; subTree is a malloc clone, so free each
    // stripped stat node or it leaks on reload of a flushed (persisted-stats) sub.
    if (tsP != NULL) { corTreeChildRemove(notifP, tsP); corTreeFree(tsP); }
    if (tfP != NULL) { corTreeChildRemove(notifP, tfP); corTreeFree(tfP); }
    if (lnP != NULL) { corTreeChildRemove(notifP, lnP); corTreeFree(lnP); }
    if (lsP != NULL) { corTreeChildRemove(notifP, lsP); corTreeFree(lsP); }
    if (lfP != NULL) { corTreeChildRemove(notifP, lfP); corTreeFree(lfP); }
  }

  //
  // How its notifications are rendered: as any other subscription's. An NGSIv2 format is the API plugin's to render, for
  // a change-driven notification - a periodic one is normalized NGSI-LD
  //
  itemP->subP = ldSubCacheItemBuild(subTree, NULL, LdFormatUnset, &itemP->alloc);

#if COR_WITH_NGSIV2_FORMATS
  if ((itemP->subP != NULL) && ldFormatIsV2(itemP->subP->format))
  {
    itemP->subP->format           = LdFormatNone;
    itemP->subP->v2ActionType     = false;
    itemP->subP->v2AlterationType = false;
  }
#endif

  return itemP;
}



// -----------------------------------------------------------------------------
//
// itemUnlink - take the item of subId out of the list; the caller holds the write lock
//
// The loop thread may be in the middle of a query or a send on it, a GET in the middle of rendering
// it: a pinned item is parked, and freed by a later writer once unpinned.
//
static bool itemUnlink(LdPernotCache* cacheP, const char* subId)
{
  LdPernotItem* prev = NULL;

  for (LdPernotItem* p = cacheP->head; p != NULL; p = p->next)
  {
    if (p->subId != NULL && strcmp(p->subId, subId) == 0)
    {
      if (prev == NULL) cacheP->head = p->next;
      else              prev->next   = p->next;
      if (cacheP->tail == p) cacheP->tail = prev;

      if (__atomic_load_n(&p->refCount, __ATOMIC_SEQ_CST) == 0)
        itemFree(p);
      else
      {
        p->retired          = true;
        p->next             = cacheP->retiredList;
        cacheP->retiredList = p;
      }

      return true;
    }
    prev = p;
  }

  return false;
}



// -----------------------------------------------------------------------------
//
// ldPernotCacheItemAdd
//
LdPernotItem* ldPernotCacheItemAdd(LdPernotCache* cacheP, CorNode* subTree, void* tenantP, const char* tenantName)
{
  if (cacheP == NULL || subTree == NULL)
    return NULL;

  LdPernotItem* itemP = itemBuild(subTree, tenantP, tenantName);
  if (itemP == NULL)
    return NULL;

  // Append - the item was built unlocked (nothing shared is touched above); the list is not.
  //
  // An item of the same id already there is REPLACED, in the same lock hold: a subscription is in
  // the cache once. Two writers can add the same subscription - a broker that creates one, and its
  // high-availability sync applying the change event of that very create - and whichever comes
  // second must not add a second copy, which would notify twice. One walk of the list per add.
  //
  pthread_rwlock_wrlock(&cacheP->lock);
  reapRetired(cacheP);

  if (itemP->subId != NULL)
    itemUnlink(cacheP, itemP->subId);

  if (cacheP->tail == NULL)
    cacheP->head = itemP;
  else
    cacheP->tail->next = itemP;
  cacheP->tail = itemP;

  pthread_rwlock_unlock(&cacheP->lock);

  return itemP;
}



// ldPernotCacheItemLookup
LdPernotItem* ldPernotCacheItemLookup(LdPernotCache* cacheP, const char* subId)
{
  if (cacheP == NULL || subId == NULL) return NULL;
  for (LdPernotItem* p = cacheP->head; p != NULL; p = p->next)
    if (p->subId != NULL && strcmp(p->subId, subId) == 0)
      return p;
  return NULL;
}



// ldPernotCacheItemRemove
bool ldPernotCacheItemRemove(LdPernotCache* cacheP, const char* subId)
{
  if (cacheP == NULL || subId == NULL) return false;

  pthread_rwlock_wrlock(&cacheP->lock);
  reapRetired(cacheP);

  bool removed = itemUnlink(cacheP, subId);

  pthread_rwlock_unlock(&cacheP->lock);
  return removed;
}



// -----------------------------------------------------------------------------
//
// ldPernotCacheItemReplace -
//
// PATCH of a periodic subscription rebuilt it into the CHANGE-DRIVEN cache and left this one
// alone: its notifications went on with the old interval, endpoint and filters, and the copy in
// the other cache made it fire on entity changes as well. This is the periodic cache's own
// replace: the old item's history carries over, so a PATCH neither resets the counters nor makes
// the next notification due at once.
//
bool ldPernotCacheItemReplace(LdPernotCache* cacheP, CorNode* subTree, void* tenantP, const char* tenantName)
{
  if (cacheP == NULL || subTree == NULL)
    return false;

  LdPernotItem* newP = itemBuild(subTree, tenantP, tenantName);
  if (newP == NULL || newP->subId == NULL)
  {
    if (newP != NULL)
      itemFree(newP);
    return false;
  }

  bool          replaced = false;
  LdPernotItem* prev     = NULL;

  pthread_rwlock_wrlock(&cacheP->lock);
  reapRetired(cacheP);

  for (LdPernotItem* p = cacheP->head; p != NULL; p = p->next)
  {
    if (p->subId != NULL && strcmp(p->subId, newP->subId) == 0)
    {
      // The loop's thread may be notifying the old one right now
      newP->lastNotification  = __atomic_load_n(&p->lastNotification, __ATOMIC_RELAXED);
      newP->lastCheck         = __atomic_load_n(&p->lastCheck, __ATOMIC_RELAXED);
      newP->lastSuccess       = __atomic_load_n(&p->lastSuccess, __ATOMIC_RELAXED);
      newP->lastFailure       = __atomic_load_n(&p->lastFailure, __ATOMIC_RELAXED);
      newP->timesSent         = __atomic_load_n(&p->timesSent, __ATOMIC_RELAXED);
      newP->timesFailed       = __atomic_load_n(&p->timesFailed, __ATOMIC_RELAXED);
      newP->lastFlushedSent   = __atomic_load_n(&p->lastFlushedSent, __ATOMIC_RELAXED);
      newP->lastFlushedFailed = __atomic_load_n(&p->lastFlushedFailed, __ATOMIC_RELAXED);
      newP->noMatch           = __atomic_load_n(&p->noMatch, __ATOMIC_RELAXED);

      // In the old one's place
      newP->next = p->next;
      if (prev == NULL) cacheP->head = newP;
      else              prev->next   = newP;
      if (cacheP->tail == p) cacheP->tail = newP;

      if (__atomic_load_n(&p->refCount, __ATOMIC_SEQ_CST) == 0)
        itemFree(p);
      else
      {
        p->retired          = true;
        p->next             = cacheP->retiredList;
        cacheP->retiredList = p;
      }

      replaced = true;
      break;
    }
    prev = p;
  }

  pthread_rwlock_unlock(&cacheP->lock);

  if (replaced == false)
    itemFree(newP);

  return replaced;
}



// ldPernotCacheRelease
void ldPernotCacheRelease(LdPernotCache* cacheP)
{
  if (cacheP == NULL) return;
  LdPernotItem* p = cacheP->head;
  while (p != NULL)
  {
    LdPernotItem* next = p->next;
    itemFree(p);
    p = next;
  }

  p = cacheP->retiredList;       // shutdown: nobody is left to unpin
  while (p != NULL)
  {
    LdPernotItem* next = p->next;
    itemFree(p);
    p = next;
  }
  free(cacheP);
}
