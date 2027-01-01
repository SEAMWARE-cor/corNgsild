//
// FILE            ldSubCache.c
//
// AUTHOR          Ken Zangelin
//
// Copyright 2026 Seamware
// SPDX-License-Identifier: Apache-2.0
//
// Subscription cache operations.
//
#include <regex.h>                                     // regcomp, regfree
#include <limits.h>                                    // INT_MAX
#include <stdlib.h>                                    // malloc, calloc, free
#include <string.h>                                    // strcmp, strdup

#include "corBase/corMemory.h"                         // corMalloc, corCalloc, corStrdup
#include "corLog/corLog.h"                             // COR_RE
#include "corAlloc/corAllocBufferInit.h"               // corAllocBufferInit
#include "corAlloc/corAllocBufferReset.h"              // corAllocBufferReset
#include "corAlloc/corAlloc.h"                         // corAlloc
#include "corAlloc/CorAlloc.h"                         // CorAlloc
#include "corTree/CorNode.h"                           // CorNode
#include "corTree/corTreeClone.h"                      // corTreeClone
#include "corTree/corTreeFree.h"                       // corTreeFree
#include "corTree/corTreeLookup.h"                     // corTreeLookup
#include "corTree/corTreeBuilder.h"                    // corTreeChildRemove
#include "corJson/corJsonRender.h"                     // corJsonFastRender
#include "corJson/corJsonRenderSize.h"                 // corJsonFastRenderSize

#include "corNgsild/ldTypes.h"                          // ldFormatFromString
#include "corNgsild/ldNotifyStream.h"                   // ldNotifyIsEventStream
#include "corRest/corRestWait.h"                         // corRestRdLock, corRestWrLock
#include "corRest/CorRestIn.h"                    // corAcceptParse
#include "corNgsild/CorNgsild.h"                  // corNgsild (contextP)
#include "corNgsild/LdVocab.h"                          // LD_VOCAB_*
#include "corNgsild/LdSubCache.h"                       // LdSubCache, LdSubCacheItem
#include "corNgsild/ldThrottleDirty.h"                  // ldThrottleDirtyFree
#include "corNgsild/LdScopeExpr.h"                      // ldScopeExprParseStored
#include "corNgsild/LdGeoRel.h"                         // ldGeoRelParse
#include "corNgsild/LdTypeExpr.h"                       // ldTypeExprParse
#include "corNgsild/ldCheckDateTime.h"                  // ldCheckDateTime, ldIsoToNanoseconds
#include "corJsonld/corLdDownload.h"                    // corLdContextFromUrl
#include "corJsonld/corLdExpand.h"                       // corLdExpand, corLdAlreadyExpanded
#include "corNgsild/ldSubscriptionNotify.h"              // ldTriggerFromString
#include "corNgsild/ldConformanceDowngrade.h"            // ldConformanceParse
#include "corNgsild/ldQParse.h"                         // ldQParse
#include "corNgsild/ldGeopropertyAny.h"                  // ldGeopropertyAny
#include "corNgsild/ldSubCache.h"                       // Own interface



// -----------------------------------------------------------------------------
//
// entitySelectorsExtract - parse the entities[] array into a linked list
//
static LdSubEntitySelector* entitySelectorsExtract(CorNode* entitiesP)
{
  if (entitiesP == NULL || entitiesP->type != CorArray)
    return NULL;

  LdSubEntitySelector* head = NULL;
  LdSubEntitySelector* tail = NULL;

  // ldCheckSubscription has already parsed each entities[].type into a
  // malloc-allocated LdTypeExpr and stashed it on corNgsild. Claim the
  // tree here (zero the slot so corNgsildReset doesn't free-double).
  int selIx = 0;
  for (CorNode* selP = entitiesP->value.head; selP != NULL; selP = selP->next, selIx++)
  {
    if (selP->type != CorObject)
      continue;

    LdSubEntitySelector* esP = (LdSubEntitySelector*) corCalloc(1, sizeof(LdSubEntitySelector));

    if (esP == NULL)
      break;

    // type — raw text kept for diagnostics. The parsed §7.2.2 tree
    // comes from the parse-once side channel populated during
    // validation; the cache owns it from here on.
    CorNode* typeP = corTreeLookup(selP, "type");
    if (typeP != NULL && typeP->type == CorString)
    {
      esP->type = typeP->value.s;

      //
      // The expression is parsed HERE, with the @context in force as the subscription enters the
      // cache - the request's, or on a reload the subscription's own (as watchedAttributes, below).
      // The one parsed at validation (ldCheckSubscription, the side channel) only validated: its
      // leaves were left short ("A|B" -> A, B, never the entity's expanded type), and a reload has
      // none at all - without an expression, the selector's type was not checked.
      // "*" - any type - has none.
      //
      if (corNgsild.subEntityTypeExprsV != NULL && selIx < corNgsild.subEntityTypeExprsN && corNgsild.subEntityTypeExprsV[selIx] != NULL)
      {
        ldTypeExprFree(corNgsild.subEntityTypeExprsV[selIx]);
        corNgsild.subEntityTypeExprsV[selIx] = NULL;
      }

      if (strcmp(esP->type, "*") != 0)
        esP->typeExpr = ldTypeExprParse(esP->type, NULL);
    }

    // id (borrowed pointer)
    CorNode* idP = corTreeLookup(selP, "id");
    if (idP != NULL && idP->type == CorString)
      esP->id = idP->value.s;

    // idPattern — compile regex
    CorNode* patP = corTreeLookup(selP, LD_VOCAB_ID_PATTERN);
    if (patP != NULL && patP->type == CorString)
    {
      LdSubIdPattern* ripP = (LdSubIdPattern*) corCalloc(1, sizeof(LdSubIdPattern));

      if (regcomp(&ripP->regex, patP->value.s, REG_EXTENDED | REG_NOSUB) == 0)
      {
        ripP->source       = patP->value.s;   // borrowed from cloned subTree
        esP->idPatternList = ripP;
      }
      else
      {
        free(ripP);
      }
    }

#if COR_WITH_NGSIV2_FORMATS
    // x-ngsiv2-typePattern - compiled; the item has no type then (ldCheckSubscription)
    CorNode* typePatP = corTreeLookup(selP, "x-ngsiv2-typePattern");
    if ((typePatP != NULL) && (typePatP->type == CorString))
    {
      LdSubIdPattern* tpP = (LdSubIdPattern*) corCalloc(1, sizeof(LdSubIdPattern));

      if (regcomp(&tpP->regex, typePatP->value.s, REG_EXTENDED | REG_NOSUB) == 0)
      {
        tpP->source      = typePatP->value.s;   // borrowed from cloned subTree
        esP->typePattern = tpP;
      }
      else
        free(tpP);
    }
#endif

    // Append to linked list
    if (tail == NULL)
      head = esP;
    else
      tail->next = esP;
    tail = esP;
  }

  return head;
}



// -----------------------------------------------------------------------------
//
// watchedDatasetSplit - split "attr@datasetId" entries of watchedAttrsV
//
// A watched entry may name ONE instance of an Attribute: "speed@urn:ds:1" is
// watched only when the instance whose datasetId is urn:ds:1 is written. § 5.2.2.3
// keeps '@' out of a name, so the '@' is the split - and corJsonld has already
// expanded the name alone, through ldWatchedDatasetSuffix (ldInit.c).
//
// watchedAttrsV[i] becomes the name alone (a copy, the subTree is not touched)
// and the datasetId goes to the returned array, at the same index. Returns NULL
// when no entry names an instance, which is every standard subscription.
//
static char** watchedDatasetSplit(char** watchedV, CorAlloc* kaP)
{
  if (watchedV == NULL)
    return NULL;

  int n = 0;
  while (watchedV[n] != NULL)
    n++;

  char** dsV = NULL;

  for (int i = 0; i < n; i++)
  {
    char* atP = strrchr(watchedV[i], '@');

    if ((atP == NULL) || (atP == watchedV[i]) || (strchr(atP + 1, ':') == NULL))
      continue;

    if (dsV == NULL)
      dsV = (char**) corCalloc(n + 1, sizeof(char*));

    int   nameLen = atP - watchedV[i];
    char* nameP   = (char*) corAlloc(kaP, nameLen + 1);

    memcpy(nameP, watchedV[i], nameLen);
    nameP[nameLen] = 0;

    dsV[i]      = atP + 1;  // borrowed, like the names
    watchedV[i] = nameP;
  }

  return dsV;
}



