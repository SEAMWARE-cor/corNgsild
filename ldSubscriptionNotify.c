//
// FILE            ldSubscriptionNotify.c
//
// AUTHOR          Ken Zangelin
//
// Copyright 2026 Seamware
// SPDX-License-Identifier: Apache-2.0
//
// Subscription matching and notification delivery.
//
// Matching order (fast checks first, heavy last):
//   1. status:              skip paused / expired
//   2. notificationTrigger: does this op type match?
//   3. entities[].id:       exact match
//   4. entities[].idPattern: pre-compiled regex
//   5. entities[].type:     type match
//   6. watchedAttributes:   any overlap with changed attrs?
//   7. q:                   pre-parsed q-filter evaluation
//
#include <regex.h>                                     // regexec
#include <stdio.h>                                     // snprintf
#include <stdlib.h>                                    // qsort
#include <string.h>                                    // strcmp, strlen, strcpy, strcat
#include <time.h>                                      // time

#include "corBase/corMemory.h"                         // corMalloc
#include "corBase/corLibLog.h"                         // COR_LIB_W
#include "corBase/corTimeIso.h"                          // corTimeIso
#include "corBase/corHeaderIsCredential.h"               // corHeaderIsCredential
#include "corAlloc/corAlloc.h"                         // corAlloc
#include "corAlloc/CorAlloc.h"                         // CorAlloc
#include "corLog/corLog.h"                             // COR_T
#include "corTree/CorNode.h"                           // CorNode
#include "corTree/corTreeBuilder.h"                    // corTreeObject, corTreeString, corTreeArray, corTreeChildAdd
#include "corTree/corTreeChildReplace.h"               // corTreeChildReplace
#include "corTree/corTreeClone.h"                      // corTreeClone
#include "corTree/corTreeLookup.h"                     // corTreeLookup
#include "corJson/corJsonRenderSize.h"                 // corJsonFastRenderSize
#include "corJson/corJsonRender.h"                     // corJsonFastRender

#include "corRest/CorRestState.h"                        // corRest
#include "corRest/corRestClient.h"                       // CorRestClientRequest, etc.
#include "corRest/corRestClientAsync.h"                  // corRestClientAsyncOn, corRestClientAsyncSend
#include "corJsonld/corLdCompact.h"                      // corLdCompact
#include "corJsonld/corLdExpand.h"                       // corLdExpand
#include "corJsonld/corLdCompactTree.h"                  // corLdCompactTree, corLdCompactTreeWith
#include "corJsonld/corLdDownload.h"                     // corLdContextFromUrl

#include "corNgsild/ldTemporalValue.h"                    // ldTemporalFormFromStore, ldTemporalValueRender, ldTemporalPreviousKeyName
#include "corNgsild/ldInstanceWritten.h"                // ldInstanceWritten
#include "corNgsild/ldNotifyDefer.h"                    // ldNotifyChangeLevel
#include "corNgsild/ldTraceLevels.h"                    // LdTNotif*
#include "corNgsild/ldUrlPathShown.h"                   // ldUrlPathShown
#include "corNgsild/ldTypes.h"                          // ldFormatToString
#include "corNgsild/LdVocab.h"                          // LD_VOCAB_*
#include "corNgsild/CorNgsild.h"                        // corNgsild
#include "corNgsild/ldTenantHeader.h"                   // ldTenantHeaderAdd, ldSnapshotHeaderAdd
#include "corNgsild/ldReceiverInfoHeaders.h"           // ldReceiverInfoHeadersAdd
#include "corNgsild/ldHeaderIsTransport.h"             // ldHeaderIsTransport
#include "corNgsild/LdSubCache.h"                       // LdSubCache, LdSubCacheItem
#include "corNgsild/ldSubCache.h"                       // ldSubCacheRdLock, ldSubCacheItemPin, ...
#include "corNgsild/ldEntityToApi.h"                    // ldEntityToApi
#include "corNgsild/ldIsEntityKeyword.h"                // ldIsEntityKeyword
#include "corNgsild/ldStripSysAttrs.h"                  // ldStripSysAttrs
#include "corNgsild/ldEntityMatch.h"                    // ldEntityMatchQ, ldEntityMatchTypePattern
#include "corNgsild/ldToGeoJson.h"                     // ldToGeoJson
#include "corNgsild/ldConformanceDowngrade.h"          // ldConformanceDowngrade
#include "corNgsild/ldEntityMerge.h"                    // LdMergeReport
#include "corJsonld/corLdInit.h"                        // corLdCoreContext
#include "corJsonld/CorLdContext.h"                       // CorLdContext
#include "corNgsild/ldRender.h"                          // ldToConcise, ldToSimplified
#include "corNgsild/ldObjectList.h"                      // ldObjectListWrap
#include "corNgsild/ldPickOmit.h"                       // ldPickOmit
#include "corNgsild/ldLangReduce.h"                     // ldLangReduce
#include "corNgsild/ldNotifyStatsHook.h"                // ldNotifyStatsHookInvoke
#include "corNgsild/ldLinkedEntitiesHook.h"             // ldLinkedEntitiesHookInvoke
#include "corNgsild/ldNotifyTransport.h"                // ldNotifyIsHttp, ldNotifyTransportSend
#include "corNgsild/ldNotifyStream.h"                   // ldNotifyIsEventStream, ldNotifyStreamPut
#include "corNgsild/ldThrottleDirty.h"                  // ldThrottleDirtyUpsert/Drain/EntriesFree
#include "corNgsild/ldPeriodicLoop.h"                   // ldPeriodicLoopRegister
#include "corNgsild/ldTermId.h"                         // ldTermId, CorTerm*
#include "corNgsild/ldTermClass.h"                      // ldTermClass, LD_TC_ENTITY_MEMBER
#include "corNgsild/ldIdGenerate.h"                     // ldIdGenerate
#include "corNgsild/ldSysTimestamp.h"                   // ldSysTimestampToIso
#include "corRest/CorRestVerb.h"                        // CorRestVerb, corRestVerbFromString
#include "corNgsild/ldNotifyV2.h"                       // ldNotifyV2Hook, LdNotifyBody
#include "corNgsild/ldSubscriptionNotify.h"             // Own interface



// -----------------------------------------------------------------------------
//
// isoNow -
//
static void isoNow(char* buf, int bufSize)
{
  struct timespec ts;
  clock_gettime(CLOCK_REALTIME, &ts);

  (void) bufSize;                        // corTimeIso writes at most 31 bytes
  corTimeIso((int64_t) ts.tv_sec * 1000000000 + ts.tv_nsec, 3, false, buf);   // milliseconds, left out when zero
}



// -----------------------------------------------------------------------------
//
// triggerMatches - check if the operation matches the subscription's trigger bitmask
//
static bool triggerMatches(LdSubCacheItem* itemP, LdNotifyOp op, int reasonsMask)
{
  int mask = (itemP->triggerMask != 0) ? itemP->triggerMask : LD_TRIGGER_DEFAULT;

  //
  // Entity-level triggers
  //
  if (op == LdNotifyEntityCreate && (mask & LD_TRIGGER_ENTITY_CREATED)) return true;
  if (op == LdNotifyEntityDelete && (mask & LD_TRIGGER_ENTITY_DELETED)) return true;
  if (op == LdNotifyEntityUpdate && (mask & LD_TRIGGER_ENTITY_UPDATED)) return true;

  //
  // Entity create also triggers attributeCreated (all attrs are new) and
  // entity delete also triggers attributeDeleted (all attrs are gone).
  // The spec is silent on the symmetry — § 5.2.6.5.2 only says entityUpdated
  // = attrCreated + attrUpdated + attrDeleted — but the ETSI 046_22_12/13
  // fixtures expect the create/delete symmetry, so we follow them. When the
  // spec clarifies, we can revisit.
  //
  if (op == LdNotifyEntityCreate && (mask & LD_TRIGGER_ATTR_CREATED))
    return true;
  if (op == LdNotifyEntityDelete && (mask & LD_TRIGGER_ATTR_DELETED))
    return true;

  //
  // Attribute-level triggers — the per-entry reasonsMask was computed once
  // at defer time; the per-sub check is a single AND.
  //
  if (op == LdNotifyEntityUpdate &&
      (mask & reasonsMask & (LD_TRIGGER_ATTR_CREATED | LD_TRIGGER_ATTR_MODIFIED | LD_TRIGGER_ATTR_DELETED)) != 0)
    return true;

  return false;
}



// -----------------------------------------------------------------------------
//
// selectorMatches - check entity against a pre-parsed EntitySelector
//
// contextUrl: the subscription's @context - an x-ngsiv2-typePattern matches the type as it names it
//
static bool selectorMatches(LdSubEntitySelector* selP, const char* entityId, CorNode* entityTypeP, const char* contextUrl)
{
  // id first: a strcmp rejects all but one of the subscriptions to single entities - the type
  // expression is evaluated for that one only. Both must hold, so the order changes nothing else.
  if ((selP->id != NULL) && ((entityId == NULL) || (strcmp(entityId, selP->id) != 0)))
    return false;

  // Type check — use the parsed § 7.2.2 expression so (A|B), A&B and
  // !A operators match correctly. typeExpr is set whenever type is.
  if (selP->typeExpr != NULL && !ldEntityMatchType(entityTypeP, selP->typeExpr))
    return false;

  if ((selP->typePattern != NULL) && (ldEntityMatchTypePattern(&selP->typePattern->regex, entityTypeP, contextUrl, &corRest.kalloc) == false))
    return false;

  // id check (takes precedence over idPattern) - matched above
  if (selP->id != NULL)
    return true;

  // idPattern check (pre-compiled regex)
  if (selP->idPatternList != NULL && entityId != NULL)
  {
    for (LdSubIdPattern* ripP = selP->idPatternList; ripP != NULL; ripP = ripP->next)
    {
      if (regexec(&ripP->regex, entityId, 0, NULL, 0) == 0)
        return true;
    }
    return false;
  }

  return true;
}



// -----------------------------------------------------------------------------
//
// entitiesMatch - check entity against the cached entity selectors
//
static bool entitiesMatch(LdSubCacheItem* itemP, const char* entityId, CorNode* entityTypeP)
{
  if (itemP->entitySelectors == NULL)
    return true;  // no filter — matches all

  for (LdSubEntitySelector* selP = itemP->entitySelectors; selP != NULL; selP = selP->next)
  {
    if (selectorMatches(selP, entityId, entityTypeP, itemP->contextUrl))
      return true;
  }

  return false;
}



// -----------------------------------------------------------------------------
//
// watchedAttrsMatch - check if any changed attribute is watched
//
// entityP NULL (an update only): matched on the report alone, a watched instance ("attr@datasetId")
// counting as a match.
//
// An entry of watchedDsV names ONE instance ("attr@datasetId"): the change must
// then have written that instance, not just the Attribute.
//
static bool watchedAttrsMatch(LdSubCacheItem* itemP, CorNode* entityP, LdNotifyOp op, LdMergeReport* reportP)
{
  char** watchedV = itemP->watchedAttrsV;
  char** dsV      = itemP->watchedDsV;

  if (watchedV == NULL)
    return true;  // all attributes are watched

  if (op == LdNotifyEntityCreate || op == LdNotifyEntityDelete)
  {
    for (int i = 0; watchedV[i] != NULL; i++)
    {
      CorNode* attrP = corTreeLookup(entityP, watchedV[i]);

      if (attrP == NULL)
        continue;

      if ((dsV == NULL) || (dsV[i] == NULL) || (corTreeLookup(attrP, dsV[i]) != NULL))
        return true;
    }
    return false;
  }

  if (reportP != NULL && reportP->changes != NULL)
  {
    for (CorNode* chP = reportP->changes->value.head; chP != NULL; chP = chP->next)
    {
      CorNode* attrP = corTreeLookup(chP, "attr");
      if (attrP == NULL || attrP->type != CorString) continue;

      for (int i = 0; watchedV[i] != NULL; i++)
      {
        if (strcmp(watchedV[i], attrP->value.s) != 0)
          continue;

        if ((dsV == NULL) || (dsV[i] == NULL))
          return true;

        // Without the entity (ldSubscriptionUpdateMayMatch) the instance cannot be told: it may match
        if (entityP == NULL)
          return true;

        //
        // The post-change Attribute is the entity's own - absent when the change
        // removed it entirely. The reason cannot tell: deleting ONE instance is an
        // attributeDeleted too, with the Attribute's other instances still there.
        //
        if (ldInstanceWritten(corTreeLookup(chP, "preValue"), corTreeLookup(entityP, watchedV[i]), dsV[i]))
          return true;
      }
    }
  }

  return false;
}



