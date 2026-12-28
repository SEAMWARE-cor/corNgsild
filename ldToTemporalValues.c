//
// FILE            ldToTemporalValues.c
//
// AUTHOR          Ken Zangelin
//
// Copyright 2026 Seamware
// SPDX-License-Identifier: Apache-2.0
//
// § 5.3.2.6 — simplified temporal representation. See header for the shape.
//
#include <stddef.h>                                      // NULL
#include <string.h>                                      // strcmp

#include "corAlloc/CorAlloc.h"                          // CorAlloc
#include "corTree/CorNode.h"                             // CorNode
#include "corTree/corTreeBuilder.h"                      // corTreeObject, corTreeArray, corTreeString, corTreeChildAdd
#include "corTree/corTreeLookup.h"                       // corTreeLookup
#include "corTree/corTreeClone.h"                        // corTreeClone

#include "corJsonld/corLdCompact.h"                      // corLdCompact
#include "corJsonld/corLdInit.h"                         // corLdCoreContext

#include "corNgsild/ldTemporalValue.h"                    // ldTemporalForm
#include "corNgsild/CorNgsild.h"                         // corNgsild (response @context, format, aggrMethodsV)
#include "corNgsild/ldIsEntityKeyword.h"                 // ldIsEntityKeyword
#include "corNgsild/ldTermId.h"                           // ldTermId, CorTerm*
#include "corNgsild/ldToTemporalValues.h"                 // Own interface



// -----------------------------------------------------------------------------
//
// vocabCompactInPlace - compact a VocabProperty's `vocab` value(s) in place.
//
// The temporal store keeps vocab IRIs in expanded form (e.g.
// "https://uri.etsi.org/ngsi-ld/default-context/monument"). On the
// temporalValues render path, corLdCompactTree only walks Object/Object-Array
// shapes — the per-instance pair `[ {vocab: "..."}, ts ]` lives one Array
// layer below where the generic walker reaches, so the inner string never
// gets compacted to its short form ("monument"). Compact here, inline,
// using the response @context (request context, falling back to core).
//
static void vocabCompactInPlace(CorNode* valP, CorAlloc* allocP)
{
  if (valP == NULL)
    return;

  CorLdContext* ctxP = (corNgsild.contextP != NULL) ? corNgsild.contextP : corLdCoreContext();
  if (ctxP == NULL)
    return;

  if (valP->type == CorString)
  {
    const char* cv = corLdCompact(ctxP, valP->value.s, allocP);
    if (cv != NULL)
      valP->value.s = (char*) cv;
  }
  else if (valP->type == CorArray)
  {
    for (CorNode* itemP = valP->value.head; itemP != NULL; itemP = itemP->next)
    {
      if (itemP->type != CorString)
        continue;
      const char* cv = corLdCompact(ctxP, itemP->value.s, allocP);
      if (cv != NULL)
        itemP->value.s = (char*) cv;
    }
  }
}



// -----------------------------------------------------------------------------
//
// valuesKeyForType - the temporal-values container key for each attr type.
//
//   § 5.3.2.6  Property         → "values"
//   § 5.3.2.6  GeoProperty       → "values"
//   § 5.3.2.6  ListProperty      → "valueLists"
//   § 5.3.2.6  JsonProperty      → "jsons"
//   § 5.3.2.6 LanguageProperty  → "languageMaps"
//   § 5.3.2.6  VocabProperty     → "vocabs"
//   § 5.3.2.6  Relationship      → "objects"
//   § 5.3.2.6  ListRelationship  → "objectLists"
//
static const char* valuesKeyForType(const char* attrType)
{
  if (attrType == NULL)                            return "values";
  if (strcmp(attrType, "Relationship")     == 0)   return "objects";
  if (strcmp(attrType, "ListRelationship") == 0)   return "objectLists";
  if (strcmp(attrType, "LanguageProperty") == 0)   return "languageMaps";
  if (strcmp(attrType, "ListProperty")     == 0)   return "valueLists";
  if (strcmp(attrType, "JsonProperty")     == 0)   return "jsons";
  if (strcmp(attrType, "VocabProperty")    == 0)   return "vocabs";
  if (strcmp(attrType, "TemporalProperty") == 0)   return "dateTimeValues";   // or dateValues, timeValues - its form (transformAttr)
  return "values";
}