// -----------------------------------------------------------------------------
//
// watchedAttrsExtract - build NULL-terminated string array from watchedAttributes
//
// Returns NULL if watchedAttributes is absent (meaning all attributes are watched).
// Strings are borrowed pointers into the cloned subTree.
//
static char** watchedAttrsExtract(CorNode* watchedP)
{
  if (watchedP == NULL || watchedP->type != CorArray)
    return NULL;

  // Count elements
  int count = 0;
  for (CorNode* wP = watchedP->value.head; wP != NULL; wP = wP->next)
    if (wP->type == CorString)
      count++;

  if (count == 0)
    return NULL;

  char** v = (char**) corMalloc((count + 1) * sizeof(char*));
  int ix = 0;

  for (CorNode* wP = watchedP->value.head; wP != NULL; wP = wP->next)
  {
    if (wP->type == CorString)
      v[ix++] = wP->value.s;  // borrowed pointer
  }

  v[ix] = NULL;
  return v;
}





// -----------------------------------------------------------------------------
//
// ldSubCacheSubordinatesFree - free the linked list of derived-sub mappings
//
void ldSubCacheSubordinatesFree(LdSubSubordinate* head)
{
  while (head != NULL)
  {
    LdSubSubordinate* next = head->next;
    if (head->remoteSubId != NULL) free(head->remoteSubId);
    if (head->regId       != NULL) free(head->regId);
    free(head);
    head = next;
  }
}



// -----------------------------------------------------------------------------
//
// entitySelectorsFree - free a linked list of entity selectors
//
static void entitySelectorsFree(LdSubEntitySelector* head)
{
  while (head != NULL)
  {
    LdSubEntitySelector* next = head->next;

    // Free compiled regexes
    LdSubIdPattern* ripP = head->idPatternList;
    while (ripP != NULL)
    {
      LdSubIdPattern* ripNext = ripP->next;
      regfree(&ripP->regex);
      free(ripP);
      ripP = ripNext;
    }

    if (head->typePattern != NULL)
    {
      regfree(&head->typePattern->regex);
      free(head->typePattern);
    }

    // Parsed §7.2.2 expression is malloc-allocated (caller passed NULL
    // to ldTypeExprParse so the tree survives request boundaries).
    ldTypeExprFree(head->typeExpr);

    free(head);
    head = next;
  }
}



// -----------------------------------------------------------------------------
//
// ldSubCacheCreate -
//
LdSubCache* ldSubCacheCreate(void)
{
  LdSubCache* cacheP = (LdSubCache*) corCalloc(1, sizeof(LdSubCache));

  if (cacheP == NULL)
    return NULL;

  // Initialize persistent allocator for parsed q/scope trees.
  // Initial buffer is inline (1024 bytes); overflow allocates via calloc (4096 chunks).
  corAllocBufferInit(&cacheP->alloc, cacheP->allocBuf, sizeof(cacheP->allocBuf), 4096, NULL, "subCache");
  pthread_rwlock_init(&cacheP->lock, NULL);

  return cacheP;
}



// -----------------------------------------------------------------------------
//
// ldSubCacheRdLock / ldSubCacheWrLock / ldSubCacheUnlock - caller-held locking
// (mirror of the reg cache). Readers (notify drain, CSR-sub matchers) rdlock the
// walk and pin items they use across a notification send; writers (sub CRUD)
// wrlock the list mutation. LOCK ORDER: reg lock BEFORE sub lock. NULL-safe.
//
void ldSubCacheRdLock(LdSubCache* cacheP) { if (cacheP != NULL) corRestRdLock(&cacheP->lock); }   // held while subscriptions are forwarded:
void ldSubCacheWrLock(LdSubCache* cacheP) { if (cacheP != NULL) corRestWrLock(&cacheP->lock); }   // see ldRegCacheRdLock
void ldSubCacheUnlock(LdSubCache* cacheP) { if (cacheP != NULL) pthread_rwlock_unlock(&cacheP->lock); }



// -----------------------------------------------------------------------------
//
// Refcount-pin bookkeeping (mirror of the reg cache). Only writers free, under
// the wrlock; readers ever only atomic-increment (pin, under rdlock) / decrement
// (unpin, lock-free after the send).
//
static bool indexAdd(LdSubCache* cacheP, LdSubCacheItem* itemP);       // fwd decl (defined below)
static void indexRemove(LdSubCache* cacheP, LdSubCacheItem* itemP);    // fwd decl (defined below)

void ldSubCacheItemPin(LdSubCacheItem* itemP)
{
  if (itemP != NULL)
    __atomic_add_fetch(&itemP->refCount, 1, __ATOMIC_SEQ_CST);
}

void ldSubCacheItemUnpin(LdSubCacheItem* itemP)
{
  if (itemP != NULL)
    __atomic_sub_fetch(&itemP->refCount, 1, __ATOMIC_SEQ_CST);
}

// Free retired (unlinked) items whose pin count has fallen to 0. Caller holds
// the wrlock. Called at the head of every writer op.
static void cacheReapRetired(LdSubCache* cacheP)
{
  LdSubCacheItem* itemP = cacheP->retiredList;
  LdSubCacheItem* prevP = NULL;

  while (itemP != NULL)
  {
    LdSubCacheItem* nextP = itemP->next;

    if (__atomic_load_n(&itemP->refCount, __ATOMIC_SEQ_CST) == 0)
    {
      if (prevP == NULL) cacheP->retiredList = nextP;
      else               prevP->next         = nextP;
      ldSubCacheItemFree(itemP);
    }
    else
      prevP = itemP;

    itemP = nextP;
  }
}

// The item is already unlinked from itemList. Free it now if unpinned, else park
// on retiredList for a later reap. Caller holds the wrlock.
static void cacheItemRetireOrFree(LdSubCache* cacheP, LdSubCacheItem* itemP)
{
  if (__atomic_load_n(&itemP->refCount, __ATOMIC_SEQ_CST) == 0)
    ldSubCacheItemFree(itemP);
  else
  {
    itemP->retired = true;
    itemP->next    = cacheP->retiredList;
    cacheP->retiredList = itemP;
  }
}



// -----------------------------------------------------------------------------
//
// riHeaderValue - literal value of a receiverInfo header by case-insensitive name
//
// Returns NULL if absent or set to the urn:ngsi-ld:request substitution sentinel
// (a per-notification value, not usable as a static notification parameter).
//
static const char* riHeaderValue(CorNode* riP, const char* name)
{
  if (riP == NULL || riP->type != CorArray)
    return NULL;

  for (CorNode* kvP = riP->value.head; kvP != NULL; kvP = kvP->next)
  {
    if (kvP->type != CorObject) continue;
    CorNode* kP = corTreeLookup(kvP, "key");
    CorNode* vP = corTreeLookup(kvP, "value");
    if (kP == NULL || kP->type != CorString || vP == NULL || vP->type != CorString) continue;
    if (strcasecmp(kP->value.s, name) == 0)
      return (strcmp(vP->value.s, "urn:ngsi-ld:request") == 0) ? NULL : vP->value.s;
  }
  return NULL;
}



// -----------------------------------------------------------------------------
//
// ldSubContext -
//
CorLdContext* ldSubContext(CorNode* subTree, CorAlloc* kaP)
{
  CorNode* urlP = corTreeLookup(subTree, "jsonldContext");

  if ((urlP == NULL) || (urlP->type != CorString))
    urlP = corTreeLookup(subTree, "_jcResolved");

  CorLdContext* contextP = ((urlP != NULL) && (urlP->type == CorString)) ? corLdContextFromUrl(urlP->value.s, kaP) : NULL;

  return (contextP != NULL) ? contextP : corNgsild.contextP;
}