// -----------------------------------------------------------------------------
//
// changeLevelsCompute - the LdNotifyOn level of each of an update entry's changes (its report), computed once into
// p->changeLevelV; the number of changes. The entries are the request's own (corNgsild.pendingV): no other thread sees
// them
//
static int changeLevelsCompute(LdNotifyPendingEntry* p)
{
  int changeN = 0;

  for (CorNode* chP = p->report.changes->value.head; chP != NULL; chP = chP->next)
    changeN++;

  if ((changeN == 0) || (p->changeLevelV != NULL))
    return changeN;

  p->changeLevelV = (unsigned char*) corAlloc(&corRest.kalloc, changeN);

  int ix = 0;
  for (CorNode* chP = p->report.changes->value.head; chP != NULL; chP = chP->next)
    p->changeLevelV[ix++] = (unsigned char) ldNotifyChangeLevel(p->entityP, chP);

  return changeN;
}



// -----------------------------------------------------------------------------
//
// notifyOnMatches - did the update change enough for the subscription's x-ngsiv2-notifyOn (LdNotifyOn.h)?
//
// One of its changes at the subscription's level, of a watched attribute when the subscription has watchedAttributes.
// Only updates are filtered: a create, a delete, and an update without a change report (nothing to tell) notify.
// The levels of an entry's changes are computed once, when the first subscription with a notifyOn asks: the entries
// are the request's own (corNgsild.pendingV), no other thread sees them.
//
static bool notifyOnMatches(LdSubCacheItem* itemP, LdNotifyPendingEntry* p)
{
  if ((p->op != LdNotifyEntityUpdate) || (p->hasReport == false) || (p->report.changes == NULL))
    return true;

#if COR_WITH_NGSIV2_FORMATS
  if (p->forced)                       // NGSIv2's forcedUpdate: a change, whatever it changed
    return true;
#endif

  if (changeLevelsCompute(p) == 0)
    return false;  // nothing changed

  char** watchedV = itemP->watchedAttrsV;
  int    ix       = 0;

  for (CorNode* chP = p->report.changes->value.head; chP != NULL; chP = chP->next, ix++)
  {
    if (p->changeLevelV[ix] < (unsigned char) itemP->notifyOn)
      continue;

    if (watchedV == NULL)
      return true;

    CorNode* attrP = corTreeLookup(chP, "attr");

    if ((attrP == NULL) || (attrP->type != CorString))
      continue;

    for (int w = 0; watchedV[w] != NULL; w++)
    {
      if (strcmp(watchedV[w], attrP->value.s) == 0)
        return true;
    }
  }

  return false;
}



// -----------------------------------------------------------------------------
//
// geoJsonGeomIri - the GeoProperty a GeoJSON notification's geometry comes from, expanded: notification.geometryProperty,
// location without it. NULL: not a GeoJSON notification
//
static const char* geoJsonGeomIri(LdSubCacheItem* itemP)
{
  if (itemP->endpointAccept != CorMimeGeoJson)
    return NULL;

  if (itemP->geometryProperty != NULL)
    return itemP->geometryProperty;

  return corLdExpand(corLdCoreContext(), "location", &corRest.kalloc, NULL, NULL);   // the name the entity has it by, as a query's (geoJsonGeomProtectSetup)
}



// -----------------------------------------------------------------------------
//
// geoJsonGeomForced - would the notification's projection (attributes, pick, omit) leave out the geometry's GeoProperty?
//
// As for a query (§ 5.3.3.2): the geometry is taken from the entity before the projection - the GeoProperty is kept
// through it for the geometry, and left out of "properties" when the projection would have left it out.
//
static bool geoJsonGeomForced(LdSubCacheItem* itemP, const char* geomIri)
{
  char** keepV = (itemP->notifPickV != NULL) ? itemP->notifPickV : itemP->notifAttrsV;

  if (keepV != NULL)
  {
    for (int ix = 0; keepV[ix] != NULL; ix++)
      if ((strcmp(keepV[ix], geomIri) == 0) || (strcmp(keepV[ix], "*") == 0))   // "*": an NGSIv2 format's every attribute
        return false;
    return true;
  }

  for (int ix = 0; (itemP->notifOmitV != NULL) && (itemP->notifOmitV[ix] != NULL); ix++)
    if (strcmp(itemP->notifOmitV[ix], geomIri) == 0)
      return true;

  return false;
}



// -----------------------------------------------------------------------------
//
// previousKeyOf - the showChanges member for an Attribute of type typeStr: previousValue, previousObject, ...
//
// Type names differ in their first character but for 'L' (LanguageProperty, ListProperty, ListRelationship),
// which typeStr[1] and typeStr[4] settle
//
static const char* previousKeyOf(const char* typeStr)
{
  switch (typeStr[0])
  {
  case 'R': return "previousObject";
  case 'V': return "previousVocab";
  case 'J': return "previousJson";
  case 'L':
    if      (typeStr[1] == 'a') return "previousLanguageMap";  // LanguageProperty
    else if (typeStr[4] == 'P') return "previousValueList";    // ListProperty
    else if (typeStr[4] == 'R') return "previousObjectList";   // ListRelationship
    break;
  }

  return "previousValue";
}



// -----------------------------------------------------------------------------
//
// temporalPrevious - a user-defined TemporalProperty's previous time (an int64, as stored): its text, under the key
// of its form - previousDateTime, previousDate, previousTime
//
static void temporalPrevious(CorNode* instP, const char* typeStr, CorNode* prevP)
{
  if ((strcmp(typeStr, "TemporalProperty") != 0) || (prevP->type != CorInt))
    return;

  LdTemporalForm form = ldTemporalFormFromStore(corTreeLookup(instP, "@form"));
  char*          text = (char*) corAlloc(corRest.kallocP, 40);

  if (text == NULL)
    return;

  ldTemporalValueRender(form, prevP->value.i, text);
  prevP->type    = CorString;
  prevP->value.s = text;
  ldNodeRename(prevP, (char*) ldTemporalPreviousKeyName(form));
}



// -----------------------------------------------------------------------------
//
// deletedMarkerTimes - an Attribute deletion's marker (an Entity update's, not an Entity deletion's) gets the
// createdAt and modifiedAt of the instance it stands for - dsKey's in preValP, the Attribute before the change, in
// storage form - when the subscription has sysAttrs: the system generated sub-attributes are provided (TS 104-175
// clause 10.5.7). Left in storage form (nanoseconds), as the marker's deletedAt: ldEntityToApi renders all three.
// A change with no preValue (batch and merge paths) has no times to give.
//
static void deletedMarkerTimes(CorNode* markerP, CorNode* preValP, const char* dsKey)
{
  if ((preValP == NULL) || (preValP->type != CorObject))
    return;

  CorNode* instP = corTreeLookup(preValP, dsKey);

  if ((instP == NULL) || (instP->type != CorObject))
    return;

  CorNode* createdP  = corTreeLookup(instP, LD_VOCAB_CREATED_AT);
  CorNode* modifiedP = corTreeLookup(instP, LD_VOCAB_MODIFIED_AT);

  if (createdP != NULL)   corTreeChildAdd(markerP, corTreeClone(corRest.kallocP, createdP));
  if (modifiedP != NULL)  corTreeChildAdd(markerP, corTreeClone(corRest.kallocP, modifiedP));
}



// -----------------------------------------------------------------------------
//
// deletedInstanceMarker - an Entity deletion's marker for one instance of an Attribute (instP, storage form,
// named by its dsKey): { type, <value|object|...>: "urn:ngsi-ld:null", [datasetId], [createdAt, modifiedAt,
// deletedAt with sysAttrs], [previous<X> with showChanges] } - a LanguageProperty's languageMap is
// {"@none": "urn:ngsi-ld:null"} (TS 104-175 clause 10.5.7, for every deleted Attribute, an Entity
// deletion's included; ETSI 046_37's fixture with the bare marker contradicts the clause and 046_34_04).
// The node is unnamed.
//
static CorNode* deletedInstanceMarker(LdSubCacheItem* itemP, CorNode* instP, const char* deletedIso)
{
  const char* typeStr = "Property";
  CorNode*    tNodeP  = corTreeLookup(instP, "type");

  if ((tNodeP != NULL) && (tNodeP->type == CorString))
    typeStr = tNodeP->value.s;

  CorNode* markerP = corTreeObject(corRest.kallocP, NULL);
  corTreeChildAdd(markerP, corTreeString(corRest.kallocP, "type", typeStr));

  const char* primaryKey = "value";
  switch (typeStr[0])
  {
  case 'R': primaryKey = "object"; break;
  case 'V': primaryKey = "vocab";  break;
  case 'J': primaryKey = "json";   break;
  case 'T': primaryKey = ldTemporalKeyName(ldTemporalFormFromStore(corTreeLookup(instP, "@form"))); break;   // TemporalProperty
  case 'L':
    if      (typeStr[1] == 'a') primaryKey = "languageMap";  // LanguageProperty
    else if (typeStr[4] == 'P') primaryKey = "valueList";    // ListProperty
    else if (typeStr[4] == 'R') primaryKey = "objectList";   // ListRelationship
    break;
  }

  if (strcmp(primaryKey, "languageMap") == 0)
  {
    CorNode* lmapP = corTreeObject(corRest.kallocP, "languageMap");
    corTreeChildAdd(lmapP, corTreeString(corRest.kallocP, "@none", LD_VOCAB_NGSILD_NULL));
    corTreeChildAdd(markerP, lmapP);
  }
  else
    corTreeChildAdd(markerP, corTreeString(corRest.kallocP, primaryKey, LD_VOCAB_NGSILD_NULL));

  if ((instP->name != NULL) && (strcmp(instP->name, "@none") != 0))
    corTreeChildAdd(markerP, corTreeString(corRest.kallocP, LD_VOCAB_DATASET_ID, instP->name));

  if (itemP->sysAttrs)
  {
    //
    // Storage holds createdAt/modifiedAt as CorInt nanoseconds; an Entity deletion's body skips
    // ldEntityToApi, so they become ISO 8601 here
    //
    CorNode* createdP  = corTreeLookup(instP, LD_VOCAB_CREATED_AT);
    CorNode* modifiedP = corTreeLookup(instP, LD_VOCAB_MODIFIED_AT);
    char     iso[48];

    if ((createdP != NULL) && (createdP->type == CorInt))
    {
      ldSysTimestampToIso(createdP->value.i, iso, sizeof(iso));
      corTreeChildAdd(markerP, corTreeString(corRest.kallocP, LD_VOCAB_CREATED_AT, iso));
    }
    else if (createdP != NULL)
      corTreeChildAdd(markerP, corTreeClone(corRest.kallocP, createdP));

    if ((modifiedP != NULL) && (modifiedP->type == CorInt))
    {
      ldSysTimestampToIso(modifiedP->value.i, iso, sizeof(iso));
      corTreeChildAdd(markerP, corTreeString(corRest.kallocP, LD_VOCAB_MODIFIED_AT, iso));
    }
    else if (modifiedP != NULL)
      corTreeChildAdd(markerP, corTreeClone(corRest.kallocP, modifiedP));

    if (deletedIso[0] != 0)
      corTreeChildAdd(markerP, corTreeString(corRest.kallocP, "deletedAt", deletedIso));
  }

  //
  // showChanges (§ 10.5.7 / § 5.2.6.7.3): the instance's value before the deletion. Storage keeps every primary
  // key as "value"; the previous<X> name comes from the type. Not in the simplified format
  //
  if (itemP->showChanges && (itemP->format != LdFormatSimplified))
  {
    CorNode* preValP = corTreeLookup(instP, "value");

    if (preValP != NULL)
    {
      CorNode* prevP = corTreeClone(corRest.kallocP, preValP);
      ldNodeRename(prevP, (char*) previousKeyOf(typeStr));
      temporalPrevious(instP, typeStr, prevP);
      corTreeChildAdd(markerP, prevP);
    }
  }

  return markerP;
}



#if COR_WITH_NGSIV2_FORMATS
// -----------------------------------------------------------------------------
//
// actionTypeSet - an attribute of a notification's entity (an object, or the array of its instances) marked with the
// kind of change that wrote it: x-ngsiv2-actionType, once
//
static void actionTypeSet(CorNode* attrP, const char* actionType)
{
  bool     array = (attrP->type == CorArray);
  CorNode* instP = array ? attrP->value.head : attrP;

  for (; instP != NULL; instP = array ? instP->next : NULL)
  {
    if ((instP->type == CorObject) && (corTreeLookup(instP, "x-ngsiv2-actionType") == NULL))
      corTreeChildAdd(instP, corTreeString(corRest.kallocP, "x-ngsiv2-actionType", actionType));
  }
}