// -----------------------------------------------------------------------------
//
// firstElementKey - the key under each instance carrying the value
// (matches storage shape, NOT necessarily the wire shape — for the
// wrapped types JsonProperty / VocabProperty, the wire pair includes
// the {key: value} object, but the instance still stores just the
// value under that key).
//
//   Property / GeoProperty             → "value"
//   ListProperty                       → "valueList"
//   JsonProperty                       → "json"
//   VocabProperty                      → "vocab"
//   LanguageProperty                   → "languageMap"
//   Relationship                       → "object"
//   ListRelationship                   → "objectList"
//
static const char* firstElementKey(const char* attrType)
{
  if (attrType == NULL)                            return "value";
  if (strcmp(attrType, "Relationship")     == 0)   return "object";
  if (strcmp(attrType, "ListRelationship") == 0)   return "objectList";
  if (strcmp(attrType, "LanguageProperty") == 0)   return "languageMap";
  if (strcmp(attrType, "ListProperty")     == 0)   return "valueList";
  if (strcmp(attrType, "JsonProperty")     == 0)   return "json";
  if (strcmp(attrType, "VocabProperty")    == 0)   return "vocab";
  return "value";
}



// -----------------------------------------------------------------------------
//
// firstElementWrapped - true when the wire pair's first element must be
// the wrapped {key: value} object instead of a bare value (§ 5.3.2.6 —
// see EXAMPLE 2 for LanguageProperty {"languageMap": {...}}, EXAMPLE 4
// for JsonProperty {"json": ...}, EXAMPLE 5 for VocabProperty
// {"vocab": ...}).
//
static bool firstElementWrapped(const char* attrType)
{
  if (attrType == NULL) return false;
  if (strcmp(attrType, "LanguageProperty") == 0) return true;
  if (strcmp(attrType, "JsonProperty")     == 0) return true;
  if (strcmp(attrType, "VocabProperty")    == 0) return true;
  return false;
}



// -----------------------------------------------------------------------------
//
// temporalKeyOf - the value key of a TemporalProperty's instance: dateTimeValue, dateValue or timeValue
//
static const char* temporalKeyOf(CorNode* instP)
{
  for (CorNode* childP = instP->value.head; childP != NULL; childP = childP->next)
  {
    if (ldTemporalForm(childP) != LdTemporalNone)
      return childP->name;
  }

  return "dateTimeValue";
}



// -----------------------------------------------------------------------------
//
// addPair - render one instance's [value, timestamp] pair into valuesArray.
//
static void addPair(CorNode*     valuesArray,
                    CorNode*     instP,
                    const char*  firstKey,
                    bool         wrapped,
                    const char*  timeProp,
                    CorAlloc*    allocP)
{
  CorNode* valP = corTreeLookup(instP, firstKey);
  CorNode* tsP = corTreeLookup(instP, timeProp);
  CorNode* pair = corTreeArray(allocP, NULL);

  if (valP != NULL)
  {
    CorNode* clone = corTreeClone(allocP, valP);
    if (wrapped)
    {
      // JsonProperty / VocabProperty: pair is [{json/vocab: value}, ts].
      // VocabProperty's `vocab` is @type:@vocab — IRIs in the store have
      // to come out compacted on the wire.
      if (strcmp(firstKey, "vocab") == 0)
        vocabCompactInPlace(clone, allocP);
      ldNodeRename(clone, (char*) firstKey);
      CorNode* wrapper = corTreeObject(allocP, NULL);
      corTreeChildAdd(wrapper, clone);
      corTreeChildAdd(pair, wrapper);
    }
    else if ((clone->type != CorArray) && ((strcmp(firstKey, "valueList") == 0) || (strcmp(firstKey, "objectList") == 0)))
    {
      // ListProperty / ListRelationship: the pair's first element "shall be an ordered array" (§ 5.3.2.6). A deleted
      // instance stores the NGSI-LD Null as a bare string (§ 5.3.2.5) - as a list that is ["urn:ngsi-ld:null"].
      ldNodeRename(clone, NULL);
      CorNode* listP = corTreeArray(allocP, NULL);
      corTreeChildAdd(listP, clone);
      corTreeChildAdd(pair, listP);
    }
    else
    {
      ldNodeRename(clone, NULL);
      corTreeChildAdd(pair, clone);
    }
  }
  else
  {
    corTreeChildAdd(pair, corTreeNull(allocP, NULL));
  }

  if (tsP != NULL && tsP->type == CorString)
    corTreeChildAdd(pair, corTreeString(allocP, NULL, tsP->value.s));
  else
    corTreeChildAdd(pair, corTreeNull(allocP, NULL));

  corTreeChildAdd(valuesArray, pair);
}