// -----------------------------------------------------------------------------
//
// ldSubCacheItemBuild -
//
LdSubCacheItem* ldSubCacheItemBuild(CorNode* subTree, LdQNode* qExpr, LdFormat format, CorAlloc* kaP)
{
  if (subTree == NULL)
    return NULL;

  LdSubCacheItem* itemP = (LdSubCacheItem*) corCalloc(1, sizeof(LdSubCacheItem));
  if (itemP == NULL)
    return NULL;

  // § 5.2.6.5.2 throttling — guards the coalesce-to-latest dirty set (buffered into
  // by request threads under the cache RDLOCK, drained by the periodic flush).
  pthread_mutex_init(&itemP->dirtyLock, NULL);

  //
  // Clone the subscription tree (malloc allocator — persists across requests)
  //
  itemP->subTree = corTreeClone(NULL, subTree);
  if (itemP->subTree == NULL)
  {
    pthread_mutex_destroy(&itemP->dirtyLock);
    free(itemP);
    return NULL;
  }

  //
  // Extract subscription ID
  //
  CorNode* idP = corTreeLookup(itemP->subTree, "id");
  itemP->subId = (idP != NULL && idP->type == CorString) ? corStrdup(idP->value.s) : NULL;

  //
  // Pre-parse matching fields from the cloned tree
  //
  CorNode* entitiesP = corTreeLookup(itemP->subTree, LD_VOCAB_ENTITIES);
  itemP->entitySelectors = entitySelectorsExtract(entitiesP);

  //
  // No memory for the id, a selector or its type: refused. A selector without its type expression takes every entity
  //
  bool incomplete = (itemP->subId == NULL) && (idP != NULL) && (idP->type == CorString);
  int  selectors  = 0;

  if ((entitiesP != NULL) && (entitiesP->type == CorArray))
  {
    for (CorNode* selP = entitiesP->value.head; selP != NULL; selP = selP->next)
      selectors += (selP->type == CorObject) ? 1 : 0;
  }

  for (LdSubEntitySelector* esP = itemP->entitySelectors; esP != NULL; esP = esP->next)
  {
    selectors -= 1;
    if ((esP->type != NULL) && (strcmp(esP->type, "*") != 0) && (esP->typeExpr == NULL))
      incomplete = true;
  }

  if ((incomplete == true) || (selectors != 0))
  {
    ldSubCacheItemFree(itemP);
    return NULL;
  }

  CorNode* watchedP = corTreeLookup(itemP->subTree, LD_VOCAB_WATCHED_ATTRS);
  itemP->watchedAttrsV = watchedAttrsExtract(watchedP);
  itemP->watchedDsV    = watchedDatasetSplit(itemP->watchedAttrsV, kaP);  // before the expansion: it is the NAME that expands

  // Expand short names in watchedAttrsV — same motivation as notifAttrsV
  // below. JSON-LD value coercion on array entries is intentionally NOT
  // applied by corLdExpandTree, so the strings stay short after parseHook.
  // Downstream match paths (entity-side notify, CSR-side notify) compare
  // against expanded IRIs, so expand once here at cache-ingest time.
  //
  // Use the REQUEST's @context (corNgsild.contextP) — passing NULL would
  // fall back to the broker's core context which doesn't define
  // user-vocab terms like "name". For sub-create paths corNgsild.contextP
  // is the @context the client supplied; for cache-reload at boot the
  // sub's persisted jsonldContext URL has already been resolved into
  // corNgsild.contextP by the reload driver. Without this, ETSI 046_22_*
  // tests with watchedAttributes silently never match attributeDeleted
  // events because the cache stores "name" while the merge report carries
  // the IRI "https://ngsi-ld-test-suite/context#name".
  if (itemP->watchedAttrsV != NULL)
  {
    for (int i = 0; itemP->watchedAttrsV[i] != NULL; i++)
    {
      if (!corLdAlreadyExpanded(itemP->watchedAttrsV[i]))
        itemP->watchedAttrsV[i] = corLdExpand(corNgsild.contextP, itemP->watchedAttrsV[i],
                                             kaP, NULL, NULL);
    }
  }

  // Use pre-parsed tree if provided, otherwise parse from the stored expanded q-string.
  // Note: ldQParse called here will re-expand attrs via corNgsild.contextP, but since
  // the attrs are already expanded IRIs (contain "://"), corLdExpand returns them unchanged.
  if (qExpr != NULL)
  {
    itemP->qExpr = qExpr;
  }
  else
  {
    CorNode* qNodeP = corTreeLookup(itemP->subTree, "q");
    if (qNodeP != NULL && qNodeP->type == CorString)
      itemP->qExpr = ldQParseStored(qNodeP->value.s, kaP);   // stored resolved - nothing expanded again
  }

  // csf — the Context Source Filter. Only a Context Source Registration
  // Subscription consults it (§ 5.2.6.5.2); parsing it is harmless either way.
  CorNode* csfNodeP = corTreeLookup(itemP->subTree, "csf");
  if (csfNodeP != NULL && csfNodeP->type == CorString)
    itemP->csfExpr = ldQParse(csfNodeP->value.s, kaP);

  //
  // geoQ: { georel: "near;maxDistance==1000", geometry: "Point", coordinates: "[-3.7,40.4]", geoproperty: "location" }
  //
  CorNode* geoQP = corTreeLookup(itemP->subTree, "geoQ");
  if (geoQP != NULL && geoQP->type == CorObject)
  {
    CorNode* georelP  = corTreeLookup(geoQP, "georel");
    CorNode* geomP    = corTreeLookup(geoQP, "geometry");
    CorNode* coordsP  = corTreeLookup(geoQP, "coordinates");
    CorNode* geopropP = corTreeLookup(geoQP, "geoproperty");

    if (georelP != NULL && georelP->type == CorString)
      itemP->geoRel = ldGeoRelParse(georelP->value.s, kaP);

    if (geomP != NULL && geomP->type == CorString)
      itemP->geoGeometry = geomP->value.s;  // borrowed pointer

    if (coordsP != NULL && coordsP->type == CorString)
      itemP->geoCoordinates = coordsP->value.s;  // borrowed pointer
    else if (coordsP != NULL && coordsP->type == CorArray)
    {
      // coordinates given as a native JSON array (GeoJSON form, e.g.
      // [[[lon,lat],...]]) — render it to the JSON-array string that
      // geoMatchFunc/geojsonToGeos expects. Stored in the cache alloc.
      int   len = corJsonFastRenderSize(coordsP) + 1;
      char* buf = (char*) corAlloc(kaP, len);
      if (buf != NULL)
      {
        corJsonFastRender(coordsP, buf);
        itemP->geoCoordinates = buf;
      }
    }

    if (geopropP != NULL && geopropP->type == CorString)
    {
      // The value may be a short name (e.g. "location") — expand it; "*" (any GeoProperty) is kept as it is
      if ((ldGeopropertyAny(geopropP->value.s) == true) || (corLdAlreadyExpanded(geopropP->value.s)))
        itemP->geoProperty = geopropP->value.s;
      else
        itemP->geoProperty = corLdExpand(ldSubContext(itemP->subTree, kaP), geopropP->value.s, kaP, NULL, NULL);
    }
    else
    {
      //
      // The default, spelled the way the store spells it (as ldPernotCache and GET /entities do): through the
      // core context, which rewrites its own terms to their short names. The literal IRI this used to be
      // matches no stored attribute, so a geoQ without geoproperty notified nothing.
      //
      itemP->geoProperty = corLdExpand(NULL, "location", kaP, NULL, NULL);
    }
  }

  CorNode* scopeQP = corTreeLookup(itemP->subTree, "scopeQ");
  if (scopeQP != NULL && scopeQP->type == CorString)
    itemP->scopeExpr = ldScopeExprParseStored(scopeQP->value.s, kaP);

  CorNode* triggerP = corTreeLookup(itemP->subTree, "notificationTrigger");
  if (triggerP != NULL && triggerP->type == CorArray)
  {
    itemP->triggerMask = 0;
    for (CorNode* tP = triggerP->value.head; tP != NULL; tP = tP->next)
    {
      if (tP->type == CorString)
        itemP->triggerMask |= ldTriggerFromString(tP->value.s);
    }
  }
  // else triggerMask stays 0 (calloc'd) → use LD_TRIGGER_DEFAULT in matching

#if COR_WITH_NGSIV2_FORMATS
  CorNode* notifyOnP = corTreeLookup(itemP->subTree, "x-ngsiv2-notifyOn");
  if ((notifyOnP != NULL) && (notifyOnP->type == CorString))
    itemP->notifyOn = ldNotifyOnFromString(notifyOnP->value.s);

  CorNode* maxFailsP = corTreeLookup(itemP->subTree, "x-ngsiv2-maxFailsLimit");
  if ((maxFailsP != NULL) && (maxFailsP->type == CorInt))
    itemP->maxFailsLimit = (int) maxFailsP->value.i;

  CorNode* jexlP = corTreeLookup(itemP->subTree, "x-ngsiv2-jexlExpression");
  if ((jexlP != NULL) && (jexlP->type == CorString))
    itemP->v2JexlExpression = jexlP->value.s;
#endif

  CorNode* oneshotP = corTreeLookup(itemP->subTree, "oneshot");
  itemP->oneshot = ((oneshotP != NULL) && (oneshotP->type == CorBoolean) && (oneshotP->value.b == true));

  //
  // Extract state fields (borrowed pointers into cloned tree)
  //
  CorNode* statusP = corTreeLookup(itemP->subTree, LD_VOCAB_STATUS);
  itemP->status = ldSubStatusFromString((statusP != NULL && statusP->type == CorString) ? statusP->value.s : NULL);

  // 'notification' is mandatory (validated on every write). A subscription that
  // reaches the cache without one means the stored document is corrupt — refuse
  // to cache it rather than silently fabricate defaults for the missing members.
  CorNode* notifP = corTreeLookup(itemP->subTree, LD_VOCAB_NOTIFICATION);
  if (notifP == NULL)
  {
    COR_E("Corrupted DB: subscription '%s' has no 'notification' (a mandatory member) — refusing to cache it", itemP->subId ? itemP->subId : "?");
    ldSubCacheItemFree(itemP);
    return NULL;
  }

  CorNode* endpointP = corTreeLookup(notifP, LD_VOCAB_ENDPOINT);
  CorNode* uriP     = (endpointP != NULL) ? corTreeLookup(endpointP, LD_VOCAB_URI) : NULL;
  itemP->endpointUri = (uriP != NULL && uriP->type == CorString) ? uriP->value.s : NULL;

  // § 5.2.6.6.1 endpoint.accept — application/json | application/ld+json |
  // application/geo+json. Accepted both expanded and short forms.
  CorNode* acceptP = NULL;
  if (endpointP != NULL)
  {
    acceptP = corTreeLookup(endpointP, "https://uri.etsi.org/ngsi-ld/accept");
    if (acceptP == NULL) acceptP = corTreeLookup(endpointP, "accept");
  }
  itemP->endpointAccept = corAcceptParse((acceptP != NULL && acceptP->type == CorString) ? acceptP->value.s : NULL);

  // A receiverInfo Content-Type acts as endpoint.accept when accept is absent
  // (validated consistent in ldCheckSubscription). It is then NOT re-emitted as
  // a receiverInfo header — the broker emits this single Content-Type.
  if (acceptP == NULL && endpointP != NULL)
  {
    const char* riCt = riHeaderValue(corTreeLookup(endpointP, "receiverInfo"), "Content-Type");
    if (riCt != NULL)
      itemP->endpointAccept = corAcceptParse(riCt);
#if COR_WITH_EVENT_STREAM
    else if (ldNotifyIsEventStream(itemP->endpointUri) == true)
      itemP->endpointAccept = CorMimeLdJson;          // an event has no Link header: the @context in the body
#endif
  }

  // § 5.2.6.5.2 / § 9.5.3 ngsildConformance — back-compat target version
  CorNode* ncP = corTreeLookup(itemP->subTree, "ngsildConformance");
  itemP->conformanceMajor = 0;
  itemP->conformanceMinor = 0;
  if (ncP != NULL && ncP->type == CorString)
    ldConformanceParse(ncP->value.s, &itemP->conformanceMajor, &itemP->conformanceMinor);

  // § 5.2.6.6.1 endpoint.cooldown — minimum delay (ms) before retrying after
  // a failure on the same endpoint. Convert to ns; 0 means "use the default".
  CorNode* coolP = (endpointP != NULL) ? corTreeLookup(endpointP, "cooldown") : NULL;
  if (coolP != NULL && (coolP->type == CorInt || coolP->type == CorFloat))
  {
    double ms = (coolP->type == CorInt) ? (double) coolP->value.i : coolP->value.f;
    if (ms > 0)
      itemP->cooldownNs = (ms < 1e12) ? (uint64_t) (ms * 1000000.0) : 1000000000000000000ULL;   // 1e12 ms: 31 years
  }

  // modifiedAt - bumped only by a PATCH: a failure before it runs no cooldown (ldSubInCooldown)
  CorNode* modAtP = corTreeLookup(itemP->subTree, LD_VOCAB_MODIFIED_AT);
  if (modAtP != NULL)
  {
    if      (modAtP->type == CorInt)    itemP->modifiedAt = (uint64_t) modAtP->value.i;
    else if (modAtP->type == CorString) itemP->modifiedAt = ldIsoToNanoseconds(modAtP->value.s);
  }

  // § 5.2.6.6.1 endpoint.timeout — maximum ms to wait for a notification reply.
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

  // An NGSIv2 custom notification (ldNotifyV2.h): rendered by the NGSIv2 API plugin
  CorNode* hcP = (endpointP != NULL) ? corTreeLookup(endpointP, "x-ngsiv2-httpCustom") : NULL;
  if ((hcP != NULL) && (hcP->type == CorObject))
    itemP->v2HttpCustom = hcP;

  CorNode* mcP = (endpointP != NULL) ? corTreeLookup(endpointP, "x-ngsiv2-mqttCustom") : NULL;
  if ((mcP != NULL) && (mcP->type == CorObject))
    itemP->v2MqttCustom = mcP;

  CorNode* kcP = (endpointP != NULL) ? corTreeLookup(endpointP, "x-ngsiv2-kafkaCustom") : NULL;
  if ((kcP != NULL) && (kcP->type == CorObject))
    itemP->v2KafkaCustom = kcP;

  // § 5.2.6.6.1 endpoint.notifierInfo — KeyValuePair[] used by transport-
  // specific protocol parameters (e.g. MQTT-QoS, MQTT-Version per TS 104-243 § 5.2).
  CorNode* niP = (endpointP != NULL) ? corTreeLookup(endpointP, "notifierInfo") : NULL;
  if (niP != NULL && niP->type == CorArray)
    itemP->notifierInfo = niP;

  // § 5.2.6.7.3 notification.join + notification.joinLevel — linked-entity retrieval (§ 7.7)
  CorNode* joinP     = (notifP != NULL) ? corTreeLookup(notifP, "join") : NULL;
  CorNode* joinLevelP = (notifP != NULL) ? corTreeLookup(notifP, "joinLevel") : NULL;
  if (joinP != NULL && joinP->type == CorString)
  {
    itemP->notifJoin       = joinP->value.s;
    itemP->notifJoinActive = (strcmp(joinP->value.s, "@none") != 0);
  }
  if (joinLevelP != NULL && joinLevelP->type == CorInt && joinLevelP->value.i > 0)
    itemP->notifJoinLevel = (int) joinLevelP->value.i;

  CorNode* notifAttrsP = (notifP != NULL) ? corTreeLookup(notifP, LD_VOCAB_ATTRIBUTES) : NULL;
  itemP->notifAttrsV = watchedAttrsExtract(notifAttrsP);  // reuse same helper (NULL-term string array)

  // Expand short names in notifAttrsV using the request's @context — see
  // the watchedAttrsV block above for rationale. "*" (an NGSIv2 format's
  // every attribute, beside the builtin ones named) stays as it is.
  if (itemP->notifAttrsV != NULL)
  {
    for (int i = 0; itemP->notifAttrsV[i] != NULL; i++)
    {
      if ((strcmp(itemP->notifAttrsV[i], "*") != 0) && !corLdAlreadyExpanded(itemP->notifAttrsV[i]))
        itemP->notifAttrsV[i] = corLdExpand(corNgsild.contextP, itemP->notifAttrsV[i],
                                           kaP, NULL, NULL);
    }
  }

  // notification.pick / notification.omit (§ 5.2.6.7.3, § 7.3.2). Same expansion
  // semantics as notifAttrsV — short attribute names get IRI-expanded; the
  // "id"/"type"/"scope" keywords pass through unchanged.
  CorNode* pickP = (notifP != NULL) ? corTreeLookup(notifP, "pick") : NULL;
  CorNode* omitP = (notifP != NULL) ? corTreeLookup(notifP, "omit") : NULL;
  itemP->notifPickV = watchedAttrsExtract(pickP);
  itemP->notifOmitV = watchedAttrsExtract(omitP);
  for (int j = 0; j < 2; j++)
  {
    char** v = (j == 0) ? itemP->notifPickV : itemP->notifOmitV;
    if (v == NULL) continue;
    for (int i = 0; v[i] != NULL; i++)
    {
      if (strcmp(v[i], "id") == 0 || strcmp(v[i], "type") == 0 || strcmp(v[i], "scope") == 0) continue;
      if (!corLdAlreadyExpanded(v[i]))
        v[i] = corLdExpand(corNgsild.contextP, v[i], kaP, NULL, NULL);
    }
  }

  // Subscription-level lang (§ 7.2.7) — applied to LanguageMap attrs at notify time.
  CorNode* langP = corTreeLookup(itemP->subTree, "lang");
  itemP->lang = (langP != NULL && langP->type == CorString) ? langP->value.s : NULL;

  // localOnly (§ 5.2.6.5.2) - the local entities only: never fanned out to Context Sources (ldDistSub)
  CorNode* localOnlyP = corTreeLookup(itemP->subTree, "localOnly");
  itemP->localOnly = (localOnlyP != NULL) && (localOnlyP->type == CorBoolean) && (localOnlyP->value.b == true);

  // splitEntities (§ 5.2.6.5.2) - the member, else the deployment's default (--subSplitEntities)
  CorNode* splitP = corTreeLookup(itemP->subTree, "splitEntities");
  itemP->splitEntities = ((splitP != NULL) && (splitP->type == CorBoolean)) ? splitP->value.b : ldSubSplitEntities;

  // temporalQ (§ 5.2.6.5.2) - a Context Source Registration Subscription's: matched against a registration's
  // observationInterval / managementInterval (ldCsrTemporalMatch). Validated by ldCheckSubscription.
  itemP->tqTimerel      = NULL;
  itemP->tqTimeproperty = NULL;
  itemP->tqTimeAtNs     = 0;
  itemP->tqEndTimeAtNs  = 0;
  CorNode* temporalQP = corTreeLookup(itemP->subTree, "temporalQ");
  if ((temporalQP != NULL) && (temporalQP->type == CorObject))
  {
    CorNode* timerelP      = corTreeLookup(temporalQP, "timerel");
    CorNode* timeAtP       = corTreeLookup(temporalQP, "timeAt");
    CorNode* endTimeAtP    = corTreeLookup(temporalQP, "endTimeAt");
    CorNode* timepropertyP = corTreeLookup(temporalQP, "timeproperty");

    if ((timerelP != NULL) && (timerelP->type == CorString) && (timeAtP != NULL) && (timeAtP->type == CorString))
    {
      itemP->tqTimerel  = timerelP->value.s;
      itemP->tqTimeAtNs = (uint64_t) ldIsoToNanoseconds(timeAtP->value.s);
      if ((endTimeAtP != NULL) && (endTimeAtP->type == CorString))
        itemP->tqEndTimeAtNs = (uint64_t) ldIsoToNanoseconds(endTimeAtP->value.s);
      if ((timepropertyP != NULL) && (timepropertyP->type == CorString))
        itemP->tqTimeproperty = timepropertyP->value.s;
    }
  }

  // datasetId: list of dataset IDs to include in notifications (NULL = all instances)
  // Values are URIs or "@none" (default instance) — no expansion needed.
  CorNode* datasetIdP = corTreeLookup(itemP->subTree, LD_VOCAB_DATASET_ID);
  itemP->datasetIdV = watchedAttrsExtract(datasetIdP);  // reuse: builds NULL-term string array

  CorNode* expiresP = corTreeLookup(itemP->subTree, LD_VOCAB_EXPIRES_AT);
  if (expiresP != NULL && expiresP->type == CorString)
    itemP->expiresAt = ldIsoToNanoseconds(expiresP->value.s);

  // The write paths pass the format already parsed (and value-checked) by
  // ldCheckSubscription, so the string is matched only once. The cache-reload
  // path passes LdFormatUnset and we derive it from the stored tree: an absent
  // 'format' is the normalized default (ldFormatFromString(NULL) == LdFormatNone),
  // but a 'format' that is present and not a string is a corrupt stored document.
  if (format != LdFormatUnset)
    itemP->format = format;
  else
  {
    CorNode* formatP = corTreeLookup(notifP, LD_VOCAB_FORMAT);
    if (formatP != NULL && formatP->type != CorString)
    {
      COR_E("Corrupted DB: subscription '%s' has a non-string 'notification.format' — refusing to cache it", itemP->subId ? itemP->subId : "?");
      ldSubCacheItemFree(itemP);
      return NULL;
    }
    // A subscription notification format is always an entity representation,
    // never a temporal one — temporal=false.
    itemP->format = ldNotificationFormatFromString((formatP != NULL) ? formatP->value.s : NULL);
  }

  if (notifP != NULL)
  {
    CorNode* sysP = corTreeLookup(notifP, "sysAttrs");
    CorNode* showP = corTreeLookup(notifP, "showChanges");
    itemP->sysAttrs    = (sysP  != NULL && sysP->type  == CorBoolean && sysP->value.b == true);
    itemP->showChanges = (showP != NULL && showP->type == CorBoolean && showP->value.b == true);

#if COR_WITH_NGSIV2_FORMATS
    CorNode* onlyChangedP = corTreeLookup(notifP, "x-ngsiv2-onlyChangedAttrs");
    itemP->onlyChangedAttrs = (onlyChangedP != NULL) && (onlyChangedP->type == CorBoolean) && (onlyChangedP->value.b == true);

    CorNode* coveredP = corTreeLookup(notifP, "x-ngsiv2-covered");
    itemP->v2Covered = (coveredP != NULL) && (coveredP->type == CorBoolean) && (coveredP->value.b == true);

    //
    // x-ngsiv2-metadata - the names as given (the plugin expands them as it expands an NGSIv2 request's); its builtin
    // names set what the broker gives the plugin: the times (sysAttrs), the previous values (showChanges), the kind of
    // each change (v2ActionType)
    //
    itemP->v2MetadataV  = watchedAttrsExtract(corTreeLookup(notifP, "x-ngsiv2-metadata"));
    itemP->v2ActionType = false;

    for (int ix = 0; (itemP->v2MetadataV != NULL) && (itemP->v2MetadataV[ix] != NULL); ix++)
    {
      const char* name = itemP->v2MetadataV[ix];

      if      ((strcmp(name, "dateCreated") == 0) || (strcmp(name, "dateModified") == 0) || (strcmp(name, "dateDeleted") == 0))  itemP->sysAttrs = true;
      else if (strcmp(name, "previousValue") == 0)                                         itemP->showChanges  = true;
      else if (strcmp(name, "actionType") == 0)                                            itemP->v2ActionType = true;
    }

    //
    // notification.attributes naming NGSIv2's builtin attributes (expanded as the attributes are): alterationType - the
    // kind of change; dateCreated, dateModified, dateDeleted - the entity's times (sysAttrs)
    //
    itemP->v2AlterationType = false;

    if (ldFormatIsV2(itemP->format) && (itemP->notifAttrsV != NULL))
    {
      const char* alterationType = corLdExpand(corNgsild.contextP, "alterationType", kaP, NULL, NULL);
      const char* dateCreated    = corLdExpand(corNgsild.contextP, "dateCreated",    kaP, NULL, NULL);
      const char* dateModified   = corLdExpand(corNgsild.contextP, "dateModified",   kaP, NULL, NULL);
      const char* dateDeleted    = corLdExpand(corNgsild.contextP, "dateDeleted",    kaP, NULL, NULL);

      for (int ix = 0; itemP->notifAttrsV[ix] != NULL; ix++)
      {
        const char* name = itemP->notifAttrsV[ix];

        if      (strcmp(name, alterationType) == 0)                                        itemP->v2AlterationType = true;
        else if ((strcmp(name, dateCreated) == 0) || (strcmp(name, dateModified) == 0) || (strcmp(name, dateDeleted) == 0))  itemP->sysAttrs = true;
      }
    }
#endif

    //
    // notification.geometryProperty - the GeoProperty whose value is a GeoJSON notification's geometry, as
    // geometryProperty is a query's (TS 104-175 § 5.3.3.2). Expanded as notification.pick is
    //
    CorNode* geoP = corTreeLookup(notifP, "geometryProperty");

    if (geoP == NULL)    // not a core term: the member's name expanded by the @context
      geoP = corTreeLookup(notifP, corLdExpand(corNgsild.contextP, "geometryProperty", kaP, NULL, NULL));

    itemP->geometryProperty = NULL;
    if ((geoP != NULL) && (geoP->type == CorString) && (geoP->value.s[0] != 0))
      itemP->geometryProperty = corLdAlreadyExpanded(geoP->value.s) ? geoP->value.s : corLdExpand(ldSubContext(itemP->subTree, kaP), geoP->value.s, kaP, NULL, NULL);
  }

  // User-provided `jsonldContext` (the spec-visible field) wins; otherwise a
  // receiverInfo @context Link supplies the notification @context; otherwise
  // fall back to `_jcResolved`, the broker-filled internal URL written by
  // postSubscriptions when the user didn't supply one. (Precedence:
  // jsonldContext > receiverInfo Link > _jcResolved.)
  CorNode* jcP       = corTreeLookup(itemP->subTree, "jsonldContext");
  bool    explicitJc = (jcP != NULL && jcP->type == CorString);
  if (!explicitJc)
    jcP = corTreeLookup(itemP->subTree, "_jcResolved");
  itemP->contextUrl = (jcP != NULL && jcP->type == CorString) ? jcP->value.s : NULL;

  if (!explicitJc)
  {
    const char* riLink = riHeaderValue(itemP->receiverInfo, "Link");
    if (riLink != NULL && strstr(riLink, "json-ld#context") != NULL)
    {
      // Extract the URL between '<' and '>'. The receiverInfo Link is then NOT
      // re-emitted as a header — the broker emits this single @context Link.
      const char* lt = strchr(riLink, '<');
      const char* gt = (lt != NULL) ? strchr(lt, '>') : NULL;
      if (lt != NULL && gt != NULL && gt > lt + 1)
      {
        int   len = (int) (gt - (lt + 1));
        char* url = (char*) corAlloc(kaP, len + 1);
        if (url != NULL)
        {
          memcpy(url, lt + 1, len);
          url[len] = 0;
          itemP->contextUrl = url;
        }
      }
    }
  }

  CorNode* throttlingP = corTreeLookup(itemP->subTree, LD_VOCAB_THROTTLING);
  if (throttlingP != NULL)
  {
    if (throttlingP->type == CorFloat) itemP->throttling = throttlingP->value.f;
    if (throttlingP->type == CorInt)   itemP->throttling = (double) throttlingP->value.i;
  }

  //
  // Stats fields — present when this item came from a mongo-load (a prior
  // flush persisted them). Extract into cache fields and remove from the
  // stored subTree so nothing downstream produces duplicates.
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
    // last* timestamps are stored as int64 nanoseconds in mongo; tolerate
    // ISO strings for any older persisted docs.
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

    // Seed the "last flushed" watermarks to match what was just loaded —
    // no delta to flush yet on this freshly-loaded item.
    itemP->lastFlushedSent   = itemP->timesSent;
    itemP->lastFlushedFailed = itemP->timesFailed;

    // corTreeChildRemove only unlinks; subTree is a malloc clone (corTreeClone), so free
    // each stripped stat node or it leaks (definite-lost on reload of a sub that
    // had persisted stats — i.e. was flushed before a restart).
    if (tsP != NULL) { corTreeChildRemove(notifP, tsP); corTreeFree(tsP); }
    if (tfP != NULL) { corTreeChildRemove(notifP, tfP); corTreeFree(tfP); }
    if (lnP != NULL) { corTreeChildRemove(notifP, lnP); corTreeFree(lnP); }
    if (lsP != NULL) { corTreeChildRemove(notifP, lsP); corTreeFree(lsP); }
    if (lfP != NULL) { corTreeChildRemove(notifP, lfP); corTreeFree(lfP); }
  }

  //
  // § 10.5.2.4 — distributed-subscription mapping. Persisted as
  //   _subordinates: [ {"id": <remoteSubId>, "regId": <regId>, "runNo": N}, ... ]
  //   _subordinateRunNo: N
  // alongside the rest of the sub doc. Read into cache fields and strip
  // from subTree so the GET path doesn't echo them.
  //
  CorNode* subListP = corTreeLookup(itemP->subTree, "_subordinates");
  if (subListP != NULL)
  {
    if (subListP->type == CorArray)
    {
      LdSubSubordinate* tail = NULL;
      for (CorNode* entryP = subListP->value.head; entryP != NULL; entryP = entryP->next)
      {
        if (entryP->type != CorObject) continue;

        CorNode* idP   = corTreeLookup(entryP, "id");
        CorNode* regIdP = corTreeLookup(entryP, "regId");
        CorNode* runP  = corTreeLookup(entryP, "runNo");

        if (idP    == NULL || idP->type    != CorString) continue;
        if (regIdP == NULL || regIdP->type != CorString) continue;

        LdSubSubordinate* node = (LdSubSubordinate*) corCalloc(1, sizeof(LdSubSubordinate));
        node->remoteSubId = corStrdup(idP->value.s);
        node->regId       = corStrdup(regIdP->value.s);
        node->runNo       = (runP != NULL && runP->type == CorInt) ? (int) runP->value.i : 0;
        node->next        = NULL;

        if (tail == NULL) itemP->subordinateP = node;
        else              tail->next = node;
        tail = node;
      }
    }
    // corTreeChildRemove only unlinks; subTree is a malloc clone, so free the
    // stripped subordinate-list subtree or it is orphaned (definite-lost on
    // every add/reload of a sub that carried persisted subordinate data).
    corTreeChildRemove(itemP->subTree, subListP);
    corTreeFree(subListP);
  }

  CorNode* runNoP = corTreeLookup(itemP->subTree, "_subordinateRunNo");
  if (runNoP != NULL)
  {
    if (runNoP->type == CorInt)
      itemP->subordinateRunNo = (int) runNoP->value.i;
    corTreeChildRemove(itemP->subTree, runNoP);
    corTreeFree(runNoP);
  }

  return itemP;
}



