//
// FILE            ldRender.c
//
// AUTHOR          Ken Zangelin
//
// Copyright 2026 Seamware
// SPDX-License-Identifier: Apache-2.0
// 
//
#include <stdbool.h>                                     // bool
#include <string.h>                                      // strcmp

#include "corBase/corLibLog.h"                         // COR_LIB_*
#include "corAlloc/CorAlloc.h"                         // CorAlloc
#include "corTree/CorNode.h"                             // CorNode
#include "corTree/corTreeBuilder.h"                      // corTreeChildAdd, corTreeChildRemove, corTreeObject
#include "corTree/corTreeLookup.h"                       // corTreeLookup

#include "corNgsild/ldTemporalValue.h"                    // ldTemporalForm
#include "corNgsild/ldAttrMember.h"                      // ldAttrMemberOf
#include "corNgsild/ldTermClass.h"                       // ldTermClass, LD_TC_*
#include "corNgsild/LdAttrType.h"                         // LdAttrType
#include "corNgsild/LdVocab.h"                            // LD_VOCAB_*
#include "corNgsild/ldAttrTypeDetect.h"                   // ldAttrTypeDetect
#include "corNgsild/ldIsEntityKeyword.h"                  // ldIsEntityKeyword
#include "corNgsild/ldRender.h"                           // Own interface
#include "corNgsild/ldTraceLevels.h"                      // LdTRender
#include "corNgsild/ldTermId.h"                           // ldTermId, CorTerm*



// -----------------------------------------------------------------------------
//
// isAttrKeyword -
//
static bool isAttrKeyword(CorNode* nodeP)
{
  return ldAttrMemberOf(nodeP) != 0;   // an Attribute's own member - not a sub-attribute
}



// -----------------------------------------------------------------------------
//
// attrTypeCanBeInferred - check if the type can be inferred from the value key
//
// GeoProperty shares the "value" key with Property; its type is inferred from the value, a GeoJSON
// geometry (§ 5.2.6.4 + the Concise-to-Normalized Expansion of § 5.3.2.3, step 2 - ldNormalizeInput).
//
static bool attrTypeCanBeInferred(LdAttrType attrType)
{
  switch (attrType)
  {
  case LdAttrProperty:         return true;    // from hasValue
  case LdAttrRelationship:     return true;    // from hasObject
  case LdAttrLanguageProperty: return true;    // from hasLanguageMap
  case LdAttrVocabProperty:    return true;    // from hasVocab
  case LdAttrListProperty:     return true;    // from hasValueList
  case LdAttrListRelationship: return true;    // from hasObjectList
  case LdAttrJsonProperty:     return true;    // from hasJSON
  case LdAttrTemporalProperty: return true;    // from dateTimeValue, dateValue, timeValue
  case LdAttrGeoProperty:      return true;    // from a GeoJSON geometry in hasValue
  default:                     return false;
  }
}



// =============================================================================
//
// toConcise - remove "type" when it can be inferred from the value key
//
// =============================================================================



