//
// FILE            ldDistSub.c
//
// AUTHOR          Ken Zangelin
//
// Copyright 2026 Seamware
// SPDX-License-Identifier: Apache-2.0
//
// Distributed-subscription fan-out — NGSI-LD § 10.5.2.4.
//
#include <pthread.h>                                   // pthread_mutex_t, pthread_mutex_lock, pthread_mutex_unlock
#include <stdio.h>                                     // snprintf
#include <stdlib.h>                                    // malloc, calloc
#include <string.h>                                    // strlen, strcmp, strdup, memcpy

#include "corBase/corMemory.h"                         // corCalloc, corStrdup
#include "corLog/corLog.h"                             // COR_W
#include "corAlloc/corAlloc.h"                         // corAlloc
#include "corAlloc/corAllocStrdup.h"                   // corAllocStrdup
#include "corAlloc/CorAlloc.h"                         // CorAlloc
#include "corTree/CorNode.h"                           // CorNode
#include "corJson/CorJson.h"                           // CorJson
#include "corTree/corTreeLookup.h"                     // corTreeLookup
#include "corTree/corTreeClone.h"                      // corTreeClone
#include "corTree/corTreeBuilder.h"                    // corTreeObject, corTreeArray, corTreeString, corTreeInteger, corTreeChildAdd, corTreeChildRemove
#include "corJson/corJsonRender.h"                     // corJsonFastRender
#include "corJson/corJsonRenderSize.h"                 // corJsonFastRenderSize

#include "corRest/CorRestState.h"                        // corRest
#include "corRest/CorRestVerb.h"                         // CorVerbPost, CorVerbDelete, CorVerbPatch
#include "corRest/CorRestKeyValue.h"                     // CorRestKeyValue
#include "corRest/corRestUrlValueEncode.h"               // corRestUrlValueEncode
#include "corJsonld/corLdInit.h"                         // CORLD_CORE_CONTEXT_URL

#include "corNgsild/CorNgsild.h"                         // ldBrokerHttpEndpoint
#include "corNgsild/ldStripSysAttrs.h"                  // ldStripSysAttrs
#include "corNgsild/LdSubCache.h"                       // LdSubCacheItem, LdSubSubordinate
#include "corNgsild/ldSubCache.h"                       // ldSubCacheRdLock, ldSubCacheUnlock
#include "corNgsild/LdRegCache.h"                       // LdRegCache, LdRegCacheItem
#include "corNgsild/ldRegCache.h"                       // ldRegOpSupported, ldRegCacheItemLookup, ldRegCacheRdLock
#include "corNgsild/LdOp.h"                             // LdOpCreateSubscription
#include "corNgsild/LdVocab.h"                          // LD_VOCAB_*
#include "corNgsild/ldDistOp.h"                         // ldDistOpSendReceive, ldDistOpCsrWouldLoop, ldDistOpForwardContext
#include "corNgsild/ldQRender.h"                        // ldQRender
#include "corNgsild/ldDistSub.h"                        // Own interface



// -----------------------------------------------------------------------------
//
// ldDistSubSubordinatesFragment - build {_subordinates, _subordinateRunNo}
//
CorNode* ldDistSubSubordinatesFragment(LdSubCacheItem* itemP, CorAlloc* allocP)
{
  if (itemP == NULL)
    return NULL;

  CorNode* fragP = corTreeObject(allocP, NULL);
  CorNode* arr  = corTreeArray(allocP, "_subordinates");

  for (LdSubSubordinate* sub = itemP->subordinateP; sub != NULL; sub = sub->next)
  {
    CorNode* entry = corTreeObject(allocP, NULL);
    if (sub->remoteSubId != NULL) corTreeChildAdd(entry, corTreeString(allocP, "id", sub->remoteSubId));
    if (sub->regId       != NULL) corTreeChildAdd(entry, corTreeString(allocP, "regId", sub->regId));
    corTreeChildAdd(entry, corTreeInteger(allocP, "runNo", (long long) sub->runNo));
    corTreeChildAdd(arr, entry);
  }

  corTreeChildAdd(fragP, arr);
  corTreeChildAdd(fragP, corTreeInteger(allocP, "_subordinateRunNo", (long long) itemP->subordinateRunNo));

  return fragP;
}



// -----------------------------------------------------------------------------
//
// regSubordinateTarget - the registration is one a subordinate subscription can go to
//
// Not an auxiliary one: § 10.5.2.4 forwards a Subscription to exclusive, redirect and inclusive registrations.
//
static bool regSubordinateTarget(LdRegCacheItem* regP, const char* ownAlias)
{
  if (regP->endpoint == NULL)                           return false;
  if (regP->mode == LdRegModeAuxiliary)                 return false;
  if (!ldRegOpSupported(regP, LdOpCreateSubscription))  return false;
  if (ldDistOpCsrWouldLoop(regP, ownAlias))             return false;

  return true;
}



// -----------------------------------------------------------------------------
//
// inList - one of the NULL-terminated names is 'name', or "*" (an NGSIv2 format's every attribute)
//
static bool inList(char** nameV, const char* name)
{
  for (int i = 0; nameV[i] != NULL; i++)
  {
    if ((strcmp(nameV[i], name) == 0) || (strcmp(nameV[i], "*") == 0))
      return true;
  }

  return false;
}



// -----------------------------------------------------------------------------
//
// infoAttrsMatch - the source has attributes the subscription is about (§ 9.4.2, attribute matching)
//
// What a source has none of, it cannot tell anything about: the watched attributes decide - only they trigger a
// notification - and, when every attribute is watched, those of the notification.
//
static bool infoAttrsMatch(LdSubCacheItem* itemP, LdRegInfo* infoP)
{
  char** wantedV = ((itemP->watchedAttrsV != NULL) && (itemP->watchedAttrsV[0] != NULL)) ? itemP->watchedAttrsV : itemP->notifAttrsV;

  if ((infoP->attributeNamesV == NULL) || (wantedV == NULL) || (wantedV[0] == NULL))
    return true;

  for (int i = 0; infoP->attributeNamesV[i] != NULL; i++)
  {
    if (inList(wantedV, infoP->attributeNamesV[i]) == true)
      return true;
  }

  return false;
}