// -----------------------------------------------------------------------------
//
// ldSubCacheItemAdd -
//
LdSubCacheItem* ldSubCacheItemAdd(LdSubCache* cacheP, CorNode* subTree, LdQNode* qExpr, LdFormat format)
{
  if (cacheP == NULL || subTree == NULL)
    return NULL;

  cacheReapRetired(cacheP);   // caller holds the wrlock (or single-threaded at load)

  LdSubCacheItem* itemP = ldSubCacheItemBuild(subTree, qExpr, format, &cacheP->alloc);
  if (itemP == NULL)
  {
    COR_E("out of memory for a subscription: it is not active here");
    return NULL;
  }

  //
  // Into the candidate index, and the cache's linked list. Not in the index, no entity would ever find it
  //
  if (indexAdd(cacheP, itemP) == false)
  {
    COR_E("out of memory for subscription '%s': it is not active here", (itemP->subId != NULL) ? itemP->subId : "?");
    indexRemove(cacheP, itemP);
    ldSubCacheItemFree(itemP);
    return NULL;
  }

  if (cacheP->last == NULL)
    cacheP->itemList = itemP;
  else
    cacheP->last->next = itemP;
  cacheP->last = itemP;

  itemP->seq = cacheP->nextSeq++;
  cacheP->itemCount++;

  return itemP;
}