// -----------------------------------------------------------------------------
//
// v2ActionTypeAdd - NGSIv2's actionType (notification.x-ngsiv2-metadata names it): each attribute of the notification's
// entity that the change wrote is marked with how - "append" (created), "update" (modified), "delete" (deleted)
//
// An entity created: every attribute is "append"; deleted: "delete". An update: the attributes of its change report;
// one with no report (a throttled notification, the entity as it is now) marks nothing.
//
static void v2ActionTypeAdd(CorNode* entityP, LdNotifyOp op, LdMergeReport* reportP)
{
  if (op != LdNotifyEntityUpdate)
  {
    const char* actionType = (op == LdNotifyEntityCreate) ? "append" : "delete";

    for (CorNode* attrP = entityP->value.head; attrP != NULL; attrP = attrP->next)
    {
      if ((attrP->name != NULL) && ((ldTermClass[ldTermId(attrP)] & LD_TC_ENTITY_MEMBER) == 0) && ((attrP->type == CorObject) || (attrP->type == CorArray)))
        actionTypeSet(attrP, actionType);
    }

    return;
  }

  if ((reportP == NULL) || (reportP->changes == NULL))
    return;

  for (CorNode* chP = reportP->changes->value.head; chP != NULL; chP = chP->next)
  {
    CorNode* nameP   = corTreeLookup(chP, "attr");
    CorNode* reasonP = corTreeLookup(chP, "reason");

    if ((nameP == NULL) || (nameP->type != CorString) || (reasonP == NULL) || (reasonP->type != CorString))
      continue;

    CorNode* attrP = corTreeLookup(entityP, nameP->value.s);

    if ((attrP == NULL) || ((ldTermClass[ldTermId(attrP)] & LD_TC_ENTITY_MEMBER) != 0) || ((attrP->type != CorObject) && (attrP->type != CorArray)))
      continue;

    if      (strcmp(reasonP->value.s, "attributeCreated") == 0)  actionTypeSet(attrP, "append");
    else if (strcmp(reasonP->value.s, "attributeDeleted") == 0)  actionTypeSet(attrP, "delete");
    else                                                         actionTypeSet(attrP, "update");
  }
}



// -----------------------------------------------------------------------------
//
// v2AlterationTypeAdd - NGSIv2's builtin alterationType (notification.attributes names it): the notified entity carries
// x-ngsiv2-alterationType, the kind of change - entityCreate, entityDelete; for an update entityChange when one of its
// changes reached a type or a sub-attribute (LdNotifyOnChange) or it was forced (options=forcedUpdate), else entityUpdate (written again, nothing changed - and
// an update with no change report, a throttled notification)
//
static void v2AlterationTypeAdd(CorNode* entityP, LdNotifyPendingEntry* penP)
{
  const char* alterationType = "entityUpdate";

  if      (penP->op == LdNotifyEntityCreate)  alterationType = "entityCreate";
  else if (penP->op == LdNotifyEntityDelete)  alterationType = "entityDelete";
  else if (penP->forced == true)              alterationType = "entityChange";     // NGSIv2's forcedUpdate
  else if ((penP->hasReport == true) && (penP->report.changes != NULL))
  {
    int changeN = changeLevelsCompute(penP);

    for (int ix = 0; ix < changeN; ix++)
    {
      if (penP->changeLevelV[ix] >= (unsigned char) LdNotifyOnChange)
      {
        alterationType = "entityChange";
        break;
      }
    }
  }

  corTreeChildAdd(entityP, corTreeString(corRest.kallocP, "x-ngsiv2-alterationType", alterationType));
}
#endif