// -----------------------------------------------------------------------------
//
// Series - the instances of an attribute that share a datasetId
//
typedef struct Series
{
  struct Series*  next;
  const char*     datasetId;                        // NULL: the default instance
  const char*     attrType;
  CorNode*        valuesP;                          // its pairs
} Series;



// -----------------------------------------------------------------------------
//
// attrTypeOf -
//
static const char* attrTypeOf(CorNode* instP)
{
  CorNode* typeP = corTreeLookup(instP, "type");

  return ((typeP != NULL) && (typeP->type == CorString)) ? typeP->value.s : "Property";
}



// -----------------------------------------------------------------------------
//
// seriesOf - the series of an instance, a new one if it is the first with its datasetId. NULL: no memory
//
static Series* seriesOf(Series** listPP, CorNode* instP, CorAlloc* allocP, CorAlloc* faP)
{
  CorNode*    datasetIdP = corTreeLookup(instP, "datasetId");
  const char* datasetId  = ((datasetIdP != NULL) && (datasetIdP->type == CorString)) ? datasetIdP->value.s : NULL;

  while (*listPP != NULL)
  {
    const char* id = (*listPP)->datasetId;

    if ((id == datasetId) || ((id != NULL) && (datasetId != NULL) && (strcmp(id, datasetId) == 0)))
      return *listPP;
    listPP = &(*listPP)->next;
  }

  Series* seriesP = (Series*) corAlloc(faP, sizeof(Series));
  if (seriesP == NULL)
    return NULL;

  seriesP->next      = NULL;
  seriesP->datasetId = datasetId;
  seriesP->attrType  = attrTypeOf(instP);

  //
  // A user-defined TemporalProperty: dateTimeValues, dateValues or timeValues - its first instance's form - and each pair wrapped as
  // { dateTimeValue | dateValue | timeValue : value }, the key its own instance's (a PATCH may change the form)
  //
  const char* valuesKey = valuesKeyForType(seriesP->attrType);
  if (strcmp(seriesP->attrType, "TemporalProperty") == 0)
  {
    const char* key = temporalKeyOf(instP);
    valuesKey = (strcmp(key, "dateValue") == 0) ? "dateValues" : (strcmp(key, "timeValue") == 0) ? "timeValues" : "dateTimeValues";
  }
  seriesP->valuesP = corTreeArray(allocP, valuesKey);

  *listPP = seriesP;
  return seriesP;
}



// -----------------------------------------------------------------------------
//
// seriesFill - the object 'outP' becomes { type, datasetId, <values>: [ [value, time], ... ] }
//
static void seriesFill(CorNode* outP, Series* seriesP, CorAlloc* allocP)
{
  corTreeChildAdd(outP, corTreeString(allocP, "type", seriesP->attrType));
  if (seriesP->datasetId != NULL)
    corTreeChildAdd(outP, corTreeString(allocP, "datasetId", seriesP->datasetId));
  corTreeChildAdd(outP, seriesP->valuesP);
}



// -----------------------------------------------------------------------------
//
// transformAttr - replace a CorArray-of-instances attr with the simplified
//                 simplified-temporal shape. The attr's instances are grouped
//                 by datasetId (§ 8.5: Attribute instances with distinct
//                 datasetId are independent series). When there is exactly
//                 one group (the default — i.e. all instances share the
//                 same or no datasetId), the attr collapses to a single
//                 object { type, valuesKey: [...] }. When there are
//                 multiple groups, the attr becomes an ARRAY of such
//                 objects, each carrying its own "datasetId" member.
//
static void transformAttr(CorNode* attrP, const char* timeProp, CorAlloc* allocP, CorAlloc* faP)
{
  //
  // The series, one per datasetId, in the order of their first instances - whose type is that of the series.
  // No instance: { type: "Property", values: [] }
  //
  Series* seriesList = NULL;

  for (CorNode* instP = attrP->value.head; instP != NULL; instP = instP->next)
  {
    if (instP->type != CorObject)
      continue;

    Series* seriesP = seriesOf(&seriesList, instP, allocP, faP);
    if (seriesP == NULL)
      return;

    const char* attrType = attrTypeOf(instP);                // an instance may be of another type than the first: the attribute was replaced
    bool        temporal = (strcmp(attrType, "TemporalProperty") == 0);

    addPair(seriesP->valuesP, instP, temporal ? temporalKeyOf(instP) : firstElementKey(attrType), temporal || firstElementWrapped(attrType), timeProp, allocP);
  }

  attrP->value.head = NULL;
  attrP->value.tail = NULL;

  if ((seriesList != NULL) && (seriesList->next != NULL))
  {
    for (Series* seriesP = seriesList; seriesP != NULL; seriesP = seriesP->next)
    {
      CorNode* objectP = corTreeObject(allocP, NULL);
      seriesFill(objectP, seriesP, allocP);
      corTreeChildAdd(attrP, objectP);
    }
    return;
  }

  attrP->type = CorObject;
  if (seriesList != NULL)
    seriesFill(attrP, seriesList, allocP);
  else
  {
    corTreeChildAdd(attrP, corTreeString(allocP, "type", "Property"));
    corTreeChildAdd(attrP, corTreeArray(allocP, "values"));
  }
}