// -----------------------------------------------------------------------------
//
// indexHash - FNV-1a of a key - its kind and its name - into the index's buckets
//
static unsigned int indexHash(char kind, const char* name)
{
  uint32_t h = (2166136261u ^ (unsigned char) kind) * 16777619u;

  for (const unsigned char* p = (const unsigned char*) name; *p != 0; p++)
    h = (h ^ *p) * 16777619u;

  return h % LD_SUB_INDEX_BUCKETS;
}



// -----------------------------------------------------------------------------
//
// indexKeyIs - is the entry's key this one: "i<entity id>" or "t<type>" - the two kinds of key never meet
//
static bool indexKeyIs(const char* key, char kind, const char* name)
{
  return (key[0] == kind) && (strcmp(&key[1], name) == 0);
}



// -----------------------------------------------------------------------------
//
// indexEntryAdd - the item under a key (kind 0: always a candidate), once
//
// Two of an item's selectors may have the same key ({type A, idPattern 1}, {type A, idPattern 2}). ldSubCacheCandidates
// counts on each item being at most once under a key. The entries of the item being added are the first of their list.
//
// false: no memory for it.
//
static bool indexEntryAdd(LdSubCache* cacheP, char kind, const char* name, LdSubCacheItem* itemP)
{
  LdSubIndexEntry** headP = (kind != 0) ? &cacheP->indexV[indexHash(kind, name)] : &cacheP->always;

  for (LdSubIndexEntry* oldP = *headP; (oldP != NULL) && (oldP->itemP == itemP); oldP = oldP->next)
  {
    if ((kind == 0) || (indexKeyIs(oldP->key, kind, name) == true))
      return true;
  }

  LdSubIndexEntry* entryP = (LdSubIndexEntry*) corMalloc(sizeof(LdSubIndexEntry));
  char*            key    = NULL;

  if (entryP == NULL)
    return false;

  if (kind != 0)
  {
    size_t len = strlen(name);

    key = (char*) corMalloc(len + 2);
    if (key == NULL)
    {
      free(entryP);
      return false;
    }

    key[0] = kind;
    memcpy(&key[1], name, len + 1);
  }

  entryP->key   = key;
  entryP->itemP = itemP;
  entryP->next  = *headP;
  *headP        = entryP;

  return true;
}