// -----------------------------------------------------------------------------
//
// buildNotifDataEntry - clone + transform one entity for a notification's data[]
//
// Applies, in order: datasetId filter, ldEntityToApi, strip sys attrs,
// notification.attributes filter, notification.format. Returns a fresh
// CorNode suitable for direct insertion into the notification's data[].
//
static CorNode* buildNotifDataEntry(LdSubCacheItem*      itemP,
                                   LdNotifyPendingEntry* penP)
{
  CorNode*        entityP     = penP->entityP;
  LdNotifyOp      op          = penP->op;
  LdMergeReport*  reportP     = penP->hasReport ? &penP->report : NULL;
  uint64_t        deletedAtNs = penP->deletedAtNs;

  //
  // Entity delete (§ 10.5.7): {id, type, deletedAt}. sysAttrs adds
  // createdAt/modifiedAt from the pre-delete snapshot.
  //
  // When the subscription matched via attributeDeleted (because deleting
  // an entity also deletes its attributes — see triggerMatches comment),
  // additionally include each watched attribute as the extended null-marker
  // form { type, value/object: "urn:ngsi-ld:null" } - languageMap: {"@none": "urn:ngsi-ld:null"}
  // for a LanguageProperty (TS 104-175 clause 10.5.7) - matching ETSI 046_22_12/13. Subscriptions watching all attributes (no
  // watchedAttributes filter) get every attribute the pre-delete entity
  // carried.
  //
  // An NGSIv2 format is not: NGSIv2 notifies a deleted entity as it was (the pre-delete snapshot, through the path
  // below, as an update's entity) - its alterationType tells the delete
  //
  if ((op == LdNotifyEntityDelete) && (ldFormatIsV2(itemP->format) == false))
  {
    CorNode* out = corTreeObject(corRest.kallocP, NULL);

    CorNode* srcId  = corTreeLookup(entityP, "id");
    CorNode* srcType = corTreeLookup(entityP, "type");
    if (srcId   != NULL) corTreeChildAdd(out, corTreeClone(corRest.kallocP, srcId));
    if (srcType != NULL) corTreeChildAdd(out, corTreeClone(corRest.kallocP, srcType));

    char     deletedIso[48];
    deletedIso[0] = 0;
    if (deletedAtNs != 0)
    {
      ldSysTimestampToIso((long long) deletedAtNs, deletedIso, sizeof(deletedIso));
      corTreeChildAdd(out, corTreeString(corRest.kallocP, "deletedAt", deletedIso));
    }

    if (itemP->sysAttrs)
    {
      // Storage holds createdAt/modifiedAt as CorInt (nanoseconds since
      // epoch); the entity-delete body skips the ldEntityToApi pipeline
      // that normally rewrites these to ISO 8601 strings, so do the
      // conversion inline here.
      CorNode* srcCreated = corTreeLookup(entityP, LD_VOCAB_CREATED_AT);
      CorNode* srcModified = corTreeLookup(entityP, LD_VOCAB_MODIFIED_AT);
      if (srcCreated != NULL && srcCreated->type == CorInt)
      {
        char iso[48];
        ldSysTimestampToIso(srcCreated->value.i, iso, sizeof(iso));
        corTreeChildAdd(out, corTreeString(corRest.kallocP, LD_VOCAB_CREATED_AT, iso));
      }
      else if (srcCreated != NULL)
        corTreeChildAdd(out, corTreeClone(corRest.kallocP, srcCreated));
      if (srcModified != NULL && srcModified->type == CorInt)
      {
        char iso[48];
        ldSysTimestampToIso(srcModified->value.i, iso, sizeof(iso));
        corTreeChildAdd(out, corTreeString(corRest.kallocP, LD_VOCAB_MODIFIED_AT, iso));
      }
      else if (srcModified != NULL)
        corTreeChildAdd(out, corTreeClone(corRest.kallocP, srcModified));
    }

    int triggerMask = (itemP->triggerMask != 0) ? itemP->triggerMask : LD_TRIGGER_DEFAULT;
    // Emit per-attribute null markers (and showChanges previousX) when
    // attributeDeleted is in the trigger mask OR the subscription uses
    // showChanges (§ 5.2.6.7.3) — entityDeleted+showChanges still wants
    // each attribute rendered with its previous value (ETSI 046_37..39).
    if (((triggerMask & LD_TRIGGER_ATTR_DELETED) != 0) || itemP->showChanges)
    {
      for (CorNode* attrP = entityP->value.head; attrP != NULL; attrP = attrP->next)
      {
        if (attrP->name == NULL || attrP->type != CorObject) continue;
        if (ldIsEntityMember(attrP))                 continue;

        // watchedAttributes filter (already-expanded IRIs in the cache).
        if (itemP->watchedAttrsV != NULL)
        {
          bool watched = false;
          for (int i = 0; itemP->watchedAttrsV[i] != NULL; i++)
          {
            if (strcmp(attrP->name, itemP->watchedAttrsV[i]) == 0) { watched = true; break; }
          }
          if (!watched) continue;
        }

        //
        // One marker per instance, each with its datasetId when it has one (TS 104-175 clause 10.5.7: a
        // deleted instance's datasetId is provided) and, with showChanges, its own previous value. One
        // instance: the Attribute is its marker; more: an array of them, as a multi-instance Attribute is.
        //
        int nInstances = 0;
        for (CorNode* instP = attrP->value.head; instP != NULL; instP = instP->next)
        {
          if (instP->type == CorObject)
            nInstances++;
        }
        if (nInstances == 0)
          continue;

        CorNode* arrayP = (nInstances > 1) ? corTreeArray(corRest.kallocP, attrP->name) : NULL;
        for (CorNode* instP = attrP->value.head; instP != NULL; instP = instP->next)
        {
          if (instP->type != CorObject)
            continue;

          CorNode* markerP = deletedInstanceMarker(itemP, instP, deletedIso);
          if (arrayP != NULL)
            corTreeChildAdd(arrayP, markerP);
          else
          {
            ldNodeRename(markerP, attrP->name);
            corTreeChildAdd(out, markerP);
          }
        }
        if (arrayP != NULL)
          corTreeChildAdd(out, arrayP);
      }
    }

#if COR_WITH_NGSIV2_FORMATS
    if (itemP->v2ActionType)
      v2ActionTypeAdd(out, op, NULL);
#endif

    return out;
  }

  CorNode* entityClone = corTreeClone(corRest.kallocP, entityP);

  //
  // Attribute-delete markers (§ 10.5.7): for every attributeDeleted change
  // in the report, inject the attribute back into the clone (the live
  // entity no longer has it).
  //
  // Shape used:
  //   "<attr>": { "@none": { "type": <T>, "value": "urn:ngsi-ld:null",
  //                          [ "createdAt", "modifiedAt" (the deleted instance's), "deletedAt": <ns> when sysAttrs ] } }
  //
  // The `value` key is renamed to object/languageMap/... by
  // restoreValueKey based on <T>. The showChanges block below appends
  // previousValue/previousObject/previousLanguageMap onto the wrapper
  // when its trigger applies.
  //
  // SPEC NOTE — § 10.5.7 says the bare string  "<attr>": "urn:ngsi-ld:null"
  // is the minimum representation, with the object form required only when
  // sysAttrs / showChanges / datasetId triggers it. The ETSI test suite
  // (the 13 attribute-deletion fixtures under data/subscriptions/expectations
  // tagged since_v1.6.1) demands the object form unconditionally and there
  // is no upstream fix yet — so the broker emits the object form always,
  // matching the de-facto compliance bar. Flip back to a conditional default
  // once the fixtures align with v1.9.1.
  //
  // When the change removed dataset instances, the report lists their dsKeys
  // in "datasetIds" and one marker is injected per instance, so a receiver can
  // tell exactly which instances went away (§ 10.5.7: the datasetId has to be
  // provided when the deleted instance carries one).
  //
  if (op == LdNotifyEntityUpdate && reportP != NULL && reportP->changes != NULL)
  {
    CorNode*  modAtP    = corTreeLookup(entityClone, LD_VOCAB_MODIFIED_AT);
    long long deletedNs = (modAtP != NULL && modAtP->type == CorInt) ? modAtP->value.i : 0;

    for (CorNode* chP = reportP->changes->value.head; chP != NULL; chP = chP->next)
    {
      CorNode* reasonP = corTreeLookup(chP, "reason");
      CorNode* attrP  = corTreeLookup(chP, "attr");
      if (reasonP == NULL || reasonP->type != CorString) continue;
      if (attrP   == NULL || attrP->type   != CorString) continue;
      if (strcmp(reasonP->value.s, "attributeDeleted") != 0) continue;

      // "datasetIds" lists the dsKey of every instance the change removed.
      CorNode* dsKeysP = corTreeLookup(chP, "datasetIds");
      if ((dsKeysP != NULL) && ((dsKeysP->type != CorArray) || (dsKeysP->value.head == NULL)))
        dsKeysP = NULL;

      CorNode* existingAttr = corTreeLookup(entityClone, attrP->value.s);

      // Determine the attribute type. preValue (when present) is the
      // pre-merge wrapper; otherwise read from a surviving instance.
      const char* typeStr = "Property";
      CorNode*    preValP = corTreeLookup(chP, "preValue");
      if (preValP != NULL && preValP->type == CorObject && preValP->value.head != NULL)
      {
        CorNode* anyInstP = preValP->value.head;
        CorNode* tNodeP  = (anyInstP->type == CorObject) ? corTreeLookup(anyInstP, "type") : NULL;
        if (tNodeP != NULL && tNodeP->type == CorString)
          typeStr = tNodeP->value.s;
      }
      else if (existingAttr != NULL && existingAttr->type == CorObject && existingAttr->value.head != NULL)
      {
        CorNode* anyInstP = existingAttr->value.head;
        CorNode* tNodeP  = (anyInstP->type == CorObject) ? corTreeLookup(anyInstP, "type") : NULL;
        if (tNodeP != NULL && tNodeP->type == CorString)
          typeStr = tNodeP->value.s;
      }

      // Build the deleted-instance node: { type, value/lmap=null, [deletedAt] }.
      CorNode* inst = corTreeObject(corRest.kallocP, NULL);
      corTreeChildAdd(inst, corTreeString(corRest.kallocP, "type", typeStr));
      // Per § 10.5.7, LanguageProperty deletion uses `languageMap:
      // {"@none": "urn:ngsi-ld:null"}`, not the bare null marker. All
      // other types put the null marker directly as the value.
      if (strcmp(typeStr, "LanguageProperty") == 0)
      {
        CorNode* lmap = corTreeObject(corRest.kallocP, "value");
        corTreeChildAdd(lmap, corTreeString(corRest.kallocP, "@none", LD_VOCAB_NGSILD_NULL));
        corTreeChildAdd(inst, lmap);
      }
      else
      {
        corTreeChildAdd(inst, corTreeString(corRest.kallocP, "value", LD_VOCAB_NGSILD_NULL));
      }
      if (itemP->sysAttrs == true && deletedNs != 0)
        corTreeChildAdd(inst, corTreeInteger(corRest.kallocP, LD_VOCAB_DELETED_AT, deletedNs));

      if (dsKeysP != NULL)
      {
        // One null marker per removed instance, each keyed by its dsKey
        // ("@none" for the default instance). Surviving instances, if any,
        // are already in the wrapper - the markers join them and the array
        // form rendered downstream carries a datasetId on each keyed entry.
        for (CorNode* keyP = dsKeysP->value.head; keyP != NULL; keyP = keyP->next)
        {
          if (keyP->type != CorString)
            continue;

          CorNode* marker = corTreeClone(corRest.kallocP, inst);
          ldNodeRename(marker, keyP->value.s);

          if (itemP->sysAttrs == true)
            deletedMarkerTimes(marker, preValP, keyP->value.s);

          if (existingAttr == NULL)
          {
            existingAttr = corTreeObject(corRest.kallocP, attrP->value.s);
            corTreeChildAdd(entityClone, existingAttr);
          }
          corTreeChildAdd(existingAttr, marker);
        }
      }
      else if (existingAttr == NULL)
      {
        // Whole-attribute deletion reported without instance detail (batch
        // and merge paths): a single @none instance carrying the marker.
        ldNodeRename(inst, (char*) "@none");

        if (itemP->sysAttrs == true)
          deletedMarkerTimes(inst, preValP, "@none");

        CorNode* wrapper = corTreeObject(corRest.kallocP, attrP->value.s);
        corTreeChildAdd(wrapper, inst);
        corTreeChildAdd(entityClone, wrapper);
      }
      // else: attribute still present and no instance detail — nothing to inject.
    }
  }

  //
  // datasetId filter (§ 10.5.7): if the subscription specifies a datasetId
  // list, keep only matching instances within each attribute wrapper.
  // Must run BEFORE ldEntityToApi (which unwraps the dataset-keyed storage
  // format). In storage, each attr is { "@none": {...}, "urn:ds:1": {...} }.
  //
  if (itemP->datasetIdV != NULL)
  {
    CorNode* attrP = entityClone->value.head;
    while (attrP != NULL)
    {
      CorNode* nextAttr = attrP->next;

      if (attrP->type != CorObject || attrP->name == NULL ||
          ldTermId(attrP) == CorTermId || ldTermId(attrP) == CorTermType)
      {
        attrP = nextAttr;
        continue;
      }

      CorNode* instP = attrP->value.head;
      while (instP != NULL)
      {
        CorNode* nextInst = instP->next;
        bool keep = false;

        for (int i = 0; itemP->datasetIdV[i] != NULL; i++)
        {
          if (strcmp(instP->name, itemP->datasetIdV[i]) == 0)
          {
            keep = true;
            break;
          }
        }

        if (!keep)
          corTreeChildRemove(attrP, instP);

        instP = nextInst;
      }

      if (attrP->value.head == NULL)
        corTreeChildRemove(entityClone, attrP);

      attrP = nextAttr;
    }
  }

  //
  // showChanges (§ 10.5.7 / § 5.2.6.7.3): every instance a change wrote gets its value from before the change -
  // previousValue, previousObject, ... - in the default and concise formats (not in the simplified one).
  // Which instances: those a deletion removed (the change's "datasetIds", deleteAll's being all of them),
  // otherwise those ldInstanceWritten says the change wrote. They are picked here, while the Attributes
  // are dataset-keyed, and put on the instances after ldEntityToApi, where a multi-instance Attribute is an
  // array whose instances carry their datasetId
  //
  typedef struct ShowChange
  {
    const char* attr;
    const char* dsKey;
    CorNode*    typeP;
    CorNode*    prevP;
  } ShowChange;

  ShowChange* showV = NULL;
  int         showN = 0;

  if (itemP->showChanges && (reportP != NULL) && (reportP->changes != NULL) && (itemP->format != LdFormatSimplified))
  {
    int showMax = 0;
    for (CorNode* chP = reportP->changes->value.head; chP != NULL; chP = chP->next)
    {
      CorNode* preValueP = corTreeLookup(chP, "preValue");
      if ((preValueP != NULL) && (preValueP->type == CorObject))
      {
        for (CorNode* instP = preValueP->value.head; instP != NULL; instP = instP->next)
          showMax++;
      }
    }

    if (showMax > 0)
      showV = (ShowChange*) corAlloc(&corRest.kalloc, showMax * sizeof(ShowChange));

    for (CorNode* chP = reportP->changes->value.head; (chP != NULL) && (showV != NULL); chP = chP->next)
    {
      CorNode* attrNameP = corTreeLookup(chP, "attr");
      CorNode* preValueP = corTreeLookup(chP, "preValue");
      CorNode* reasonP   = corTreeLookup(chP, "reason");

      if ((attrNameP == NULL) || (attrNameP->type != CorString))  continue;
      if ((preValueP == NULL) || (preValueP->type != CorObject))  continue;

      CorNode* dsKeysP = NULL;
      if ((reasonP != NULL) && (reasonP->type == CorString) && (strcmp(reasonP->value.s, "attributeDeleted") == 0))
      {
        dsKeysP = corTreeLookup(chP, "datasetIds");
        if ((dsKeysP != NULL) && ((dsKeysP->type != CorArray) || (dsKeysP->value.head == NULL)))
          dsKeysP = NULL;
      }

      CorNode* postAttrP = corTreeLookup(entityP, attrNameP->value.s);   // the entity as stored, dataset-keyed

      for (CorNode* instP = preValueP->value.head; instP != NULL; instP = instP->next)
      {
        if ((instP->type != CorObject) || (instP->name == NULL))
          continue;

        bool written = false;
        if (dsKeysP != NULL)
        {
          for (CorNode* keyP = dsKeysP->value.head; keyP != NULL; keyP = keyP->next)
          {
            if ((keyP->type == CorString) && (strcmp(keyP->value.s, instP->name) == 0))
            {
              written = true;
              break;
            }
          }
        }
        else
          written = ldInstanceWritten(preValueP, postAttrP, instP->name);

        if (written == false)
          continue;

        CorNode* preValP = corTreeLookup(instP, "value");
        if (preValP == NULL)
          continue;

        CorNode*    typeP   = corTreeLookup(instP, "type");
        const char* typeStr = ((typeP != NULL) && (typeP->type == CorString)) ? typeP->value.s : "Property";
        CorNode*    prevP   = corTreeClone(corRest.kallocP, preValP);

        ldNodeRename(prevP, (char*) previousKeyOf(typeStr));
        temporalPrevious(instP, typeStr, prevP);

        showV[showN].attr  = attrNameP->value.s;
        showV[showN].dsKey = instP->name;
        showV[showN].typeP = typeP;
        showV[showN].prevP = prevP;
        showN++;
      }
    }
  }

  //
  // showChanges on an entity deleted, notified in an NGSIv2 format (the pre-delete snapshot, above): every instance is
  // the deletion's, its previous value its value - as the NGSI-LD deletion body has it (deletedInstanceMarker)
  //
  if (itemP->showChanges && (op == LdNotifyEntityDelete) && (itemP->format != LdFormatSimplified))
  {
    int showMax = 0;

    for (CorNode* attrP = entityClone->value.head; attrP != NULL; attrP = attrP->next)
    {
      if ((attrP->type == CorObject) && (attrP->name != NULL) && ((ldTermClass[ldTermId(attrP)] & LD_TC_ENTITY_MEMBER) == 0))
      {
        for (CorNode* instP = attrP->value.head; instP != NULL; instP = instP->next)
          showMax++;
      }
    }

    if (showMax > 0)
      showV = (ShowChange*) corAlloc(&corRest.kalloc, showMax * sizeof(ShowChange));

    for (CorNode* attrP = entityClone->value.head; (attrP != NULL) && (showV != NULL); attrP = attrP->next)
    {
      if ((attrP->type != CorObject) || (attrP->name == NULL) || ((ldTermClass[ldTermId(attrP)] & LD_TC_ENTITY_MEMBER) != 0))
        continue;

      for (CorNode* instP = attrP->value.head; instP != NULL; instP = instP->next)
      {
        CorNode* preValP = (instP->type == CorObject) ? corTreeLookup(instP, "value") : NULL;

        if ((preValP == NULL) || (instP->name == NULL))
          continue;

        CorNode*    typeP   = corTreeLookup(instP, "type");
        const char* typeStr = ((typeP != NULL) && (typeP->type == CorString)) ? typeP->value.s : "Property";
        CorNode*    prevP   = corTreeClone(corRest.kallocP, preValP);

        ldNodeRename(prevP, (char*) previousKeyOf(typeStr));
        temporalPrevious(instP, typeStr, prevP);

        showV[showN].attr  = attrP->name;
        showV[showN].dsKey = instP->name;
        showV[showN].typeP = typeP;
        showV[showN].prevP = prevP;
        showN++;
      }
    }
  }

  ldEntityToApi(entityClone, &corRest.kalloc);
  if (!itemP->sysAttrs)
    ldStripSysAttrs(entityClone);

  for (int ix = 0; ix < showN; ix++)
  {
    CorNode* attrOutP = corTreeLookup(entityClone, showV[ix].attr);
    CorNode* instOutP = NULL;
    bool     isNone   = (strcmp(showV[ix].dsKey, "@none") == 0);

    if (attrOutP == NULL)
    {
      //
      // The Attribute is not in the entity (gone, and no deletion marker for it): a wrapper of its own,
      // its type and the previous value
      //
      attrOutP = corTreeObject(corRest.kallocP, showV[ix].attr);
      corTreeChildAdd(entityClone, attrOutP);
      if (showV[ix].typeP != NULL)
        corTreeChildAdd(attrOutP, corTreeClone(corRest.kallocP, showV[ix].typeP));
      instOutP = attrOutP;
    }
    else
    {
      //
      // One instance: the Attribute is it; more: the array's element with the same datasetId - the
      // default instance has none
      //
      CorNode* firstP = attrOutP;
      CorNode* candP  = (attrOutP->type == CorArray) ? attrOutP->value.head : attrOutP;

      for (; candP != NULL; candP = (firstP->type == CorArray) ? candP->next : NULL)
      {
        if (candP->type != CorObject)
          continue;

        CorNode* dsIdP = corTreeLookup(candP, LD_VOCAB_DATASET_ID);
        if (isNone ? (dsIdP == NULL) : ((dsIdP != NULL) && (dsIdP->type == CorString) && (strcmp(dsIdP->value.s, showV[ix].dsKey) == 0)))
        {
          instOutP = candP;
          break;
        }
      }
    }

    if ((instOutP != NULL) && (corTreeLookup(instOutP, showV[ix].prevP->name) == NULL))
      corTreeChildAdd(instOutP, showV[ix].prevP);
  }

#if COR_WITH_NGSIV2_FORMATS
  //
  // An NGSIv2 custom notification (x-ngsiv2-httpCustom, -mqttCustom, -kafkaCustom): the whole entity, as it is before the
  // projections below (every attribute, every metadata, the previous values) - the context of its template's macros
  //
  CorNode* v2ContextP = NULL;

  if (ldFormatIsV2(itemP->format) && ((itemP->v2HttpCustom != NULL) || (itemP->v2MqttCustom != NULL) || (itemP->v2KafkaCustom != NULL)))
    v2ContextP = corTreeClone(corRest.kallocP, entityClone);
#endif

  const char* geomIri = geoJsonGeomIri(itemP);    // GeoJSON: the geometry's GeoProperty, kept through the projection

  if (itemP->notifAttrsV != NULL)
  {
    CorNode* childP = entityClone->value.head;
    while (childP != NULL)
    {
      CorNode* nextP = childP->next;

      //
      // notification.attributes picks Attributes - the Entity's own members (id, type, scope, and with
      // sysAttrs its createdAt, modifiedAt, expiresAt - § 5.2.6.7.3 sysAttrs: "the system generated attributes
      // createdAt and modifiedAt ... are included") are no Attributes and stay. "*" - an NGSIv2 format's
      // every attribute, beside the builtin ones named - keeps them all
      //
      if ((childP->name != NULL) && ((ldTermClass[ldTermId(childP)] & LD_TC_ENTITY_MEMBER) == 0))
      {
        bool keep = false;
        for (int i = 0; itemP->notifAttrsV[i] != NULL; i++)
        {
          if ((strcmp(childP->name, itemP->notifAttrsV[i]) == 0) || (strcmp(itemP->notifAttrsV[i], "*") == 0))
          {
            keep = true;
            break;
          }
        }
        if ((keep == false) && ((geomIri == NULL) || (strcmp(childP->name, geomIri) != 0)))
          corTreeChildRemove(entityClone, childP);
      }

      childP = nextP;
    }
  }

#if COR_WITH_NGSIV2_FORMATS
  //
  // notification.x-ngsiv2-onlyChangedAttrs - of what is left, only the Attributes the triggering update wrote (its
  // change report); with an x-ngsiv2-notifyOn, only those whose change reached its level. A create, a delete and a
  // notification without a report (a throttled one, the whole entity) are not filtered
  //
  if (itemP->onlyChangedAttrs && (op == LdNotifyEntityUpdate) && (reportP != NULL) && (reportP->changes != NULL))
  {
    CorNode* childP = entityClone->value.head;
    while (childP != NULL)
    {
      CorNode* nextP = childP->next;

      if ((childP->name != NULL) && ((ldTermClass[ldTermId(childP)] & LD_TC_ENTITY_MEMBER) == 0) &&
          ((geomIri == NULL) || (strcmp(childP->name, geomIri) != 0)))
      {
        bool keep = false;
        int  ix   = 0;

        for (CorNode* chP = reportP->changes->value.head; chP != NULL; chP = chP->next, ix++)
        {
          if ((itemP->notifyOn != LdNotifyOnUpdate) && (penP->forced == false) && (penP->changeLevelV != NULL) && (penP->changeLevelV[ix] < (unsigned char) itemP->notifyOn))
            continue;

          CorNode* attrP = corTreeLookup(chP, "attr");
          if ((attrP != NULL) && (attrP->type == CorString) && (strcmp(attrP->value.s, childP->name) == 0))
          {
            keep = true;
            break;
          }
        }

        if (keep == false)
          corTreeChildRemove(entityClone, childP);
      }

      childP = nextP;
    }
  }

  //
  // NGSIv2's actionType (notification.x-ngsiv2-metadata): how the change wrote each attribute
  //
  if (itemP->v2ActionType)
    v2ActionTypeAdd(entityClone, op, reportP);
  if (itemP->v2AlterationType)
    v2AlterationTypeAdd(entityClone, penP);

  //
  // An entity deleted, in an NGSIv2 format: the deletion's time beside its pre-delete snapshot, as the NGSI-LD body's
  // deletedAt (§ 10.5.7) - for NGSIv2's builtin dateDeleted, which asks for the times (sysAttrs). After the attributes
  // filter: no Attribute of the entity's
  //
  if ((op == LdNotifyEntityDelete) && ldFormatIsV2(itemP->format) && itemP->sysAttrs && (deletedAtNs != 0))
  {
    char deletedIso[48];

    ldSysTimestampToIso((long long) deletedAtNs, deletedIso, sizeof(deletedIso));
    corTreeChildAdd(entityClone, corTreeString(corRest.kallocP, "deletedAt", deletedIso));
  }
#endif

  // notification.pick / notification.omit (§ 5.2.6.7.3, § 7.3.2) — entity-member
  // projection on the notification body. Applied before format conversion
  // so the chosen format operates on the already-reduced entity.
  //
  // The geometry's GeoProperty is protected as a query's is (ldPickOmit, corNgsild.geometryPropertyExpanded) -
  // the triggering request's own value put back after
  //
  if (itemP->notifPickV != NULL || itemP->notifOmitV != NULL)
  {
    char* reqGeomIri = corNgsild.geometryPropertyExpanded;

    corNgsild.geometryPropertyExpanded = (char*) geomIri;
    ldPickOmit(entityClone, itemP->notifPickV, itemP->notifOmitV);
    corNgsild.geometryPropertyExpanded = reqGeomIri;
  }

  // Subscription-level lang (§ 7.2.7) — collapse LanguageMap attrs to the
  // selected language before format conversion.
  if (itemP->lang != NULL && itemP->lang[0] != 0)
    ldLangReduce(entityClone, itemP->lang, &corRest.kalloc);

#if COR_WITH_NGSIV2_FORMATS
  if (v2ContextP != NULL)         // x-ngsiv2-context: taken off by the NGSIv2 API plugin before it renders the entity
  {
    ldNodeRename(v2ContextP, "x-ngsiv2-context");
    corTreeChildAdd(entityClone, v2ContextP);
  }
#endif

  // Format conversion is deferred to notificationSendMany — it has to run
  // AFTER the linked-entity hook attaches `entity` to Relationship
  // instances, otherwise simplified turns the Relationship into a bare
  // URI string and the inline join is silently dropped (ETSI 046_29_01).
  return entityClone;
}