// -----------------------------------------------------------------------------
//
// narrowType - the part of a selector's type expression (§ 7.2.2) a source of Entities of 'type' can match
//
// "A|B" is A at a source of A. "A;B" stays whole: the source may have an Entity of both, one of A alone is not asked
// for. NULL: nothing for the source - also for "*", which is about local Entities only (§ 5.2.6.6.3).
//
static const char* narrowType(LdSubEntitySelector* esP, const char* type, CorAlloc* allocP)
{
  if ((esP->typeExpr == NULL) || (type == NULL))
    return NULL;

  int size = 1;

  for (int g = 0; g < esP->typeExpr->groupCount; g++)
  {
    LdTypeGroup* groupP = &esP->typeExpr->groupV[g];

    if (inList(groupP->typeV, type) == false)
      continue;

    if (groupP->count == 1)
      return type;

    size += 3;                                          // '|', '(' and ')'
    for (int i = 0; i < groupP->count; i++)
      size += strlen(groupP->typeV[i]) + 1;
  }

  if (size == 1)
    return NULL;

  char* out = (char*) corAlloc(allocP, size);
  char* cP  = out;

  if (out == NULL)
    return NULL;

  for (int g = 0; g < esP->typeExpr->groupCount; g++)
  {
    LdTypeGroup* groupP = &esP->typeExpr->groupV[g];

    if (inList(groupP->typeV, type) == false)
      continue;

    if (cP != out)
      *cP++ = '|';

    for (int i = 0; i < groupP->count; i++)
    {
      int len = strlen(groupP->typeV[i]);

      *cP++ = (i == 0) ? '(' : ';';
      memcpy(cP, groupP->typeV[i], len);
      cP += len;
    }
    *cP++ = ')';
  }
  *cP = 0;

  return out;
}



// -----------------------------------------------------------------------------
//
// entitySelectorAdd - an EntitySelector into an entities[] array, once
//
static void entitySelectorAdd(CorNode* arr, const char* type, const char* id, const char* idPattern, CorAlloc* allocP)
{
  for (CorNode* p = arr->value.head; p != NULL; p = p->next)
  {
    CorNode*    idP  = corTreeLookup(p, "id");
    CorNode*    patP = corTreeLookup(p, "idPattern");
    const char* hasId  = (idP  != NULL) ? idP->value.s  : "";
    const char* hasPat = (patP != NULL) ? patP->value.s : "";

    if ((strcmp(corTreeLookup(p, "type")->value.s, type) == 0) &&
        (strcmp(hasId, (id != NULL) ? id : "") == 0) && (strcmp(hasPat, (idPattern != NULL) ? idPattern : "") == 0))
      return;
  }

  CorNode* entry = corTreeObject(allocP, NULL);

  corTreeChildAdd(entry, corTreeString(allocP, "type", type));
  if (id != NULL)
    corTreeChildAdd(entry, corTreeString(allocP, "id", id));
  if (idPattern != NULL)
    corTreeChildAdd(entry, corTreeString(allocP, "idPattern", idPattern));

  corTreeChildAdd(arr, entry);
}



// -----------------------------------------------------------------------------
//
// narrowEntities - intersect parent.entities with reg.information.entities
//
// The derived sub on a CSR should match only the slice the CSR actually
// claims, not the parent's full filter. Walks every (parent.selector ×
// reg.entityInfo) pair where types match and emits a narrowed entry per
// the rules below. If the resulting array is empty, returns NULL —
// caller skips the fanout.
//
// Rules (per pair where types match), with idPattern handled as
// "single-regex restriction" — only the first idPattern from each side
// is considered (NGSI-LD allows one per selector):
//
//   * both have explicit id    → emit if ids equal, else disjoint
//   * parent.id  + reg.idPat   → emit parent's id if it matches the
//                                regex, else disjoint
//   * parent.idPat + reg.id    → emit reg's id   if it matches the
//                                regex, else disjoint
//   * parent.id  alone         → emit parent's id   (parent narrower)
//   * reg.id     alone         → emit reg's id      (reg narrower)
//   * parent.idPat alone       → emit parent's idPattern
//   * reg.idPat   alone        → emit reg's idPattern
//   * both idPats              → emit parent's idPattern (subscriber's
//                                intent wins; the CSR is free to filter
//                                more strictly on its side)
//   * neither id nor idPat     → emit type only
//
// A RegistrationInfo with attributes but no entities (§ 5.2.6.6.5) is about any Entity: the parent's selector as it is.
//
static CorNode* narrowEntities(LdSubCacheItem* itemP, LdRegCacheItem* regP, CorAlloc* allocP)
{
  CorNode* arr = corTreeArray(allocP, "entities");

  for (LdSubEntitySelector* esP = itemP->entitySelectors; esP != NULL; esP = esP->next)
  {
    LdSubIdPattern* esPat = esP->idPatternList;

    for (LdRegInfo* infoP = regP->infoV; infoP != NULL; infoP = infoP->next)
    {
      if (infoAttrsMatch(itemP, infoP) == false)
        continue;

      if ((infoP->entityInfoV == NULL) && (infoP->attributeNamesV != NULL) && (esP->typeExpr != NULL))     // any Entity with the attributes
      {
        entitySelectorAdd(arr, esP->type, esP->id, ((esP->id == NULL) && (esPat != NULL)) ? esPat->source : NULL, allocP);
        continue;
      }

      for (LdRegEntityInfo* eiP = infoP->entityInfoV; eiP != NULL; eiP = eiP->next)
      {
        const char* type = narrowType(esP, eiP->type, allocP);

        if (type == NULL)
          continue;

        LdRegIdPattern* eiPat     = eiP->idPatternList;
        const char*     derivedId = NULL;
        const char*     derivedIdPattern = NULL;

        if (esP->id != NULL && eiP->id != NULL)
        {
          if (strcmp(esP->id, eiP->id) != 0) continue;     // disjoint
          derivedId = esP->id;
        }
        else if (esP->id != NULL && eiPat != NULL)
        {
          if (regexec(&eiPat->regex, esP->id, 0, NULL, 0) != 0) continue;
          derivedId = esP->id;
        }
        else if (esPat != NULL && eiP->id != NULL)
        {
          if (regexec(&esPat->regex, eiP->id, 0, NULL, 0) != 0) continue;
          derivedId = eiP->id;
        }
        else if (esP->id != NULL)             derivedId         = esP->id;
        else if (eiP->id != NULL)             derivedId         = eiP->id;
        else if (esPat != NULL)               derivedIdPattern  = esPat->source;
        else if (eiPat != NULL)               derivedIdPattern  = eiPat->source;
        // (both-pattern case falls through esPat branch above)

        entitySelectorAdd(arr, type, derivedId, derivedIdPattern, allocP);
      }
    }
  }

  return (arr->value.head != NULL) ? arr : NULL;
}