// -----------------------------------------------------------------------------
//
// selectorIndexable - can the selector be found by a key: an id, or a parsed type expression (an
// entity matching it has the first type of one of its OR groups)
//
static bool selectorIndexable(LdSubEntitySelector* selP)
{
  if (selP->id != NULL)
    return true;

  if (selP->typeExpr == NULL)                         // an idPattern alone, or a type never parsed
    return false;

  for (int g = 0; g < selP->typeExpr->groupCount; g++)
  {
    if ((selP->typeExpr->groupV[g].count < 1) || (selP->typeExpr->groupV[g].typeV[0] == NULL))
      return false;
  }

  return true;
}



// -----------------------------------------------------------------------------
//
// indexAdd - the item into the candidate index: under each of its selectors' keys, or always
//
// Always too if there is no memory for one of its keys: looked at for every entity, it misses none. false: not even that.
//
static bool indexAdd(LdSubCache* cacheP, LdSubCacheItem* itemP)
{
  bool indexable = (itemP->entitySelectors != NULL);

  for (LdSubEntitySelector* selP = itemP->entitySelectors; (selP != NULL) && indexable; selP = selP->next)
    indexable = selectorIndexable(selP);

  for (LdSubEntitySelector* selP = itemP->entitySelectors; (selP != NULL) && indexable; selP = selP->next)
  {
    if (selP->id != NULL)
      indexable = indexEntryAdd(cacheP, 'i', selP->id, itemP);
    else
    {
      for (int g = 0; (g < selP->typeExpr->groupCount) && indexable; g++)
        indexable = indexEntryAdd(cacheP, 't', selP->typeExpr->groupV[g].typeV[0], itemP);
    }
  }

  return (indexable == true) || (indexEntryAdd(cacheP, 0, NULL, itemP) == true);
}