// -----------------------------------------------------------------------------
//
// notificationCounted - one notification attempt, delivered (ok) or not: the subscription's counters (the request's
// time, nanoseconds) and the stats hook
//
// x-ngsiv2-maxFailsLimit: the failures in a row reaching it stop the subscription - LdSubStatusStopped, isActive false
// until a PATCH sets it true - and ldSubStatusHook stores that. The count is this run's: a restart starts it again.
//
LdSubStatusHook ldSubStatusHook = NULL;   // ldSubscriptionNotify.h

static void notificationCountedAt(LdSubCacheItem* itemP, bool ok, int64_t requestTime, void* tenantP)
{
  __atomic_add_fetch(&itemP->timesSent, 1, __ATOMIC_RELAXED);      // several threads notify the same subscription
  __atomic_store_n(&itemP->lastNotification, requestTime, __ATOMIC_RELAXED);

  if (ok)
  {
    __atomic_store_n(&itemP->lastSuccess, requestTime, __ATOMIC_RELAXED);
    __atomic_store_n(&itemP->failsInARow, 0, __ATOMIC_RELAXED);
  }
  else
  {
    __atomic_add_fetch(&itemP->timesFailed, 1, __ATOMIC_RELAXED);
    __atomic_store_n(&itemP->lastFailure, requestTime, __ATOMIC_RELAXED);
    int         failsInARow = __atomic_add_fetch(&itemP->failsInARow, 1, __ATOMIC_RELAXED);
    LdSubStatus active      = LdSubStatusActive;

    if ((itemP->maxFailsLimit > 0) && (failsInARow >= itemP->maxFailsLimit) &&
        (__atomic_compare_exchange_n(&itemP->status, &active, LdSubStatusStopped, false, __ATOMIC_ACQ_REL, __ATOMIC_ACQUIRE) == true))
    {
      COR_LIB_W("subscription %s: %d failed notifications in a row (x-ngsiv2-maxFailsLimit) - stopped", itemP->subId, failsInARow);

      if (ldSubStatusHook != NULL)
        ldSubStatusHook(itemP, tenantP);
    }
  }

  ldNotifyStatsHookInvoke(false /*csrSub*/, ok);
}

#define notificationCounted(itemP, ok) notificationCountedAt(itemP, ok, corRest.requestStartTime, corNgsild.tenantP)



#if COR_WITH_NOTIFY_ASYNC
// -----------------------------------------------------------------------------
//
// AsyncNotif / notificationAnswered - an HTTP notification handed to the async sender (corRestClientAsync), and its
// answer: on the sender's thread, with no request bound - the request's time and tenant travel with it, and the
// subscription stays pinned until it is counted
//
typedef struct AsyncNotif
{
  LdSubCacheItem*  itemP;
  int64_t          requestTime;
  void*            tenantP;
} AsyncNotif;

static void notificationAnswered(void* ctx, int rc, CorRestClientResponse* respP)
{
  AsyncNotif* anP = (AsyncNotif*) ctx;
  bool        ok  = (rc == 0) && (respP->statusCode >= 200) && (respP->statusCode < 300);

  (void) rc;
  COR_T(LdTNotifRes, "notification response: status %d", respP->statusCode);

  notificationCountedAt(anP->itemP, ok, anP->requestTime, anP->tenantP);
  ldSubCacheItemUnpin(anP->itemP);
  free(anP);
}
#endif



// -----------------------------------------------------------------------------
//
// notificationDeliver - one rendered notification, to the subscription's endpoint: an event stream, a transport
// (mqtt://), or an HTTP POST - and the subscription's counters
//
// textP   - its body (NULL: a custom notification without one) and what goes in headers
// v2BodyP - an NGSIv2 notification (ldNotifyV2.h): its own headers, none of NGSI-LD's; NULL for NGSI-LD's
//
static void notificationDeliver(LdSubCacheItem* itemP, LdNotificationText* textP, LdNotifyBody* v2BodyP)
{
  const char* body        = textP->body;
  const char* contentType = textP->contentType;
  const char* link        = textP->link;

#if COR_WITH_EVENT_STREAM
  bool onStream = ldNotifyIsEventStream(itemP->endpointUri);

  //
  // An event stream - kept for its reader; counted when it is written on the stream
  //
  if (onStream)
  {
    ldNotifyStreamPut(itemP, false /*csrSub*/, (body != NULL) ? body : "", corRest.requestStartTime);
    return;
  }
#endif

  //
  // A custom notification (x-ngsiv2-httpCustom, -mqttCustom, -kafkaCustom) may name its own URL - an MQTT or Kafka one its topic
  //
  const char* url = ((v2BodyP != NULL) && (v2BodyP->url != NULL)) ? v2BodyP->url : itemP->endpointUri;

  //
  // Anything but HTTP (§ 7 - mqtt[s]://...) - delivered by the transport the application installed for
  // the scheme. The Subscription was refused at creation if there was none.
  //
  if (ldNotifyIsHttp(url) == false)
  {
    //
    // An NGSIv2 notification is published as NGSIv2 publishes it: the body alone, no TS 104 243 envelope
    //
    bool ok;

    if (v2BodyP != NULL)
    {
      CorNode* headersP = corTreeObject(corRest.kallocP, NULL);     // for a transport that has headers (Kafka)

      for (int ix = 0; ix < v2BodyP->headerN; ix++)
        corTreeChildAdd(headersP, corTreeString(corRest.kallocP, (char*) v2BodyP->headerNameV[ix], (char*) v2BodyP->headerValueV[ix]));

      ok = ldNotifyTransportSendBare(url, (body != NULL) ? body : "", itemP->notifierInfo, headersP, v2BodyP->key);
    }
    else
      ok = ldNotifyTransportSend(url, (body != NULL) ? body : "", contentType, link, itemP->receiverInfo, itemP->notifierInfo);

    notificationCounted(itemP, ok);
    return;
  }

  //
  // Send HTTP POST
  //
  CorRestClientRequest  req;
  CorRestClientResponse resp;

  CorRestVerb verb = ((v2BodyP != NULL) && (v2BodyP->method != NULL)) ? corRestVerbFromString(v2BodyP->method) : CorVerbPost;

  corRestClientRequestInit(&req, verb, url, NULL);

  if (body != NULL)   // NULL: a custom notification with no body - and no Content-Type
    corRestClientRequestHeader(&req, "Content-Type", contentType);

  //
  // An NGSIv2 notification carries the headers its renderer gave it, and none of NGSI-LD's
  //
  if (v2BodyP != NULL)
  {
    for (int ix = 0; ix < v2BodyP->headerN; ix++)
    {
      if (ldHeaderIsTransport(v2BodyP->headerNameV[ix]) == false)   // httpCustom.headers cannot set HTTP's own either
        corRestClientRequestHeader(&req, v2BodyP->headerNameV[ix], v2BodyP->headerValueV[ix]);
    }
  }
  else
  {
    // § 6.4.8 — the subscription's tenant: the request's for a change-driven notification, the
    // visited tenant's for a throttle flush (set by the tick). See ldTenantHeaderAdd.
    ldTenantHeaderAdd(&req, corNgsild.tenantName);
    ldSnapshotHeaderAdd(&req, corNgsild.snapshotId);   // TS 104-176 § 6.4.9 - a subscription on a Snapshot
  }

  if (textP->format != NULL)
    corRestClientRequestHeader(&req, "Ngsild-Attribute-Format", textP->format);

  // The Link header carries @context ONLY when it is not already in the body
  // (§ 10.5.7 / TS 104-176 § 6.2.4): plain json, or geo+json with Prefer body=json. For
  // ld+json and default geo+json the @context is inline, so a Link would be a
  // duplicate (046_14_01 asserts its absence).
  if ((link != NULL) && (textP->ctxInBody == false))
    corRestClientRequestHeader(&req, "Link", link);

  // § 5.2.6.6.1 endpoint.receiverInfo - Authorization and the like (ldReceiverInfoHeaders.h)
  ldReceiverInfoHeadersAdd(&req, itemP->receiverInfo, true);

  if (body != NULL)   // NULL: a custom notification with no body (its payload null)
    corRestClientRequestBody(&req, body, strlen(body));

  // § 5.2.6.6.1 endpoint.timeout — per-sub override; default 10s. A custom notification's own timeout over both.
  int reqTmoMs = (itemP->timeoutMs > 0) ? itemP->timeoutMs : 10000;

  if ((v2BodyP != NULL) && (v2BodyP->timeoutMs > 0))
    reqTmoMs = v2BodyP->timeoutMs;

  corRestClientRequestTimeout(&req, 5000, reqTmoMs);

  // Trace the outgoing notification (each aspect on its own level) - the endpoint's password, and a
  // credential header's value (receiverInfo's Authorization, ...), as "***"
  {
    char        shown[1024];
    const char* nq = (req.url != NULL) ? strchr(req.url, '?') : NULL;
    COR_T(LdTNotifReq, "notification request: %s %s", corRestVerbToString(req.verb), ldUrlPathShown(req.url, shown, sizeof(shown)));
    for (const char* p = (nq != NULL) ? nq + 1 : NULL; p != NULL && *p != 0; )
    {
      const char* amp = strchr(p, '&');
      int         len = (amp != NULL) ? (int)(amp - p) : (int) strlen(p);
      COR_T(LdTNotifReqParam, "notification request param: %.*s", len, p);
      if (amp == NULL) break;
      p = amp + 1;
    }
    for (int h = 0; h < req.headerCount; h++)
      COR_T(LdTNotifHeader, "notification request header: %s: %s", req.headerV[h].key, corHeaderIsCredential(req.headerV[h].key) ? "***" : (req.headerV[h].value ? req.headerV[h].value : ""));
    COR_T(LdTNotifBody, "notification request body (%zu bytes): %s", (body != NULL) ? strlen(body) : 0, (body != NULL) ? body : "");
  }

#if COR_WITH_NOTIFY_ASYNC
  //
  // The async sender running (coraine: --notifyThreads): the request handed over, the thread back to its requests - the
  // answer is counted on the sender's thread (notificationAnswered)
  //
  if (corRestClientAsyncOn() == true)
  {
    AsyncNotif* anP = (AsyncNotif*) corMalloc(sizeof(AsyncNotif));

    if (anP != NULL)
    {
      anP->itemP       = itemP;
      anP->requestTime = corRest.requestStartTime;
      anP->tenantP     = corNgsild.tenantP;

      ldSubCacheItemPin(itemP);

      // The subscription is the order key: its notifications go out one at a time, in order (an action goal's
      // events, a service's value before its reply); those of different subscriptions many at once. The item is
      // pinned while one of its notifications is held, so the key is never another subscription's
      //
      if (corRestClientAsyncSend(&req, itemP, notificationAnswered, anP) == 0)
      {
        corRestClientRequestCleanup(&req);
        return;
      }

      ldSubCacheItemUnpin(itemP);
      free(anP);
    }
    // not handed over (out of memory, the sender stopping): sent here, as without it
  }
#endif

  corRestClientSend(&req, &resp);

  COR_T(LdTNotifRes, "notification response: status %d", resp.statusCode);

  bool ok = (resp.statusCode >= 200 && resp.statusCode < 300);

  corRestClientResponseCleanup(&resp);
  corRestClientRequestCleanup(&req);     // the header vector, malloc'd when receiverInfo made it outgrow the inline one
  notificationCounted(itemP, ok);
}