// -----------------------------------------------------------------------------
//
// endpointForRemote - notification.endpoint as a subordinate subscription on a Context Source gets it
//
// The subordinate's endpoint is this broker's callback (/ngsi-ld/ex/v1/notifications/{parent}). The
// subscriber's receiverInfo (Authorization and the like) and notifierInfo are for the subscriber's
// endpoint: this broker adds them when it re-dispatches the notification (postExNotification) - the
// Context Source gets neither. A PATCH (dropUri true) does not move the callback either: its uri is
// removed, and an endpoint - or a notification - left empty with it.
//
static void endpointForRemote(CorNode* notifP, bool dropUri)
{
  CorNode* endpointP = (notifP != NULL) ? corTreeLookup(notifP, LD_VOCAB_ENDPOINT) : NULL;

  if (endpointP == NULL)
    return;

  const char* names[] = { "receiverInfo", "notifierInfo", dropUri ? LD_VOCAB_URI : NULL };

  for (int ix = 0; ix < 3; ix++)
  {
    CorNode* nodeP = (names[ix] != NULL) ? corTreeLookup(endpointP, names[ix]) : NULL;

    if (nodeP != NULL)
      corTreeChildRemove(endpointP, nodeP);
  }

  if ((dropUri == true) && (endpointP->type == CorObject) && (endpointP->value.head == NULL))
    corTreeChildRemove(notifP, endpointP);
}



// -----------------------------------------------------------------------------
//
// splitReduce - a subordinate of a subscription with split entities (§ 10.5.x, splitEntities true)
//
// A Context Source may hold a part of an entity only: the members that filter on the entity's content - q, geoQ,
// scopeQ and x-ngsiv2-jexlExpression - are removed, and so are the notification's attributes, pick and omit. The broker filters the
// entity it assembles from every source (postExNotification). It merges the parts by § 8.5.3, which needs
// each attribute whole and its modifiedAt: the subordinate notifies normalized, with sysAttrs - and none of
// the members that reshape a notification (join, joinLevel, endpoint accept, the NGSIv2 renderings), which
// the broker applies when it notifies the subscriber.
//
// A PATCH fragment (whole false): only the members it carries - a format or a sysAttrs it changes is kept at
// normalized / true.
//
static void splitReduce(CorNode* subP, bool whole)
{
  const char* subNames[] = { "q", "geoQ", "scopeQ", "x-ngsiv2-jexlExpression", NULL };

  for (int ix = 0; subNames[ix] != NULL; ix++)
  {
    CorNode* nodeP = corTreeLookup(subP, subNames[ix]);

    if (nodeP != NULL)
      corTreeChildRemove(subP, nodeP);
  }

  CorNode* notifP = corTreeLookup(subP, LD_VOCAB_NOTIFICATION);

  if ((notifP == NULL) || (notifP->type != CorObject))
    return;

  const char* notifNames[] = { LD_VOCAB_ATTRIBUTES, "pick", "omit", "join", "joinLevel", "geometryProperty", "showChanges",
                               "x-ngsiv2-metadata", "x-ngsiv2-covered", "x-ngsiv2-onlyChangedAttrs", NULL };

  for (int ix = 0; notifNames[ix] != NULL; ix++)
  {
    CorNode* nodeP = corTreeLookup(notifP, notifNames[ix]);

    if (nodeP != NULL)
      corTreeChildRemove(notifP, nodeP);
  }

  CorNode* formatP   = corTreeLookup(notifP, LD_VOCAB_FORMAT);
  CorNode* sysAttrsP = corTreeLookup(notifP, "sysAttrs");

  if (formatP != NULL)   corTreeChildRemove(notifP, formatP);
  if (sysAttrsP != NULL) corTreeChildRemove(notifP, sysAttrsP);

  if ((whole == true) || (formatP != NULL))
    corTreeChildAdd(notifP, corTreeString(corRest.kallocP, LD_VOCAB_FORMAT, "normalized"));
  if ((whole == true) || (sysAttrsP != NULL))
    corTreeChildAdd(notifP, corTreeBoolean(corRest.kallocP, "sysAttrs", true));

  CorNode* endpointP = corTreeLookup(notifP, LD_VOCAB_ENDPOINT);
  CorNode* acceptP   = (endpointP != NULL) ? corTreeLookup(endpointP, "accept") : NULL;

  if (acceptP != NULL)
    corTreeChildRemove(endpointP, acceptP);
}



// -----------------------------------------------------------------------------
//
// memberRemove -
//
static void memberRemove(CorNode* objectP, const char* name)
{
  CorNode* nodeP = corTreeLookup(objectP, name);

  if (nodeP != NULL)
    corTreeChildRemove(objectP, nodeP);
}



// -----------------------------------------------------------------------------
//
// remoteReduce - what is this broker's own out of a subscription, or a PATCH of one, that goes to a Context Source
//
// The status, the timestamps (§ 6.4.5), the members the broker adds for itself (_xxx), the notification's counters - a
// Context Source keeps its own - and the @context: the forward goes out as application/json, with a Link header.
//
// q is stored in the broker's own form (ldQRenderStored) - for the Context Source it is written in the @context of that
// Link header.
//
static void remoteReduce(CorNode* subP, LdSubCacheItem* itemP, LdRegCacheItem* regP)
{
  static const char* counterV[] = { "timesSent", "timesFailed", "lastNotification", "lastSuccess", "lastFailure", "status" };

  memberRemove(subP, LD_VOCAB_STATUS);
  memberRemove(subP, "jsonldContext");
  memberRemove(subP, "@context");
  ldStripSysAttrs(subP);

  for (CorNode* p = subP->value.head; p != NULL; )
  {
    CorNode* nextP = p->next;

    if (p->name[0] == '_')
      corTreeChildRemove(subP, p);
    p = nextP;
  }

  CorNode* notifP = corTreeLookup(subP, LD_VOCAB_NOTIFICATION);

  if ((notifP != NULL) && (notifP->type == CorObject))
  {
    for (int i = 0; i < (int) (sizeof(counterV) / sizeof(counterV[0])); i++)
      memberRemove(notifP, counterV[i]);
  }

  CorNode* qP = corTreeLookup(subP, "q");

  if ((qP != NULL) && (qP->type == CorString) && (itemP->qExpr != NULL))
  {
    char* q = ldQRender(itemP->qExpr, ldDistOpForwardContext(regP), &corRest.kalloc, true);

    if (q != NULL)
      qP->value.s = q;
  }
}