// -----------------------------------------------------------------------------
//
// indexListRemove - every entry of the item off one list
//
static void indexListRemove(LdSubIndexEntry** headP, LdSubCacheItem* itemP)
{
  while (*headP != NULL)
  {
    if ((*headP)->itemP == itemP)
    {
      LdSubIndexEntry* goneP = *headP;

      *headP = goneP->next;
      free(goneP->key);
      free(goneP);
    }
    else
      headP = &(*headP)->next;
  }
}



// -----------------------------------------------------------------------------
//
// indexRemove - the item out of the candidate index
//
static void indexRemove(LdSubCache* cacheP, LdSubCacheItem* itemP)
{
  indexListRemove(&cacheP->always, itemP);

  for (LdSubEntitySelector* selP = itemP->entitySelectors; selP != NULL; selP = selP->next)
  {
    if (selP->id != NULL)
      indexListRemove(&cacheP->indexV[indexHash('i', selP->id)], itemP);
    else if (selP->typeExpr != NULL)
    {
      for (int g = 0; g < selP->typeExpr->groupCount; g++)
      {
        if ((selP->typeExpr->groupV[g].count < 1) || (selP->typeExpr->groupV[g].typeV[0] == NULL))
          continue;

        indexListRemove(&cacheP->indexV[indexHash('t', selP->typeExpr->groupV[g].typeV[0])], itemP);
      }
    }
  }
}



// -----------------------------------------------------------------------------
//
// seqCompare - candidates in the order of addition, the list's
//
static int seqCompare(const void* a, const void* b)
{
  uint64_t sa = (*(LdSubCacheItem* const*) a)->seq;
  uint64_t sb = (*(LdSubCacheItem* const*) b)->seq;

  return (sa < sb) ? -1 : ((sa > sb) ? 1 : 0);
}



// -----------------------------------------------------------------------------
//
// candidatesFromList - the items of one index list under the key (kind 0: all of them), appended
//
static int candidatesFromList(LdSubIndexEntry* listP, char kind, const char* name, LdSubCacheItem** vP, int n)
{
  for (LdSubIndexEntry* entryP = listP; entryP != NULL; entryP = entryP->next)
  {
    if ((kind == 0) || (indexKeyIs(entryP->key, kind, name) == true))
      vP[n++] = entryP->itemP;
  }

  return n;
}



// -----------------------------------------------------------------------------
//
// ldSubCacheCandidates -
//
int ldSubCacheCandidates(LdSubCache* cacheP, const char* entityId, CorNode* typeP, CorAlloc* kaP, LdSubCacheItem*** vPP)
{
  *vPP = NULL;

  if ((cacheP == NULL) || (cacheP->itemCount == 0))
    return 0;

  //
  // An entity without an id: every subscription (the index has nothing to look up)
  //
  if (entityId == NULL)
  {
    LdSubCacheItem** vP = (LdSubCacheItem**) corAlloc(kaP, cacheP->itemCount * sizeof(LdSubCacheItem*));
    int              n  = 0;

    if (vP == NULL)
      return 0;

    for (LdSubCacheItem* itemP = cacheP->itemList; itemP != NULL; itemP = itemP->next)
      vP[n++] = itemP;

    *vPP = vP;
    return n;
  }

  //
  // The always-list, the entity's id, each of its types - an item may be under several of them
  // (selectors on two of the entity's types): sorted by seq, the duplicates are neighbours
  //
  int typeN = 0;

  if ((typeP != NULL) && (typeP->type == CorString))
    typeN = 1;
  else if ((typeP != NULL) && (typeP->type == CorArray))
  {
    for (CorNode* tP = typeP->value.head; tP != NULL; tP = tP->next)
      typeN++;
  }

  int              max = cacheP->itemCount * (2 + typeN);    // an item at most once per key (one per selector kind)
  LdSubCacheItem** vP  = (LdSubCacheItem**) corAlloc(kaP, max * sizeof(LdSubCacheItem*));

  if (vP == NULL)
    return 0;

  int n = candidatesFromList(cacheP->always, 0, NULL, vP, 0);

  n = candidatesFromList(cacheP->indexV[indexHash('i', entityId)], 'i', entityId, vP, n);

  CorNode* oneP = ((typeP != NULL) && (typeP->type == CorString)) ? typeP : NULL;
  CorNode* tP   = (oneP != NULL) ? oneP : (((typeP != NULL) && (typeP->type == CorArray)) ? typeP->value.head : NULL);

  for (; tP != NULL; tP = (oneP != NULL) ? NULL : tP->next)
  {
    if (tP->type != CorString)
      continue;

    n = candidatesFromList(cacheP->indexV[indexHash('t', tP->value.s)], 't', tP->value.s, vP, n);
  }

  if (n > 1)
  {
    qsort(vP, n, sizeof(LdSubCacheItem*), seqCompare);

    int u = 1;
    for (int i = 1; i < n; i++)
    {
      if (vP[i] != vP[u - 1])
        vP[u++] = vP[i];
    }
    n = u;
  }

  *vPP = vP;
  return n;
}