// -----------------------------------------------------------------------------
//
// transformEntity - apply transformAttr to every attribute child of one entity
//
static void transformEntity(CorNode* entityP, const char* timeProp, CorAlloc* allocP, CorAlloc* faP)
{
  if (entityP == NULL || entityP->type != CorObject)
    return;

  for (CorNode* childP = entityP->value.head; childP != NULL; childP = childP->next)
  {
    if (childP->name == NULL)
      continue;
    // § 5.3.2.5: the Scope's temporal evolution is represented as a Property,
    // so it gets the same pair-compression as any attr in simplified-temporal
    // mode (see TS 104-176 § A.3.4.3 for the wire example). Every other
    // entity keyword stays untouched.
    if (ldIsEntityMember(childP) && ldTermId(childP) != CorTermScope)
      continue;
    if (childP->type != CorArray)
      continue;
    transformAttr(childP, timeProp, allocP, faP);
  }
}



// -----------------------------------------------------------------------------
//
// ldToTemporalValues -
//
void ldToTemporalValues(CorNode* treeP, const char* timeProp, CorAlloc* allocP, CorAlloc* faP)
{
  if (treeP == NULL)
    return;

  if (timeProp == NULL || timeProp[0] == 0)
    timeProp = "observedAt";

  if (treeP->type == CorArray)
  {
    for (CorNode* itemP = treeP->value.head; itemP != NULL; itemP = itemP->next)
      transformEntity(itemP, timeProp, allocP, faP);
  }
  else
  {
    transformEntity(treeP, timeProp, allocP, faP);
  }
}



// -----------------------------------------------------------------------------
//
// ldTemporalEmptyAttrsAdd - an entity's requested attributes with no instance in the range, each one added
// without instances, in the shape of the requested format (after ldToTemporalValues / ldToAggregatedValues):
//
//   normalized        "<attr>": []
//   temporalValues    "<attr>": { "type": <its type>, <values|objects|languageMaps|...>: [] }
//   aggregatedValues  "<attr>": { "type": <its type>, <each aggrMethod>: [] } - a Property or a Relationship;
//                     the other types are not aggregated: []
//
// emptyAttrsP: { <expanded name>: "<attribute type>" } (corNgsild.temporalEmptyAttrsP). The entity ID selects the
// entity, attrs and the temporal query only project: an existing entity comes back whatever they leave
//
void ldTemporalEmptyAttrsAdd(CorNode* entityP, CorNode* emptyAttrsP, CorAlloc* allocP)
{
  if ((entityP == NULL) || (entityP->type != CorObject) || (emptyAttrsP == NULL))
    return;

  for (CorNode* eP = emptyAttrsP->value.head; eP != NULL; eP = eP->next)
  {
    if ((eP->name == NULL) || (eP->type != CorString) || (corTreeLookup(entityP, eP->name) != NULL))
      continue;

    const char* attrType = eP->value.s;
    bool        aggr     = (corNgsild.format == LdFormatAggregatedValues) && (corNgsild.aggrMethodsV != NULL) &&
                           ((strcmp(attrType, "Property") == 0) || (strcmp(attrType, "Relationship") == 0));
    CorNode*    attrP;

    if ((corNgsild.format == LdFormatTemporalValues) || aggr)
    {
      attrP = corTreeObject(allocP, eP->name);
      corTreeChildAdd(attrP, corTreeString(allocP, "type", attrType));

      if (aggr)
      {
        for (int i = 0; corNgsild.aggrMethodsV[i] != NULL; i++)
          corTreeChildAdd(attrP, corTreeArray(allocP, corNgsild.aggrMethodsV[i]));
      }
      else
        corTreeChildAdd(attrP, corTreeArray(allocP, valuesKeyForType(attrType)));
    }
    else
      attrP = corTreeArray(allocP, eP->name);

    corTreeChildAdd(entityP, attrP);
  }
}