// -----------------------------------------------------------------------------
//
// localOnlyForRemote - the CSR's management.localOnly (§ 5.2.6.6.6, § 8.6): the source is contacted with a local scope
//
// For a subscription that is its localOnly member (the HTTP binding's local parameter is not for /subscriptions).
//
static void localOnlyForRemote(CorNode* subP, LdRegCacheItem* regP)
{
  if (regP->localOnly == false)
    return;

  memberRemove(subP, "localOnly");
  corTreeChildAdd(subP, corTreeBoolean(corRest.kallocP, "localOnly", true));
}



// -----------------------------------------------------------------------------
//
// bodyRender - a tree as the body of a forwarded request
//
static char* bodyRender(CorNode* treeP, int* bodyLenP)
{
  char* buf = (char*) corAlloc(&corRest.kalloc, corJsonFastRenderSize(treeP) + 1);

  if (buf == NULL)
    return NULL;

  corJsonFastRender(treeP, buf);
  *bodyLenP = (int) strlen(buf);

  return buf;
}



// -----------------------------------------------------------------------------
//
// derivedSubBody - build the JSON-LD body for the derived subscription
//
// corTreeClones the local sub tree, strips what is the broker's own (remoteReduce),
// rewrites "id" and "notification.endpoint.uri", and replaces entities[] with the
// precomputed narrowed array.
//
static char* derivedSubBody(LdSubCacheItem* itemP,
                            LdRegCacheItem* regP,
                            CorNode*        narrowedEntities,
                            const char*     remoteSubId,
                            const char*     callbackUri,
                            int*            bodyLenP)
{
  CorNode* clone = corTreeClone(corRest.kallocP, itemP->subTree);
  if (clone == NULL)
    return NULL;

  remoteReduce(clone, itemP, regP);

  // Rewrite id
  CorNode* idP = corTreeLookup(clone, "id");
  if (idP != NULL && idP->type == CorString)
    idP->value.s = (char*) remoteSubId;
  else
  {
    CorNode* newIdP = corTreeString(corRest.kallocP, "id", remoteSubId);
    corTreeChildAdd(clone, newIdP);
  }

  // Rewrite notification.endpoint.uri so the remote calls back to us.
  CorNode* notifP   = corTreeLookup(clone, LD_VOCAB_NOTIFICATION);
  CorNode* endpointP = (notifP != NULL) ? corTreeLookup(notifP, LD_VOCAB_ENDPOINT) : NULL;
  CorNode* uriP     = (endpointP != NULL) ? corTreeLookup(endpointP, LD_VOCAB_URI) : NULL;
  if (uriP != NULL && uriP->type == CorString)
    uriP->value.s = (char*) callbackUri;

  endpointForRemote(notifP, false);

  if (itemP->splitEntities == true)
    splitReduce(clone, true);

  localOnlyForRemote(clone, regP);

  // Filter narrowing: the parent×reg intersection for the parent's entities[] - not empty, says the caller
  memberRemove(clone, LD_VOCAB_ENTITIES);
  corTreeChildAdd(clone, narrowedEntities);

  return bodyRender(clone, bodyLenP);
}



// -----------------------------------------------------------------------------
//
// subordinatesMutex - the links of every list of subordinates
//
// The lists change under LdRegCache.subordinatesLock, held while a Context Source is waited for. A notification from one
// needs the list meanwhile (ldDistSubNotifierRegId) - it may come before the answer to the POST - and waits for this only.
//
static pthread_mutex_t subordinatesMutex = PTHREAD_MUTEX_INITIALIZER;



// -----------------------------------------------------------------------------
//
// ldDistSubNotifierRegId - the registration whose Context Source has the subordinate 'remoteSubId', copied into allocP
//
const char* ldDistSubNotifierRegId(LdSubCacheItem* itemP, const char* remoteSubId, CorAlloc* allocP)
{
  const char* regId = NULL;

  if (remoteSubId == NULL)
    return NULL;

  pthread_mutex_lock(&subordinatesMutex);

  for (LdSubSubordinate* subP = itemP->subordinateP; subP != NULL; subP = subP->next)
  {
    if ((subP->remoteSubId != NULL) && (strcmp(subP->remoteSubId, remoteSubId) == 0))
    {
      regId = (subP->regId != NULL) ? corAllocStrdup(allocP, subP->regId) : NULL;
      break;
    }
  }

  pthread_mutex_unlock(&subordinatesMutex);
  return regId;
}



// -----------------------------------------------------------------------------
//
// subordinateAppend - append a (remoteSubId, regId, runNo) entry on itemP
//
static void subordinateAppend(LdSubCacheItem* itemP,
                              const char*     remoteSubId,
                              const char*     regId,
                              int             runNo)
{
  LdSubSubordinate* nodeP = (LdSubSubordinate*) corCalloc(1, sizeof(LdSubSubordinate));

  if (nodeP == NULL)
    return;

  nodeP->remoteSubId = (remoteSubId != NULL) ? corStrdup(remoteSubId) : NULL;
  nodeP->regId       = (regId       != NULL) ? corStrdup(regId)       : NULL;
  nodeP->runNo       = runNo;
  nodeP->next        = NULL;

  pthread_mutex_lock(&subordinatesMutex);

  LdSubSubordinate** lastP = &itemP->subordinateP;
  while (*lastP != NULL)
    lastP = &(*lastP)->next;
  *lastP = nodeP;

  pthread_mutex_unlock(&subordinatesMutex);
}