// -----------------------------------------------------------------------------
//
// attrToConcise - inArray: an instance of a multi-attribute - it stays an object, never collapses to its bare
// value (see the collapse below)
//
static void attrToConcise(CorNode* attrP, bool inArray)
{
  if (attrP->type != CorObject)
    return;

  LdAttrType attrType = ldAttrTypeDetect(attrP);
  if (attrType == LdAttrNone)
    return;

  // Remove "type" if it can be inferred
  if (attrTypeCanBeInferred(attrType) == true)
  {
    CorNode* prevP = NULL;
    for (CorNode* childP = attrP->value.head; childP != NULL; childP = childP->next)
    {
      if (ldTermId(childP) == CorTermType)
      {
        if (prevP == NULL)
          attrP->value.head = childP->next;
        else
          prevP->next = childP->next;

        if (attrP->value.tail == childP)
          attrP->value.tail = prevP;

        break;
      }
      prevP = childP;
    }
  }

  // Recurse into sub-attributes
  for (CorNode* childP = attrP->value.head; childP != NULL; childP = childP->next)
  {
    if (isAttrKeyword(childP) == false)
      attrToConcise(childP, false);
  }

  // A Property or GeoProperty with no sub-attributes (sysAttrs are scalars
  // dropped earlier) carries ONLY its value, so concise == simplified: emit the
  // bare value — scalar, array, or (for GeoProperty) the GeoJSON object. Only
  // these two types may collapse; every other type keeps its value-key so the
  // concise form stays lossless (a bare array/object would be indistinguishable
  // from a Property value).
  //
  // An instance of a multi-attribute does not collapse: the array is all objects -
  //
  //     "name": [ { "value": "Eiffel Tower" }, { "value": "Tour Eiffel", "datasetId": "urn:fr" } ]
  //
  // not a bare value beside objects. Decided by the ETSI test-suite group on MR !304 (018_23_10), 2026-11-03.
  //
  if ((inArray == false) && ((attrType == LdAttrProperty) || (attrType == LdAttrGeoProperty)))
  {
    CorNode* valueP    = NULL;
    bool     valueOnly = true;

    for (CorNode* childP = attrP->value.head; childP != NULL; childP = childP->next)
    {
      if (ldTermId(childP) == CorTermType)
        continue;
      else if (ldTermId(childP) == CorTermValue)
        valueP = childP;
      else
        valueOnly = false;
    }

    if ((valueOnly == true) && (valueP != NULL))
    {
      attrP->type  = valueP->type;
      attrP->value = valueP->value;
    }
  }
}



// -----------------------------------------------------------------------------
//
// ldToConcise -
//
bool ldToConcise(CorNode* entityP, CorAlloc* faP)
{
  if (entityP == NULL || entityP->type != CorObject)
    return false;

  for (CorNode* childP = entityP->value.head; childP != NULL; childP = childP->next)
  {
    if (ldIsEntityMember(childP) == true)
      continue;

    //
    // § 5.3.2.3 Normalized-to-Concise step 1: "In the multi-attribute case (see
    // clause 8.5), this becomes a series of values (an array of JSON objects)
    // and the operation shall be run on each element of the array."
    //
    // So a multi-attribute compacts per instance, exactly like a single one -
    // datasetId is a defined member of the Attribute type (step 4) and stays.
    // Skipping the array is what left every instance carrying its "type" while
    // the single-instance attribute beside it had dropped it.
    //
    if (childP->type == CorArray)
    {
      for (CorNode* instP = childP->value.head; instP != NULL; instP = instP->next)
        attrToConcise(instP, true);
    }
    else
      attrToConcise(childP, false);
  }

  COR_LIB_T(LdTRender, "Entity converted to concise format");
  return true;
}



// =============================================================================
//
// toSimplified - flatten attributes to plain key-value pairs (lossy)
//
// =============================================================================



// -----------------------------------------------------------------------------
//
// ldAttrValueNode - find the value-holding node of a normalized/concise attribute
//
// Returns the member that carries the attribute's value, whichever it is for the
// attribute type: value / object / languageMap / vocab / valueList / objectList /
// json. NULL if none present.
//
CorNode* ldAttrValueNode(CorNode* attrP)
{
  if (attrP->type != CorObject)
    return NULL;

  for (CorNode* childP = attrP->value.head; childP != NULL; childP = childP->next)
  {
    if (ldTermId(childP) == CorTermValue)        return childP;
    if (ldTermId(childP) == CorTermObject)       return childP;
    if (ldTermId(childP) == CorTermLanguageMap)  return childP;
    if (ldTermId(childP) == CorTermVocab)        return childP;
    if (ldTermId(childP) == CorTermValueList)    return childP;
    if (ldTermId(childP) == CorTermObjectList)   return childP;
    if (ldTermId(childP) == CorTermJson)         return childP;
    if (ldTemporalForm(childP) != LdTemporalNone) return childP;
  }

  return NULL;
}