// -----------------------------------------------------------------------------
//
// ldSubCacheItemLookup -
//
LdSubCacheItem* ldSubCacheItemLookup(LdSubCache* cacheP, const char* subId)
{
  if (cacheP == NULL || subId == NULL)
    return NULL;

  for (LdSubCacheItem* itemP = cacheP->itemList; itemP != NULL; itemP = itemP->next)
  {
    if (itemP->subId != NULL && strcmp(itemP->subId, subId) == 0)
      return itemP;
  }

  return NULL;
}



// -----------------------------------------------------------------------------
//
// ldSubCacheItemFree - free a single cache item and all its resources
//
void ldSubCacheItemFree(LdSubCacheItem* itemP)
{
  if (itemP->subId != NULL)
    free(itemP->subId);

  if (itemP->subTree != NULL)
    corTreeFree(itemP->subTree);

  entitySelectorsFree(itemP->entitySelectors);

  if (itemP->watchedAttrsV != NULL)
    free(itemP->watchedAttrsV);  // array only — strings are borrowed

  if (itemP->watchedDsV != NULL)
    free(itemP->watchedDsV);     // array only — strings are borrowed

  if (itemP->notifAttrsV != NULL)
    free(itemP->notifAttrsV);    // array only — strings are borrowed

  if (itemP->datasetIdV != NULL)
    free(itemP->datasetIdV);     // array only — strings are borrowed

  if (itemP->notifPickV != NULL)
    free(itemP->notifPickV);     // array only — the strings are borrowed or in the cache's allocator

  if (itemP->notifOmitV != NULL)
    free(itemP->notifOmitV);

  if (itemP->v2MetadataV != NULL)
    free(itemP->v2MetadataV);    // array only — strings are borrowed

  ldSubCacheSubordinatesFree(itemP->subordinateP);

  // § 5.2.6.5.2 throttling — drop any still-buffered (un-flushed) dirty entries.
  ldThrottleDirtyFree(itemP);
  pthread_mutex_destroy(&itemP->dirtyLock);

  // The parsed qExpr, csfExpr, scopeExpr, geoRel and the expanded names are in the cache's allocator, freed with the cache

  free(itemP);
}



// -----------------------------------------------------------------------------
//
// ldSubCacheItemRemove -
//
// Caller MUST hold the wrlock. Unlinks + frees the item — UNLESS a reader still
// has it pinned, in which case it is parked on retiredList (reaped later).
bool ldSubCacheItemRemove(LdSubCache* cacheP, const char* subId)
{
  if (cacheP == NULL || subId == NULL)
    return false;

  cacheReapRetired(cacheP);

  LdSubCacheItem* itemP = cacheP->itemList;
  LdSubCacheItem* prevP = NULL;

  while (itemP != NULL)
  {
    if (itemP->subId != NULL && strcmp(itemP->subId, subId) == 0)
    {
      if (prevP == NULL)
        cacheP->itemList = itemP->next;
      else
        prevP->next = itemP->next;

      if (itemP == cacheP->last)
        cacheP->last = prevP;

      indexRemove(cacheP, itemP);
      cacheP->itemCount--;

      cacheItemRetireOrFree(cacheP, itemP);
      return true;
    }

    prevP = itemP;
    itemP = itemP->next;
  }

  return false;
}



// -----------------------------------------------------------------------------
//
// ldSubCacheEmpty -
//
bool ldSubCacheEmpty(LdSubCache* cacheP)
{
  if (cacheP == NULL)
    return true;

  ldSubCacheRdLock(cacheP);
  bool empty = (cacheP->itemList == NULL);
  ldSubCacheUnlock(cacheP);

  return empty;
}



// -----------------------------------------------------------------------------
//
// ldSubCacheRelease -
//
void ldSubCacheRelease(LdSubCache* cacheP)
{
  if (cacheP == NULL)
    return;

  LdSubCacheItem* itemP = cacheP->itemList;

  while (itemP != NULL)
  {
    LdSubCacheItem* nextP = itemP->next;
    ldSubCacheItemFree(itemP);
    itemP = nextP;
  }

  itemP = cacheP->retiredList;
  while (itemP != NULL)
  {
    LdSubCacheItem* nextP = itemP->next;
    ldSubCacheItemFree(itemP);
    itemP = nextP;
  }

  for (int b = -1; b < LD_SUB_INDEX_BUCKETS; b++)       // -1: the always-list
  {
    LdSubIndexEntry** headP = (b < 0) ? &cacheP->always : &cacheP->indexV[b];

    while (*headP != NULL)
    {
      LdSubIndexEntry* goneP = *headP;

      *headP = goneP->next;
      free(goneP->key);
      free(goneP);
    }
  }

  corAllocBufferReset(&cacheP->alloc, false);          // the parsed trees (q, scopeQ, geoQ, ...) of every item
  pthread_rwlock_destroy(&cacheP->lock);
  free(cacheP);
}



// -----------------------------------------------------------------------------
//
// ldSubRunStateSave - the run state of an item about to be removed (LdSubRunState)
//
void ldSubRunStateSave(LdSubCacheItem* itemP, LdSubRunState* stateP)
{
  stateP->unflushedSent    = itemP->timesSent   - itemP->lastFlushedSent;
  stateP->unflushedFailed  = itemP->timesFailed - itemP->lastFlushedFailed;
  stateP->lastNotification = itemP->lastNotification;
  stateP->lastSuccess      = itemP->lastSuccess;
  stateP->lastFailure      = itemP->lastFailure;
  stateP->status           = itemP->status;
  stateP->failsInARow      = itemP->failsInARow;
}



// -----------------------------------------------------------------------------
//
// ldSubRunStateApply - the saved run state on the item rebuilt from the document: the unflushed notifications added to
// the stored counts (lastFlushed* stays as read: the next flush $inc's exactly them), each last time the later one,
// and x-ngsiv2-maxFailsLimit's count unless the status changed (a stopped subscription set active starts at 0)
//
void ldSubRunStateApply(LdSubCacheItem* itemP, LdSubRunState* stateP)
{
  itemP->timesSent   += stateP->unflushedSent;
  itemP->timesFailed += stateP->unflushedFailed;

  if (stateP->lastNotification > itemP->lastNotification) itemP->lastNotification = stateP->lastNotification;
  if (stateP->lastSuccess      > itemP->lastSuccess)      itemP->lastSuccess      = stateP->lastSuccess;
  if (stateP->lastFailure      > itemP->lastFailure)      itemP->lastFailure      = stateP->lastFailure;

  if (stateP->status == itemP->status)
    itemP->failsInARow = stateP->failsInARow;
}



// -----------------------------------------------------------------------------
//
// ldSubInCooldown - inside the cooldown (§ 5.2.6.6.1 endpoint.cooldown, else --cooldownMillis) after its last failed
// notification. A PATCH ends it: a failure before the subscription's modifiedAt (only a PATCH bumps it) counts not -
// a failure in the PATCH request itself (same request time) does.
//
bool ldSubInCooldown(LdSubCacheItem* itemP, uint64_t now)
{
  uint64_t lastFailure = __atomic_load_n(&itemP->lastFailure, __ATOMIC_RELAXED);   // another thread may be notifying it

  if ((lastFailure == 0) || (lastFailure < itemP->modifiedAt))
    return false;

  uint64_t cool = (itemP->cooldownNs != 0) ? itemP->cooldownNs : ldDefaultCooldownNs;

  return (now < lastFailure) || (now - lastFailure < cool);
}