// -----------------------------------------------------------------------------
//
// segmentEncode - a subscription id as one segment of a URL's path
//
static const char* segmentEncode(const char* id)
{
  const char* encoded = corRestUrlValueEncode(id, &corRest.kalloc);
  int         slashes = 0;

  for (const char* p = encoded; *p != 0; p++)
  {
    if (*p == '/')
      ++slashes;
  }

  if (slashes == 0)
    return encoded;

  char* out = (char*) corAlloc(&corRest.kalloc, strlen(encoded) + 2 * slashes + 1);

  if (out == NULL)
    return encoded;

  char* o = out;

  for (const char* p = encoded; *p != 0; p++)
  {
    if (*p == '/')
    {
      memcpy(o, "%2F", 3);
      o += 3;
    }
    else
      *o++ = *p;
  }
  *o = 0;

  return out;
}



// -----------------------------------------------------------------------------
//
// urlBuild - <base><path><id>, the id percent-encoded where it needs to be
//
static char* urlBuild(const char* base, const char* path, const char* id)
{
  const char* segment = segmentEncode(id);
  int         size    = strlen(base) + strlen(path) + strlen(segment) + 1;
  char*       url     = (char*) corAlloc(&corRest.kalloc, size);

  if (url != NULL)
    snprintf(url, size, "%s%s%s", base, path, segment);

  return url;
}



// -----------------------------------------------------------------------------
//
// subordinateDelete - DELETE a subordinate at its Context Source, if that supports it (§ 10.5.2.4) - best effort
//
static bool subordinateDelete(LdSubCacheItem* itemP, LdSubSubordinate* sub, LdRegCacheItem* regP, const char* ownAlias)
{
  if ((regP->endpoint == NULL) || (sub->remoteSubId == NULL) || !ldRegOpSupported(regP, LdOpDeleteSubscription))
    return false;

  const char* errorDetail = NULL;
  int         status      = ldDistOpSendReceive(regP, CorVerbDelete, urlBuild(regP->endpoint, "/ngsi-ld/v1/subscriptions/", sub->remoteSubId),
                                                NULL, 0, ownAlias, &errorDetail, NULL, NULL);

  if ((status >= 200) && (status < 300))
    return true;

  COR_W("dist-sub DELETE: CSR %s remote sub %s for parent %s status=%d (%s)", sub->regId, sub->remoteSubId,
        (itemP->subId != NULL) ? itemP->subId : "?", status, (errorDetail != NULL) ? errorDetail : "");
  return false;
}



// -----------------------------------------------------------------------------
//
// subordinateUnlink - the mapping of a subordinate out of its subscription; returns the next one
//
static LdSubSubordinate* subordinateUnlink(LdSubSubordinate** prevP)
{
  LdSubSubordinate* gone = *prevP;

  pthread_mutex_lock(&subordinatesMutex);
  *prevP = gone->next;
  pthread_mutex_unlock(&subordinatesMutex);

  free(gone->remoteSubId);
  free(gone->regId);
  free(gone);

  return *prevP;
}



// -----------------------------------------------------------------------------
//
// fanoutToReg - POST a derived sub for itemP to a single CSR
//
// Caller is expected to have validated (regP supports CreateSubscription,
// no Via loop, no pre-existing subordinate for this regId). Returns true
// on 201; false otherwise — including the case where parent×reg entity
// intersection is empty (no overlap to forward).
//
static bool fanoutToReg(LdSubCacheItem* itemP, LdRegCacheItem* regP, const char* ownAlias)
{
  if (itemP == NULL || regP == NULL || regP->endpoint == NULL || ldBrokerHttpEndpoint == NULL)
    return false;
  if (itemP->subId == NULL)
    return false;

  // Compute the narrowed entity filter up-front. Empty intersection =
  // no slice to subscribe to on this CSR — bail before bumping runNo.
  CorNode* narrowed = narrowEntities(itemP, regP, corRest.kallocP);
  if (narrowed == NULL)
    return false;

  size_t parentLen = strlen(itemP->subId);

  int runNo = ++itemP->subordinateRunNo;

  // Derived sub id: "<parent>:<runNo>"
  char* derivedId = (char*) corAlloc(&corRest.kalloc, parentLen + 16);
  snprintf(derivedId, parentLen + 16, "%s:%d", itemP->subId, runNo);

  // Callback URI: "<our-endpoint>/ngsi-ld/ex/v1/notifications/<parent-sub-id>"
  char* callback = urlBuild(ldBrokerHttpEndpoint, "/ngsi-ld/ex/v1/notifications/", itemP->subId);
  char* url      = urlBuild(regP->endpoint, "/ngsi-ld/v1/subscriptions", "");
  int   bodyLen = 0;
  char* body    = derivedSubBody(itemP, regP, narrowed, derivedId, callback, &bodyLen);
  if ((body == NULL) || (callback == NULL) || (url == NULL))
    return false;

  const char* errorDetail = NULL;

  int status = ldDistOpSendReceive(regP, CorVerbPost, url, body, bodyLen, ownAlias,
                                   &errorDetail, NULL, NULL);

  if (status != 201)
  {
    COR_W("dist-sub fanout: CSR %s rejected derived sub for parent %s (status %d)",
          (regP->regId != NULL) ? regP->regId : "?", itemP->subId, status);
    return false;
  }

  subordinateAppend(itemP, derivedId, regP->regId, runNo);
  return true;
}



// Forward decl — definition is below, alongside the OnReg* helpers.
static bool hasSubordinateForReg(LdSubCacheItem* itemP, const char* regId);