#if COR_WITH_NGSIV2_FORMATS
// -----------------------------------------------------------------------------
//
// notificationV2Send - a notification in one of NGSIv2's formats: the bodies the NGSIv2 API plugin rendered, each
// delivered as application/json with the headers the plugin gave it
//
// The plugin not loaded this run (a subscription made with it, stored): nothing can be sent - a failure, as a
// notification no receiver took.
//
static void notificationV2Send(LdSubCacheItem* itemP, CorNode* dataArray)
{
  LdNotifyBody* bodyV = NULL;
  int           bodyN = 0;

  if (ldNotifyV2Hook != NULL)
    bodyN = ldNotifyV2Hook(itemP, dataArray, corNgsild.tenantName, &bodyV, &corRest.kalloc);

  if (bodyN <= 0)
  {
    COR_LIB_W("subscription %s: notification.format %s and no NGSIv2 API plugin to render it - not notified", itemP->subId, ldFormatToString(itemP->format));

    notificationCounted(itemP, false);
    return;
  }

  for (int ix = 0; ix < bodyN; ix++)
  {
    const char* body = bodyV[ix].text;

    if (bodyV[ix].noBody == true)
      body = NULL;
    else if (body == NULL)
    {
      char* json = (char*) corAlloc(&corRest.kalloc, corJsonFastRenderSize(bodyV[ix].treeP) + 1);

      corJsonFastRender(bodyV[ix].treeP, json);
      body = json;
    }

    LdNotificationText text = { .body = body, .contentType = (bodyV[ix].contentType != NULL) ? bodyV[ix].contentType : "application/json" };

    notificationDeliver(itemP, &text, &bodyV[ix]);
  }
}
#endif



// -----------------------------------------------------------------------------
//
// oneshotClaim - a oneshot subscription's notification: active -> paused, atomically, so that of the threads notifying
// it at the same time ONE sends (true) and the others do not (false). Paused before the notification is sent, and
// stored (ldSubStatusHook) - the one notification is its attempt, delivered or not (as NGSIv2's oneshot): a PATCH of
// isActive true arms it again.
//
static bool oneshotClaim(LdSubCacheItem* itemP)
{
  LdSubStatus active = LdSubStatusActive;

  if (__atomic_compare_exchange_n(&itemP->status, &active, LdSubStatusPaused, false, __ATOMIC_ACQ_REL, __ATOMIC_ACQUIRE) == false)
    return false;

  COR_T(LdTNotifReq, "subscription %s: oneshot - notified, paused", itemP->subId);

  if (ldSubStatusHook != NULL)
    ldSubStatusHook(itemP, corNgsild.tenantP);

  return true;
}



// -----------------------------------------------------------------------------
//
// notificationData - the data[] of a notification: the entities as the subscription wants them, before the format
//
// NULL when ldNotifyFilterHook leaves none.
//
LdNotifyFilterHook ldNotifyFilterHook = NULL;
LdNotifyV2Hook        ldNotifyV2Hook        = NULL;   // ldNotifyV2.h
LdNotifyV2CustomCheck ldNotifyV2CustomCheck = NULL;   // ldNotifyV2.h
LdSubV2JexlMatch      ldSubV2JexlMatch      = NULL;   // ldNotifyV2.h



static CorNode* notificationData(LdSubCacheItem* itemP, LdNotifyPendingEntry** entries, int n)
{
  CorNode* dataArray = corTreeArray(corRest.kallocP, "data");
  for (int i = 0; i < n; i++)
    corTreeChildAdd(dataArray, buildNotifDataEntry(itemP, entries[i]));

  // § 5.2.6.7.3 notification.join — linked-entity retrieval (§ 7.7).
  // Hook is installed by the broker (it owns db.* and the reg cache);
  // a no-op when the broker hasn't registered or join is "@none".
  if (itemP->notifJoinActive && ((ldNotifyFilterHook == NULL) || (strcmp(itemP->notifJoin, "inline") != 0)))
  {
    int level = (itemP->notifJoinLevel > 0) ? itemP->notifJoinLevel : 1;
    ldLinkedEntitiesHookInvoke(dataArray, itemP->notifJoin, level, itemP->sysAttrs, corNgsild.tenantP);
  }

  //
  // The broker's last word: the entities the subscriber may not read go - and with them, perhaps, the notification
  //
  if (ldNotifyFilterHook != NULL)
  {
    ldNotifyFilterHook(corNgsild.tenantP, itemP->subId, dataArray, corRest.kallocP);

    if (dataArray->value.head == NULL)
      return NULL;
  }

  return dataArray;
}