// -----------------------------------------------------------------------------
//
// attrToSimplified - an instance of an attribute becomes its value in the simplified format (§ 5.3.2.4)
//
static void attrToSimplified(CorNode* attrP, CorAlloc* faP)
{
  // § 7.7.2 + § 5.3.2.4: join=inline attaches the linked Entity under
  // `entity` on the Relationship instance. In simplified format with
  // join, the value of the Relationship is the inlined Entity (itself
  // simplified) - not the URI in `object`.
  // A ListRelationship's are under `entityList` (§ 5.2.6.4.9), an array always.
  // Multivalued join (§ C.2.2.1.2): the ARRAY of inlined Entities, each itself simplified.
  CorNode* entityValP = corTreeLookup(attrP, "entity");
  if (entityValP == NULL)
    entityValP = corTreeLookup(attrP, "entityList");

  if ((entityValP != NULL) && ((entityValP->type == CorObject) || (entityValP->type == CorArray)))
  {
    if (entityValP->type == CorObject)
      ldToSimplified(entityValP, faP);
    else
    {
      for (CorNode* linkedP = entityValP->value.head; linkedP != NULL; linkedP = linkedP->next)
        ldToSimplified(linkedP, faP);
    }

    attrP->type  = entityValP->type;
    attrP->value = entityValP->value;
    return;
  }

  CorNode* valueP = ldAttrValueNode(attrP);
  if (valueP == NULL)
    return;

  if ((ldTermId(valueP) == CorTermLanguageMap) ||
      (ldTermId(valueP) == CorTermVocab) ||
      (ldTermId(valueP) == CorTermJson) ||
      (ldTemporalForm(valueP) != LdTemporalNone))
  {
    // § 5.2.6.4: LanguageProperty / VocabProperty / JsonProperty keep the
    // { languageMap | vocab | json : value } wrapper in simplified form - and a TemporalProperty its
    // { dateTimeValue | dateValue | timeValue : value }: a bare string would be a Property's.
    // Drop "type" and any sub-attrs, keeping just the value node.
    valueP->next      = NULL;
    attrP->value.head = valueP;
    attrP->value.tail = valueP;
  }
  else
  {
    // Property / GeoProperty / Relationship / List* reduce to the bare value.
    attrP->type  = valueP->type;
    attrP->value = valueP->value;
  }
}



// -----------------------------------------------------------------------------
//
// ldToSimplified -
//
bool ldToSimplified(CorNode* entityP, CorAlloc* faP)
{
  if (entityP == NULL || entityP->type != CorObject)
    return false;

  for (CorNode* childP = entityP->value.head; childP != NULL; childP = childP->next)
  {
    if (ldIsEntityMember(childP) == true)
      continue;

    if (childP->type == CorObject)
      attrToSimplified(childP, faP);
    else if (childP->type == CorArray)
    {
      //
      // § 5.3.2.4 "Multi-Attribute Representation": a multi-attribute does NOT
      // simplify to its bare value like a single-instance one - it becomes
      //
      //     "speed": { "dataset": { "@none": 55, "urn:ngsi-ld:ds:1": 54.5 } }
      //
      // keyed by datasetId, each value simplified as that of a single instance, with the
      // default instance under the JSON-LD keyword "@none" (annex C.2.2.4.2).
      //
      CorNode* datasetMap = corTreeObject(faP, "dataset");
      CorNode* instP      = childP->value.head;

      while (instP != NULL)
      {
        CorNode* nextP = instP->next;

        if (ldAttrValueNode(instP) != NULL)
        {
          CorNode*    dsP   = corTreeLookup(instP, "datasetId");
          const char* dsKey = (dsP != NULL && dsP->type == CorString) ? dsP->value.s : "@none";

          attrToSimplified(instP, faP);
          ldNodeRename(instP, (char*) dsKey);
          instP->next = NULL;
          corTreeChildAdd(datasetMap, instP);
        }

        instP = nextP;
      }

      childP->type       = CorObject;
      childP->value.head = NULL;
      childP->value.tail = NULL;
      corTreeChildAdd(childP, datasetMap);
    }
  }

  COR_LIB_T(LdTRender, "Entity converted to simplified format");
  return true;
}