// -----------------------------------------------------------------------------
//
// ldDistSubFanout -
//
int ldDistSubFanout(LdSubCacheItem*      itemP,
                    LdRegCache*          regCacheP,
                    const char*          ownAlias,
                    LdDistSubPersistFunc persistFunc,
                    void*                persistUserData)
{
  if (itemP == NULL || regCacheP == NULL || ldBrokerHttpEndpoint == NULL)
    return 0;
  if (itemP->subId == NULL || itemP->entitySelectors == NULL)
    return 0;

  // A subscription fanned out to registered Context Sources is a distributed
  // operation — off unless --distributed says so.
  if (ldDistributed == false)
    return 0;

  // localOnly (§ 5.2.6.5.2): the subscription pertains to the local entities only - no subordinates
  if (itemP->localOnly == true)
    return 0;

  int forwarded = 0;

  // Reg-cache walk under its rdlock — top-level reg lock (the sub-side
  // caller has already pinned its sub item and released the sub lock).
  // Inline forwards (fanoutToReg → remote POST) stay inside the shared
  // rdlock; it only delays the rare CSR writers.
  ldRegCacheSubordinatesRdLock(regCacheP);
  ldRegCacheRdLock(regCacheP);
  for (LdRegCacheItem* regP = regCacheP->itemList; regP != NULL; regP = regP->next)
  {
    if (!regSubordinateTarget(regP, ownAlias))
      continue;
    if (hasSubordinateForReg(itemP, regP->regId))      // the write of the registration found the subscription first
      continue;
    if (fanoutToReg(itemP, regP, ownAlias))
      forwarded++;
  }
  ldRegCacheUnlock(regCacheP);
  ldRegCacheSubordinatesUnlock(regCacheP);

  if (forwarded > 0 && persistFunc != NULL)
    persistFunc(itemP, persistUserData);

  return forwarded;
}



// -----------------------------------------------------------------------------
//
// ldDistSubCascadeDelete -
//
int ldDistSubCascadeDelete(LdSubCacheItem* itemP, LdRegCache* regCacheP, const char* ownAlias)
{
  if (itemP == NULL || regCacheP == NULL)
    return 0;

  // Nothing was ever fanned out with --distributed off, so there is nothing
  // subordinate to cascade to.
  if (ldDistributed == false)
    return 0;
  if (itemP->subordinateP == NULL)
    return 0;

  int deleted = 0;

  // Whole subordinate loop under the reg rdlock — each iteration does a
  // ldRegCacheItemLookup and then a remote DELETE using the looked-up
  // item's endpoint; the rdlock keeps regP alive across the I/O.
  ldRegCacheSubordinatesRdLock(regCacheP);
  ldRegCacheRdLock(regCacheP);
  for (LdSubSubordinate* sub = itemP->subordinateP; sub != NULL; sub = sub->next)
  {
    if (sub->regId == NULL || sub->remoteSubId == NULL)
      continue;

    LdRegCacheItem* regP = ldRegCacheItemLookup(regCacheP, sub->regId);
    if (regP == NULL || regP->endpoint == NULL)
    {
      COR_W("dist-sub cascade DELETE: CSR %s for parent %s no longer in cache — skip",
            sub->regId, (itemP->subId != NULL) ? itemP->subId : "?");
      continue;
    }

    if (subordinateDelete(itemP, sub, regP, ownAlias))
      deleted++;
  }
  ldRegCacheUnlock(regCacheP);
  ldRegCacheSubordinatesUnlock(regCacheP);

  return deleted;
}



// -----------------------------------------------------------------------------
//
// patchBody - the body of the PATCH of the subordinate at regP: the PATCH of the subscription, as derivedSubBody has it
//
// entitiesP: what the subscription's entities[] are for regP - they replace those of a PATCH that has any.
//
// NULL: nothing for the subordinates - a PATCH of what they do not carry (split entities: q, geoQ, scopeQ).
//
static char* patchBody(LdSubCacheItem* itemP, LdRegCacheItem* regP, CorNode* fragmentP, CorNode* entitiesP, int* bodyLenP)
{
  CorNode* clone = corTreeClone(corRest.kallocP, fragmentP);
  if (clone == NULL)
    return NULL;

  remoteReduce(clone, itemP, regP);
  if (regP->localOnly == true)
    memberRemove(clone, "localOnly");                  // it is true there, whatever the subscription's becomes

  if (itemP->splitEntities == true)
    splitReduce(clone, false);

  CorNode* notifP = corTreeLookup(clone, LD_VOCAB_NOTIFICATION);
  if (notifP != NULL)
  {
    endpointForRemote(notifP, true);
    if ((notifP->type == CorObject) && (notifP->value.head == NULL))
      corTreeChildRemove(clone, notifP);
  }

  if (corTreeLookup(clone, LD_VOCAB_ENTITIES) != NULL)
  {
    memberRemove(clone, LD_VOCAB_ENTITIES);
    corTreeChildAdd(clone, entitiesP);
  }

  if (clone->value.head == NULL)    // nothing for the subordinates (split entities: a PATCH of q only)
    return NULL;

  return bodyRender(clone, bodyLenP);
}