// -----------------------------------------------------------------------------
//
// notificationRender - the Notification around data[], in the subscription's format and media type, as text
//
static void notificationRender(LdSubCacheItem* itemP, CorNode* dataArray, LdNotificationText* textP)
{
  char isoTimeBuf[64];
  isoNow(isoTimeBuf, sizeof(isoTimeBuf));

  CorNode* notification = corTreeObject(corRest.kallocP, NULL);
  corTreeChildAdd(notification, corTreeString(corRest.kallocP, "id",  ldIdGenerate(corRest.kallocP, "Notification")));
  corTreeChildAdd(notification, corTreeString(corRest.kallocP, "type", "Notification"));
  corTreeChildAdd(notification, corTreeString(corRest.kallocP, "subscriptionId", itemP->subId));
  corTreeChildAdd(notification, corTreeString(corRest.kallocP, "notifiedAt", isoTimeBuf));
  corTreeChildAdd(notification, dataArray);

  // Format conversion (deferred from buildNotifDataEntry so the linked-
  // entity hook runs first). simplified/keyValues read `entity` off a
  // Relationship when join=inline attached it — if simplify ran before
  // the join hook, the Relationship would already be collapsed to its
  // URI and the inlined Entity dropped on the floor.
  //
  // The very same renderers the GET/query path uses. There used to be a second
  // pair here (ldConciseEntity/ldSimplifyEntity), and the two copies had drifted:
  // only this side implemented § 5.3.2.4's multi-attribute `dataset` map, and
  // neither concise copy implemented § 5.3.2.3 step 1 - so one entity rendered
  // two different shapes depending on whether it was fetched or notified.
  //
  if (itemP->format != LdFormatNone)
  {
    for (CorNode* eP = dataArray->value.head; eP != NULL; eP = eP->next)
    {
      if (itemP->format == LdFormatSimplified)
        ldToSimplified(eP, &corRest.kalloc);
      else if (itemP->format == LdFormatConcise)
        ldToConcise(eP, &corRest.kalloc);
    }
  }

  // § 5.2.6.4.9: in the normalized form each objectList item is {"object": <URI>}
  if ((itemP->format == LdFormatNone) || (itemP->format == LdFormatNormalized))
    ldObjectListWrap(dataArray, corRest.kallocP);

  // Compact expanded URIs to short names (covers every data[] entry).
  // Use the sub's jsonldContext when set so user-vocabulary terms (e.g.
  // "Building", "name") compact too — without it only core-context names
  // (id/type/...) collapse and the body ships as expanded IRIs.
  CorLdContext* notifCtx = NULL;
  if (itemP->contextUrl != NULL)
    notifCtx = corLdContextFromUrl(itemP->contextUrl, &corRest.kalloc);
  if (notifCtx != NULL)
    corLdCompactTreeWith(notification, notifCtx, &corRest.kalloc);
  else
    corLdCompactTree(notification, &corRest.kalloc);

  // § 5.2.6.5.2 / § 9.5.3: backwards-compat downgrade of entity payloads
  // when the subscription requested an older NGSI-LD version.
  if (itemP->conformanceMajor != 0 || itemP->conformanceMinor != 0)
  {
    CorNode* dataP = corTreeLookup(notification, "data");
    if (dataP != NULL)
      ldConformanceDowngrade(dataP, itemP->conformanceMajor, itemP->conformanceMinor, corRest.kallocP);
  }

  // § 5.2.6.7.3: when endpoint.accept is application/geo+json, replace the
  // `data` array with a FeatureCollection. Each entity becomes a Feature
  // with id at the top level, geometry from the GeoProperty, and the rest
  // of the entity as `properties`.
  bool acceptGeoJson = (itemP->endpointAccept == CorMimeGeoJson);
  bool acceptLdJson  = (itemP->endpointAccept == CorMimeLdJson);

  // ld+json notification body: per § 10.5.7 + TS 104-176 § 6.2.4, each entity in data[]
  // (and the FeatureCollection / each Feature for geo+json — TS 104-176 § 6.4.4) shall
  // carry @context inline. Plain application/json puts @context in the Link
  // header only; we emit that further down regardless of body shape.
  // ETSI 046_19, 046_20.
  // § 6.5.2: a receiverInfo Prefer "body=json" moves the geo+json @context from
  // the body to the Link header (validated geo+json-only in ldCheckSubscription).
  bool notifPreferBodyJson = false;
  if (acceptGeoJson && itemP->receiverInfo != NULL && itemP->receiverInfo->type == CorArray)
  {
    for (CorNode* kvP = itemP->receiverInfo->value.head; kvP != NULL; kvP = kvP->next)
    {
      if (kvP->type != CorObject) continue;
      CorNode* kP = corTreeLookup(kvP, "key");
      CorNode* vP = corTreeLookup(kvP, "value");
      if (kP != NULL && kP->type == CorString && vP != NULL && vP->type == CorString && strcasecmp(kP->value.s, "Prefer") == 0)
      {
        const char* p = strstr(vP->value.s, "body=");
        if (p != NULL && strncmp(p + 5, "json", 4) == 0 && (p[9] == 0 || p[9] == ';' || p[9] == ' ' || p[9] == ','))
          notifPreferBodyJson = true;
        break;
      }
    }
  }

  // @context placement: in the body for ld+json (inline per entity) and for
  // geo+json unless Prefer body=json; otherwise via the Link header only (plain
  // json, or geo+json with Prefer body=json).
  bool ctxInBody = acceptLdJson || (acceptGeoJson && !notifPreferBodyJson);

  // ld+json: @context inline on each entity in data[] (§ 10.5.7 / TS 104-176 § 6.2.4). On an event stream the core
  // context's URL when the subscription names none: an event has no Link header to say it.
  const char* inlineCtx = itemP->contextUrl;
#if COR_WITH_EVENT_STREAM
  bool        onStream  = ldNotifyIsEventStream(itemP->endpointUri);

  if (onStream && (inlineCtx == NULL) && (corLdCoreContext() != NULL))
    inlineCtx = corLdCoreContext()->url;
#endif

  if (acceptLdJson && inlineCtx != NULL)
  {
    CorNode* dataP = corTreeLookup(notification, "data");
    if (dataP != NULL && dataP->type == CorArray)
    {
      for (CorNode* ep = dataP->value.head; ep != NULL; ep = ep->next)
      {
        if (ep->type == CorObject && corTreeLookup(ep, "@context") == NULL)
          corTreeChildAdd(ep, corTreeString(corRest.kallocP, "@context", inlineCtx));
      }
    }
  }

  if (acceptGeoJson)
  {
    CorNode* oldDataP = corTreeLookup(notification, "data");
    if (oldDataP != NULL && oldDataP->type == CorArray)
    {
      CorNode* newDataP = oldDataP;
      //
      // The GeoProperty of the geometry: notification.geometryProperty, by the name it has in the
      // notification - compacted as the entities were, above. location without one.
      //
      const char* geometryProperty = NULL;

      if (itemP->geometryProperty != NULL)
        geometryProperty = corLdCompact((notifCtx != NULL) ? notifCtx : corLdCoreContext(), itemP->geometryProperty, &corRest.kalloc);

      //
      // A GeoProperty kept through the projection only for the geometry is left out of "properties"
      // (corNgsild.geoJsonGeomForced, as for a query) - the triggering request's own value put back after
      //
      bool reqGeomForced = corNgsild.geoJsonGeomForced;

      corNgsild.geoJsonGeomForced = geoJsonGeomForced(itemP, geoJsonGeomIri(itemP));
      ldToGeoJson(&newDataP, geometryProperty, corRest.kallocP);
      corNgsild.geoJsonGeomForced = reqGeomForced;
      if (newDataP != NULL && newDataP != oldDataP)
      {
        ldNodeRename(newDataP, (char*) "data");
        corTreeChildReplace(notification, oldDataP, newDataP);
      }
      // § 5.2.6.11.2: ONE @context as a top-level FeatureCollection member
      // (an RFC 7946 § 6.1 foreign member) when @context belongs in the body —
      // not copied into each Feature, and no Link header (see below).
      if (ctxInBody && itemP->contextUrl != NULL && newDataP != NULL &&
          newDataP->type == CorObject && corTreeLookup(newDataP, "@context") == NULL)
        corTreeChildAdd(newDataP, corTreeString(corRest.kallocP, "@context", itemP->contextUrl));
    }
  }

  //
  // Render to JSON
  //
  int   bodySize = corJsonFastRenderSize(notification) + 1;
  char* body     = (char*) corAlloc(&corRest.kalloc, bodySize);

  corJsonFastRender(notification, body);

  //
  // Compute Link header — needed for both HTTP and MQTT paths.
  //
  const char* ctxUrl = itemP->contextUrl;
  if (ctxUrl == NULL)
  {
    CorLdContext* coreP = corLdCoreContext();
    if (coreP != NULL)
      ctxUrl = coreP->url;
  }

  char* link = NULL;
  if (ctxUrl != NULL)
  {
    const char rel[]  = ">; rel=\"http://www.w3.org/ns/json-ld#context\"; type=\"application/ld+json\"";
    int        urlLen = strlen(ctxUrl);

    link    = (char*) corAlloc(&corRest.kalloc, 1 + urlLen + sizeof(rel));
    link[0] = '<';
    memcpy(&link[1], ctxUrl, urlLen);
    memcpy(&link[1 + urlLen], rel, sizeof(rel));
  }

  //
  // Content-Type of the notification — the single resolved media type for this
  // subscription (itemP->endpointAccept, decided once in ldSubCache from
  // endpoint.accept or, absent that, the receiverInfo Content-Type), rendered
  // via the enum→string table. No re-derivation from accept/receiverInfo here.
  //   application/ld+json  → JSON-LD (Link header omitted; @context inline if any)
  //   application/geo+json → GeoJSON FeatureCollection (already converted above)
  //   default              → application/json (Link header carries @context)
  //
  textP->body        = body;
  textP->contentType = corMimeString(itemP->endpointAccept);
  textP->link        = link;
  textP->ctxInBody   = ctxInBody;

  // Ngsild-Attribute-Format — non-default representation format of the
  // notification data, as the lowercase NGSI-LD format value (concise /
  // simplified). The default (normalized) carries no header, and the v2 synonym
  // "keyValues" is normalised to "simplified". (A non-standard extension;
  // pending addition to TS 104-176.)
  textP->format = ((itemP->format != LdFormatNone) && (itemP->format != LdFormatNormalized)) ? ldFormatToString(itemP->format) : NULL;
}



// -----------------------------------------------------------------------------
//
// ldNotificationText -
//
bool ldNotificationText(LdSubCacheItem* itemP, CorNode* entityArrayP, LdNotificationText* textP)
{
  int n = 0;
  for (CorNode* entityP = entityArrayP->value.head; entityP != NULL; entityP = entityP->next)
    n++;

  if (n == 0)
    return false;

  LdNotifyPendingEntry*  pendingV = (LdNotifyPendingEntry*)  corAlloc(&corRest.kalloc, n * sizeof(LdNotifyPendingEntry));
  LdNotifyPendingEntry** entries  = (LdNotifyPendingEntry**) corAlloc(&corRest.kalloc, n * sizeof(LdNotifyPendingEntry*));
  int                    ix       = 0;

  memset(pendingV, 0, n * sizeof(LdNotifyPendingEntry));
  for (CorNode* entityP = entityArrayP->value.head; entityP != NULL; entityP = entityP->next, ix++)
  {
    pendingV[ix].entityP = entityP;
    pendingV[ix].op      = LdNotifyEntityUpdate;
    entries[ix]          = &pendingV[ix];
  }

  CorNode* dataArray = notificationData(itemP, entries, n);
  if (dataArray == NULL)
    return false;

  notificationRender(itemP, dataArray, textP);
  return true;
}



// -----------------------------------------------------------------------------
//
// notificationSendMany - build a Notification payload with N entities in data[]
// and POST it to the subscription's endpoint.
//
static void notificationSendMany(LdSubCacheItem* itemP, LdNotifyPendingEntry** entries, int n)
{
  if (itemP->endpointUri == NULL || itemP->subId == NULL || n == 0)
    return;

  // § 5.2.6.6.1 endpoint.cooldown — none inside the cooldown after the last failure
  if (ldSubInCooldown(itemP, corRest.requestStartTime))
    return;

  CorNode* dataArray = notificationData(itemP, entries, n);
  if (dataArray == NULL)
    return;

  //
  // oneshot: this notification is the subscription's one - unless another thread's already is
  //
  if ((itemP->oneshot == true) && (oneshotClaim(itemP) == false))
    return;

#if COR_WITH_NGSIV2_FORMATS
  //
  // NGSIv2's formats: the NGSIv2 API plugin renders the bodies (ldNotifyV2.h)
  //
  if (ldFormatIsV2(itemP->format))
  {
    notificationV2Send(itemP, dataArray);
    return;
  }
#endif

  LdNotificationText text;

  notificationRender(itemP, dataArray, &text);
  notificationDeliver(itemP, &text, NULL);
}



// -----------------------------------------------------------------------------
//
// candidateSeqCompare - subscriptions in the order of addition, the cache list's
//
static int candidateSeqCompare(const void* a, const void* b)
{
  uint64_t sa = (*(LdSubCacheItem* const*) a)->seq;
  uint64_t sb = (*(LdSubCacheItem* const*) b)->seq;

  return (sa < sb) ? -1 : ((sa > sb) ? 1 : 0);
}



// -----------------------------------------------------------------------------
//
// ldSubscriptionUpdateMayMatch -
//
bool ldSubscriptionUpdateMayMatch(LdSubCache* cacheP, const char* entityId, CorNode* entityTypeP, LdMergeReport* reportP)
{
  if (cacheP == NULL)
    return false;

  int reasonsMask = 0;

  if ((reportP != NULL) && (reportP->changes != NULL))
  {
    for (CorNode* chP = reportP->changes->value.head; chP != NULL; chP = chP->next)
    {
      CorNode* reasonP = corTreeLookup(chP, "reason");

      if ((reasonP != NULL) && (reasonP->type == CorString))
        reasonsMask |= ldTriggerFromReport(reasonP->value.s);
    }
  }

  bool mayMatch = false;

  ldSubCacheRdLock(cacheP);

  LdSubCacheItem** candV;
  int              candN = ldSubCacheCandidates(cacheP, entityId, entityTypeP, &corRest.kalloc, &candV);

  for (int c = 0; (c < candN) && (mayMatch == false); c++)
  {
    LdSubCacheItem* itemP = candV[c];

    if ((itemP->status == LdSubStatusPaused) || (itemP->status == LdSubStatusExpired) || (itemP->status == LdSubStatusStopped))
      continue;

    mayMatch = triggerMatches(itemP, LdNotifyEntityUpdate, reasonsMask) &&
               entitiesMatch(itemP, entityId, entityTypeP) &&
               watchedAttrsMatch(itemP, NULL, LdNotifyEntityUpdate, reportP);
  }

  ldSubCacheUnlock(cacheP);

  return mayMatch;
}