// -----------------------------------------------------------------------------
//
// ldDistSubReconcile -
//
int ldDistSubReconcile(LdSubCacheItem*      itemP,
                       CorNode*             fragmentP,
                       LdRegCache*          regCacheP,
                       const char*          ownAlias,
                       LdDistSubPersistFunc persistFunc,
                       void*                persistUserData)
{
  if (itemP == NULL || regCacheP == NULL || fragmentP == NULL)
    return 0;

  // A subscription reconciled against registered Context Sources is a
  // distributed operation — off unless --distributed says so.
  if (ldDistributed == false)
    return 0;

  bool  touched = false;
  int   changes = 0;

  //
  // splitEntities changed: what the subordinates carry changes with it (splitReduce) - a PATCH cannot remove a
  // member (q, attributes, ...), nor put one back that was never sent. Each is deleted and created again.
  //
  bool recreate = (corTreeLookup(fragmentP, "splitEntities") != NULL);

  // Both passes touch the reg cache (ldRegCacheItemLookup + the Pass-2
  // itemList walk) and do inline remote I/O against the looked-up items;
  // hold the reg rdlock across both. Top-level reg lock — the sub-side
  // caller has pinned its sub item and released the sub lock.
  ldRegCacheSubordinatesRdLock(regCacheP);
  ldRegCacheRdLock(regCacheP);

  //
  // Pass 1 — walk existing subordinates. If the parent×reg overlap
  // still holds, PATCH the remote with the user's fragment. If the
  // CSR is gone or the overlap is now empty, DELETE the remote and
  // unlink the local mapping.
  //
  LdSubSubordinate** prevP = &itemP->subordinateP;
  LdSubSubordinate*  sub   = itemP->subordinateP;

  while (sub != NULL)
  {
    LdRegCacheItem* regP = (sub->regId != NULL) ? ldRegCacheItemLookup(regCacheP, sub->regId) : NULL;

    CorNode* narrowed = NULL;
    if ((regP != NULL) && (regP->endpoint != NULL) && (itemP->localOnly == false) && (recreate == false))   // localOnly: every subordinate goes
      narrowed = narrowEntities(itemP, regP, corRest.kallocP);

    if (narrowed != NULL)
    {
      int   bodyLen = 0;
      char* body    = patchBody(itemP, regP, fragmentP, narrowed, &bodyLen);

      if ((body == NULL) || (sub->remoteSubId == NULL) || !ldRegOpSupported(regP, LdOpUpdateSubscription))    // nothing to send it
      {
        prevP = &sub->next;
        sub   = sub->next;
        continue;
      }

      char*       url         = urlBuild(regP->endpoint, "/ngsi-ld/v1/subscriptions/", sub->remoteSubId);
      const char* errorDetail = NULL;
      int status = ldDistOpSendReceive(regP, CorVerbPatch, url, body, bodyLen, ownAlias,
                                       &errorDetail, NULL, NULL);
      if (status >= 200 && status < 300)
        changes++;
      else
        COR_W("dist-sub reconcile PATCH: CSR %s remote sub %s for parent %s status=%d (%s)",
              sub->regId, sub->remoteSubId,
              (itemP->subId != NULL) ? itemP->subId : "?",
              status, (errorDetail != NULL) ? errorDetail : "");

      prevP = &sub->next;
      sub   = sub->next;
      continue;
    }

    // No longer matching — DELETE remote (best-effort) + unlink.
    if (regP != NULL)
      subordinateDelete(itemP, sub, regP, ownAlias);

    sub     = subordinateUnlink(prevP);
    touched = true;
    changes++;
  }

  //
  // Pass 2 — walk the reg cache for newly-matching CSRs that don't
  // already have a subordinate (parent.entities[] grew, or a CSR was
  // registered after this sub but before the patch took effect).
  //
  if (itemP->subId != NULL && itemP->entitySelectors != NULL && ldBrokerHttpEndpoint != NULL && itemP->localOnly == false)
  {
    for (LdRegCacheItem* regP = regCacheP->itemList; regP != NULL; regP = regP->next)
    {
      if (!regSubordinateTarget(regP, ownAlias))     continue;
      if (hasSubordinateForReg(itemP, regP->regId))  continue;

      if (fanoutToReg(itemP, regP, ownAlias))
      {
        changes++;
        touched = true;
      }
    }
  }
  ldRegCacheUnlock(regCacheP);
  ldRegCacheSubordinatesUnlock(regCacheP);

  if (touched && persistFunc != NULL)
    persistFunc(itemP, persistUserData);

  return changes;
}



// -----------------------------------------------------------------------------
//
// hasSubordinateForReg - true iff itemP already has a subordinate at regId
//
static bool hasSubordinateForReg(LdSubCacheItem* itemP, const char* regId)
{
  if (regId == NULL)
    return false;

  for (LdSubSubordinate* sub = itemP->subordinateP; sub != NULL; sub = sub->next)
  {
    if (sub->regId != NULL && strcmp(sub->regId, regId) == 0)
      return true;
  }
  return false;
}



// -----------------------------------------------------------------------------
//
// ldDistSubOnRegCreate -
//
int ldDistSubOnRegCreate(LdSubCache*          subCacheP,
                         LdRegCacheItem*      regItemP,
                         const char*          ownAlias,
                         LdDistSubPersistFunc persistFunc,
                         void*                persistUserData)
{
  if (subCacheP == NULL || regItemP == NULL || regItemP->endpoint == NULL)
    return 0;

  // A subscription forwarded to a registered Context Source is a distributed
  // operation — off unless --distributed says so.
  if (ldDistributed == false)
    return 0;
  if (!regSubordinateTarget(regItemP, ownAlias))
    return 0;

  int forwarded = 0;

  // Entity-sub cache walk under its rdlock (reg->sub — the reg writer holds
  // the subordinates' lock for writing). Inline fanout + persist stay inside the shared rdlock.
  ldSubCacheRdLock(subCacheP);
  for (LdSubCacheItem* itemP = subCacheP->itemList; itemP != NULL; itemP = itemP->next)
  {
    if (itemP->subId == NULL || itemP->entitySelectors == NULL)
      continue;
    if (itemP->localOnly == true)                                      // § 5.2.6.5.2: local entities only
      continue;
    if (hasSubordinateForReg(itemP, regItemP->regId))
      continue;

    if (fanoutToReg(itemP, regItemP, ownAlias))
    {
      forwarded++;
      if (persistFunc != NULL)
        persistFunc(itemP, persistUserData);
    }
  }
  ldSubCacheUnlock(subCacheP);

  return forwarded;
}



// -----------------------------------------------------------------------------
//
// ldDistSubOnRegDelete -
//
// Walk subCacheP; for each entity-sub, unlink every subordinate whose
// regId matches the CSR being deleted, sending DELETE on the remote
// best-effort. Caller invokes BEFORE removing the reg from regCacheP
// so endpoint / Via fields are still live.
//
int ldDistSubOnRegDelete(LdSubCache*          subCacheP,
                         LdRegCacheItem*      regItemP,
                         const char*          ownAlias,
                         LdDistSubPersistFunc persistFunc,
                         void*                persistUserData)
{
  if (subCacheP == NULL || regItemP == NULL || regItemP->regId == NULL)
    return 0;

  const char* regId   = regItemP->regId;
  int         cleaned = 0;

  // Entity-sub cache walk under its rdlock (reg->sub — the reg writer holds
  // the subordinates' lock for writing). Inline remote DELETEs + persist stay inside the rdlock.
  ldSubCacheRdLock(subCacheP);
  for (LdSubCacheItem* itemP = subCacheP->itemList; itemP != NULL; itemP = itemP->next)
  {
    LdSubSubordinate** prevP   = &itemP->subordinateP;
    LdSubSubordinate*  sub     = itemP->subordinateP;
    bool               touched = false;

    while (sub != NULL)
    {
      if (sub->regId == NULL || strcmp(sub->regId, regId) != 0)
      {
        prevP = &sub->next;
        sub   = sub->next;
        continue;
      }

      // Best-effort remote DELETE while we still have the reg item.
      subordinateDelete(itemP, sub, regItemP, ownAlias);

      sub = subordinateUnlink(prevP);
      cleaned++;
      touched = true;
    }

    if (touched && persistFunc != NULL)
      persistFunc(itemP, persistUserData);
  }
  ldSubCacheUnlock(subCacheP);

  return cleaned;
}



// -----------------------------------------------------------------------------
//
// sameString - both NULL, or both the same string
//
static bool sameString(const char* a, const char* b)
{
  if ((a == NULL) || (b == NULL))
    return a == b;

  return strcmp(a, b) == 0;
}



// -----------------------------------------------------------------------------
//
// entitiesRender - an entities[] array as JSON text, to tell two narrowings apart
//
static char* entitiesRender(CorNode* entitiesP)
{
  if (entitiesP == NULL)
    return NULL;

  char* buf = (char*) corAlloc(&corRest.kalloc, corJsonFastRenderSize(entitiesP) + 1);
  corJsonFastRender(entitiesP, buf);
  return buf;
}



// -----------------------------------------------------------------------------
//
// subordinateEntitiesPatch - PATCH a subordinate's entities[] at its Context Source
//
static bool subordinateEntitiesPatch(LdSubCacheItem*   itemP,
                                     LdSubSubordinate* sub,
                                     LdRegCacheItem*   regP,
                                     CorNode*          entitiesP,
                                     const char*       ownAlias)
{
  CorNode* bodyP = corTreeObject(corRest.kallocP, NULL);
  corTreeChildAdd(bodyP, entitiesP);

  int   bodyLen = corJsonFastRenderSize(bodyP);
  char* body    = (char*) corAlloc(&corRest.kalloc, bodyLen + 1);
  corJsonFastRender(bodyP, body);
  bodyLen = (int) strlen(body);

  const char* errorDetail = NULL;
  int         status      = ldDistOpSendReceive(regP, CorVerbPatch, urlBuild(regP->endpoint, "/ngsi-ld/v1/subscriptions/", sub->remoteSubId), body, bodyLen,
                                                ownAlias, &errorDetail, NULL, NULL);

  if (status >= 200 && status < 300)
    return true;

  COR_W("dist-sub on-reg-update PATCH: CSR %s remote sub %s for parent %s status=%d (%s)",
        sub->regId, sub->remoteSubId, (itemP->subId != NULL) ? itemP->subId : "?",
        status, (errorDetail != NULL) ? errorDetail : "");
  return false;
}



// -----------------------------------------------------------------------------
//
// ldDistSubOnRegUpdate -
//
// Per entity-sub, the registration before (oldRegP) and after (newRegP) the PATCH:
//
//   subordinate, still matching, same endpoint and tenant -> PATCH its entities[] if the narrowing changed
//   subordinate, no longer matching, or moved            -> DELETE it where it is (oldRegP), unlink it
//   no subordinate (or just deleted), matching now        -> POST a new one (newRegP)
//
int ldDistSubOnRegUpdate(LdSubCache*          subCacheP,
                         LdRegCacheItem*      oldRegP,
                         LdRegCacheItem*      newRegP,
                         const char*          ownAlias,
                         LdDistSubPersistFunc persistFunc,
                         void*                persistUserData)
{
  if (subCacheP == NULL || oldRegP == NULL || newRegP == NULL || newRegP->regId == NULL)
    return 0;

  // Subordinate subscriptions are a distributed operation — off unless --distributed says so.
  if (ldDistributed == false)
    return 0;

  bool newTarget = regSubordinateTarget(newRegP, ownAlias);
  bool moved     = !sameString(oldRegP->endpoint, newRegP->endpoint) || !sameString(oldRegP->tenant, newRegP->tenant);
  int  changes   = 0;

  // Entity-sub cache walk under its rdlock (reg->sub — the reg writer holds the subordinates' lock for writing), as ldDistSubOnRegCreate
  ldSubCacheRdLock(subCacheP);
  for (LdSubCacheItem* itemP = subCacheP->itemList; itemP != NULL; itemP = itemP->next)
  {
    if (itemP->subId == NULL || itemP->entitySelectors == NULL)
      continue;

    CorNode* narrowedP = (newTarget && (itemP->localOnly == false)) ? narrowEntities(itemP, newRegP, corRest.kallocP) : NULL;
    bool     touched   = false;

    LdSubSubordinate** prevP = &itemP->subordinateP;
    LdSubSubordinate*  sub   = itemP->subordinateP;

    while (sub != NULL)
    {
      if (sub->regId == NULL || strcmp(sub->regId, newRegP->regId) != 0)
      {
        prevP = &sub->next;
        sub   = sub->next;
        continue;
      }

      if ((narrowedP != NULL) && (moved == false))
      {
        // Still matching, where it was: its entities[] follow the registration's
        CorNode* wasP = narrowEntities(itemP, oldRegP, corRest.kallocP);
        char*    was  = entitiesRender(wasP);
        char*    now  = entitiesRender(narrowedP);

        if ((sub->remoteSubId != NULL) && !sameString(was, now) && ldRegOpSupported(newRegP, LdOpUpdateSubscription) &&
            subordinateEntitiesPatch(itemP, sub, newRegP, narrowedP, ownAlias))
          changes++;

        prevP = &sub->next;
        sub   = sub->next;
        continue;
      }

      // No longer matching, or the Context Source moved: DELETE it where it is (best-effort), unlink it
      subordinateDelete(itemP, sub, oldRegP, ownAlias);

      sub     = subordinateUnlink(prevP);
      touched = true;
      changes++;
    }

    // Matching now, no subordinate (or the one it had was just deleted): a new one
    if ((narrowedP != NULL) && !hasSubordinateForReg(itemP, newRegP->regId) && fanoutToReg(itemP, newRegP, ownAlias))
    {
      touched = true;
      changes++;
    }

    if (touched && persistFunc != NULL)
      persistFunc(itemP, persistUserData);
  }
  ldSubCacheUnlock(subCacheP);

  return changes;
}