// -----------------------------------------------------------------------------
//
// ldSubscriptionNotifyBatch -
//
void ldSubscriptionNotifyBatch(LdSubCache*           cacheP,
                               LdNotifyPendingEntry* pendingV,
                               int                   pendingN)
{
  if (cacheP == NULL || pendingV == NULL || pendingN == 0)
    return;

  //
  // Outer: per subscription. Inner: per pending entry. Collect per-sub
  // matches in encounter-order, then emit ONE notification per sub whose
  // data[] carries each matched entity (one entry per merged instance).
  //
  // Concurrency: the cache is shared and a sub DELETE could free an item mid-
  // walk. So we MATCH under the rdlock and PIN each sub that has matches into a
  // send list, then drop the lock and SEND lock-free (sends are slow — can't
  // hold the cache lock across them), unpinning afterwards.
  //
  typedef struct { LdSubCacheItem* itemP; LdNotifyPendingEntry** matched; int matchedN; } SendEntry;

  ldSubCacheRdLock(cacheP);

  //
  // Only the subscriptions that can match one of the pending entities - by its id and its types
  // (ldSubCacheCandidates) - each once, in the list's order
  //
  LdSubCacheItem** candV = NULL;
  int              candN = 0;

  for (int i = 0; i < pendingN; i++)
  {
    CorNode*         idP  = (pendingV[i].entityP != NULL) ? corTreeLookup(pendingV[i].entityP, "id") : NULL;
    const char*      id   = ((idP != NULL) && (idP->type == CorString)) ? idP->value.s : NULL;
    CorNode*         typP = (pendingV[i].entityP != NULL) ? corTreeLookup(pendingV[i].entityP, "type") : NULL;
    LdSubCacheItem** vP;
    int              n    = ldSubCacheCandidates(cacheP, id, typP, &corRest.kalloc, &vP);

    if (n == 0)
      continue;

    if (candN == 0)
    {
      candV = vP;
      candN = n;
      continue;
    }

    LdSubCacheItem** newV = (LdSubCacheItem**) corAlloc(&corRest.kalloc, (candN + n) * sizeof(LdSubCacheItem*));

    memcpy(newV, candV, candN * sizeof(LdSubCacheItem*));
    memcpy(&newV[candN], vP, n * sizeof(LdSubCacheItem*));
    candV  = newV;
    candN += n;
  }

  if ((pendingN > 1) && (candN > 1))                  // in the list's order, each once
  {
    qsort(candV, candN, sizeof(LdSubCacheItem*), candidateSeqCompare);

    int u = 1;
    for (int i = 1; i < candN; i++)
    {
      if (candV[i] != candV[u - 1])
        candV[u++] = candV[i];
    }
    candN = u;
  }

  int subCount = candN;
  SendEntry* sendV = (subCount > 0) ? (SendEntry*) corAlloc(&corRest.kalloc, subCount * sizeof(SendEntry)) : NULL;
  int        sendN = 0;

  for (int c = 0; c < candN; c++)
  {
    LdSubCacheItem* itemP = candV[c];

    //
    // Per-sub static checks (done once, regardless of pending count)
    //
    if (itemP->status == LdSubStatusPaused || itemP->status == LdSubStatusExpired || itemP->status == LdSubStatusStopped)
      continue;

    if (itemP->expiresAt > 0 && corRest.requestStartTime > itemP->expiresAt)
    {
      itemP->status = LdSubStatusExpired;
      continue;
    }

    // § 5.2.6.5.2 throttling — a throttled sub does NOT send from this (synchronous,
    // change-driven) path. Each match is BUFFERED into the coalesce-to-latest
    // dirty set; the periodic flush is the sole sender, so a burst's final state
    // is never dropped (the old behaviour did `continue` here = tail-loss) and
    // there is no sync-send vs flush race on the same item.
    bool throttled = (itemP->throttling > 0);

    //
    // Per-pending match pass
    //
    LdNotifyPendingEntry** matched  = (LdNotifyPendingEntry**) corAlloc(&corRest.kalloc, pendingN * sizeof(LdNotifyPendingEntry*));
    int                    matchedN = 0;

    for (int i = 0; i < pendingN; i++)
    {
      LdNotifyPendingEntry* p = &pendingV[i];
      if (p->entityP == NULL)
        continue;

      LdMergeReport* reportP = p->hasReport ? &p->report : NULL;

      CorNode*    entityIdP   = corTreeLookup(p->entityP, "id");
      CorNode*    entityTypeP = corTreeLookup(p->entityP, "type");
      const char* entityId    = (entityIdP != NULL && entityIdP->type == CorString) ? entityIdP->value.s : NULL;

      if (!triggerMatches(itemP, p->op, p->reasonsMask))
        continue;

      if (!entitiesMatch(itemP, entityId, entityTypeP))
        continue;

      if (!watchedAttrsMatch(itemP, p->entityP, p->op, reportP))
        continue;

      if ((itemP->notifyOn != LdNotifyOnUpdate) && (notifyOnMatches(itemP, p) == false))
        continue;

      if (itemP->scopeExpr != NULL)
      {
        CorNode* scopeP = corTreeLookup(p->entityP, LD_VOCAB_SCOPE);
        if (!ldEntityMatchScope(scopeP, itemP->scopeExpr))
          continue;
      }

      if (itemP->qExpr != NULL)
      {
        if (!ldEntityMatchQ(p->entityP, itemP->qExpr))
          continue;
      }

#if COR_WITH_NGSIV2_FORMATS
      if ((itemP->v2JexlExpression != NULL) && ((ldSubV2JexlMatch == NULL) || (ldSubV2JexlMatch(itemP, p->entityP, corNgsild.tenantName) == false)))
        continue;
#endif

      if (itemP->geoRel != NULL && cacheP->geoMatchFunc != NULL)
      {
        if (!cacheP->geoMatchFunc(p->entityP, itemP->geoRel, itemP->geoGeometry,
                                  itemP->geoCoordinates, itemP->geoProperty))
          continue;
      }

      if (throttled)
        ldThrottleDirtyUpsert(itemP, entityId, p->reasonsMask, p->op, p->deletedAtNs, p->entityP);
      else
        matched[matchedN++] = p;
    }

    if (matchedN > 0 && sendV != NULL)
    {
      sendV[sendN].itemP    = itemP;
      sendV[sendN].matched  = matched;
      sendV[sendN].matchedN = matchedN;
      ldSubCacheItemPin(itemP);    // keep alive across the (slow, lock-free) send
      sendN++;
    }
  }

  ldSubCacheUnlock(cacheP);

  // Send lock-free; the items are pinned so a concurrent sub DELETE can't free
  // them out from under us (it parks them on retiredList until we unpin).
  for (int s = 0; s < sendN; s++)
  {
    notificationSendMany(sendV[s].itemP, sendV[s].matched, sendV[s].matchedN);
    ldSubCacheItemUnpin(sendV[s].itemP);
  }
}



// -----------------------------------------------------------------------------
//
// ldSubscriptionNotifyAssembled - notify one subscription of entities the broker assembled (split entities)
//
// The entities a Context Source notified for a subordinate of itemP, each assembled from every source (storage
// shape) - the subordinate was not given the filters (ldDistSub, splitReduce): q, geoQ and scopeQ are applied
// here, to the whole entity, and the notification is rendered as one of the subscription's own (format,
// attributes, pick/omit, join, ...). No change report: a Context Source's notification does not carry one.
//
// itemP is pinned by the caller. Returns the number of entities notified (0: none matched, nothing sent).
//
int ldSubscriptionNotifyAssembled(LdSubCache* cacheP, LdSubCacheItem* itemP, CorNode** entityV, int entityN)
{
  if ((itemP == NULL) || (entityN <= 0))
    return 0;

  LdNotifyPendingEntry*  pendingV = (LdNotifyPendingEntry*)  corAlloc(&corRest.kalloc, entityN * sizeof(LdNotifyPendingEntry));
  LdNotifyPendingEntry** matched  = (LdNotifyPendingEntry**) corAlloc(&corRest.kalloc, entityN * sizeof(LdNotifyPendingEntry*));
  int                    matchedN = 0;

  memset(pendingV, 0, entityN * sizeof(LdNotifyPendingEntry));

  for (int ix = 0; ix < entityN; ix++)
  {
    CorNode* entityP = entityV[ix];

    if (entityP == NULL)
      continue;

    if (itemP->scopeExpr != NULL)
    {
      if (!ldEntityMatchScope(corTreeLookup(entityP, LD_VOCAB_SCOPE), itemP->scopeExpr))
        continue;
    }

    if ((itemP->qExpr != NULL) && (ldEntityMatchQ(entityP, itemP->qExpr) == false))
      continue;

#if COR_WITH_NGSIV2_FORMATS
    if ((itemP->v2JexlExpression != NULL) && ((ldSubV2JexlMatch == NULL) || (ldSubV2JexlMatch(itemP, entityP, corNgsild.tenantName) == false)))
      continue;
#endif

    if ((itemP->geoRel != NULL) && (cacheP != NULL) && (cacheP->geoMatchFunc != NULL))
    {
      if (!cacheP->geoMatchFunc(entityP, itemP->geoRel, itemP->geoGeometry, itemP->geoCoordinates, itemP->geoProperty))
        continue;
    }

    pendingV[ix].entityP = entityP;
    pendingV[ix].op      = LdNotifyEntityUpdate;
    matched[matchedN++]  = &pendingV[ix];
  }

  if (matchedN > 0)
    notificationSendMany(itemP, matched, matchedN);

  return matchedN;
}



// -----------------------------------------------------------------------------
//
// § 5.2.6.5.2 throttling — coalesce-to-latest flush
//
// A throttled subscription never sends from the synchronous change-driven path
// (ldSubscriptionNotifyBatch buffers its matches into the dirty set). This
// periodic flush is its SOLE sender: once per second it walks the sub cache and,
// for every throttled sub whose window has elapsed and whose dirty set is
// non-empty, sends ONE coalesced notification carrying the LATEST state of each
// buffered entity. Updates are re-queried at flush (so the body is current and
// the buffer stays O(1)/update); a buffered DELETE carries the state captured at
// delete time (a gone entity can't be re-queried).
//
static LdThrottleRetrieveFunc throttleRetrieveFn  = NULL;
static LdTenantCachesFn       throttleCachesFn    = NULL;



//
// throttleFlushCache - one tenant's subscription cache
//
static void throttleFlushCache(LdSubCache* cacheP, void* tenantP, uint64_t now)
{
  if (cacheP == NULL)
    return;

  // Phase 1 — under the rdlock, pin every throttled sub that is due to flush.
  // (dirtyN is read without dirtyLock: a benign gate — a missed/extra item is
  // caught next tick or drains to 0 below.)
  ldSubCacheRdLock(cacheP);

  int subCount = 0;
  for (LdSubCacheItem* c = cacheP->itemList; c != NULL; c = c->next)
    subCount++;

  LdSubCacheItem** dueV = (subCount > 0) ? (LdSubCacheItem**) corAlloc(&corRest.kalloc, subCount * sizeof(LdSubCacheItem*)) : NULL;
  int              dueN = 0;

  for (LdSubCacheItem* itemP = cacheP->itemList; itemP != NULL && dueV != NULL; itemP = itemP->next)
  {
    if (itemP->throttling <= 0 || itemP->dirtyN == 0)
      continue;
    if (itemP->status == LdSubStatusPaused || itemP->status == LdSubStatusExpired || itemP->status == LdSubStatusStopped)
      continue;

    if (itemP->expiresAt > 0 && now > itemP->expiresAt)   // § 10.5.7: notified while active only
    {
      itemP->status = LdSubStatusExpired;
      continue;
    }

    uint64_t throttlingNs = (uint64_t) (itemP->throttling * 1e9);
    if (itemP->lastNotification + throttlingNs > now)
      continue;

    ldSubCacheItemPin(itemP);
    dueV[dueN++] = itemP;
  }

  ldSubCacheUnlock(cacheP);

  // Phase 2 — lock-free (items pinned): drain each due sub and send one
  // coalesced notification with the latest state of every buffered entity.
  for (int d = 0; d < dueN; d++)
  {
    LdSubCacheItem*  itemP    = dueV[d];
    LdThrottleEntry* entriesV = NULL;
    int              entriesN = 0;

    ldThrottleDirtyDrain(itemP, &entriesV, &entriesN);

    if (entriesN == 0)   // raced empty since the Phase-1 gate
    {
      ldThrottleDirtyEntriesFree(entriesV, entriesN);
      ldSubCacheItemUnpin(itemP);
      continue;
    }

    LdNotifyPendingEntry*  peArr  = (LdNotifyPendingEntry*)  corAlloc(&corRest.kalloc, entriesN * sizeof(LdNotifyPendingEntry));
    LdNotifyPendingEntry** pePtrs = (LdNotifyPendingEntry**) corAlloc(&corRest.kalloc, entriesN * sizeof(LdNotifyPendingEntry*));
    int                    peN    = 0;

    for (int i = 0; i < entriesN; i++)
    {
      LdThrottleEntry* e     = &entriesV[i];
      CorNode*         state = NULL;
      LdNotifyOp       op    = LdNotifyEntityUpdate;
      uint64_t         delNs = 0;

      if (e->op == LdNotifyEntityDelete)
      {
        state = e->deleteState;        // captured at delete time (can't re-query a gone entity)
        op    = LdNotifyEntityDelete;
        delNs = e->deletedAtNs;
      }
      else
      {
        state = (throttleRetrieveFn != NULL) ? throttleRetrieveFn(tenantP, e->entityId, &corRest.kalloc) : NULL;
        if (state == NULL)             // vanished without a delete record — skip
          continue;
      }

      peArr[peN].entityP     = state;
      peArr[peN].op          = op;
      peArr[peN].hasReport   = false;
      memset(&peArr[peN].report, 0, sizeof(peArr[peN].report));
      peArr[peN].reasonsMask = e->reasonsMask;
      peArr[peN].changeLevelV = NULL;
      peArr[peN].deletedAtNs = delNs;
      pePtrs[peN] = &peArr[peN];
      peN++;
    }

    if (peN > 0)
    {
      notificationSendMany(itemP, pePtrs, peN);
      itemP->lastNotification = now;
    }

    ldThrottleDirtyEntriesFree(entriesV, entriesN);
    ldSubCacheItemUnpin(itemP);
  }
}



typedef struct { uint64_t now; } ThrottleTickArg;

static void throttleVisit(LdTenantCaches* tcP, void* arg)
{
  throttleFlushCache(tcP->subCacheP, tcP->tenantP, ((ThrottleTickArg*) arg)->now);
}

//
// throttleFlushTick - registered with the periodic-dispatch engine (1 Hz): every tenant
//
static void throttleFlushTick(void* ctx, uint64_t now, CorAlloc* kaP)
{
  (void) ctx;
  (void) kaP;

  if (throttleCachesFn == NULL)
    return;

  ThrottleTickArg arg = { now };
  throttleCachesFn(throttleVisit, &arg);
}



//
// ldThrottleFlushStart - register the coalesce-to-latest flush with the
// periodic loop. retrieveFn is the broker's "retrieve one entity by id" hook
// (the lib has no DB access). It was registered with tenant0's cache alone:
// on any other tenant the coalesced notification never came.
//
void ldThrottleFlushStart(LdTenantCachesFn cachesFn, LdThrottleRetrieveFunc retrieveFn)
{
  throttleCachesFn   = cachesFn;
  throttleRetrieveFn = retrieveFn;
  ldPeriodicLoopRegister(throttleFlushTick, NULL);
}
