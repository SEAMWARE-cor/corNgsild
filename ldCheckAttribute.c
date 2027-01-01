//
// FILE            ldCheckAttribute.c
//
// AUTHOR          Ken Zangelin
//
// Copyright 2026 Seamware
// SPDX-License-Identifier: Apache-2.0
// 
//
#include <stdbool.h>                                     // bool
#include <stdint.h>                                      // int64_t
#include <string.h>                                      // strcmp

#include "corBase/corLibLog.h"                         // COR_LIB_*
#include "corBase/corLanguageTagWellFormed.h"          // corLanguageTagWellFormed
#include "corAlloc/CorAlloc.h"                         // CorAlloc
#include "corHash/corHash.h"                           // corHashTableCreate, corHashItemLookup, corHashItemAdd
#include "corRest/corRest.h"                            // corRest
#include "corTree/corTreeBuilder.h"                    // corTreeChildRemove
#include "corTree/CorNode.h"                            // CorNode
#include "corTree/corTreeLookup.h"                      // corTreeLookup
#include "corJsonld/corLdExpand.h"                        // corLdValueObjectIs, corLdValueObjectCheck

#include "corNgsild/ldServiceDescription.h"           // ldServiceDescriptionIs, ldServiceDescriptionCheck
#include "corNgsild/ldAttrMember.h"                       // ldAttrMemberOf, ldAttrKeep, ldAttrDrop
#include "corNgsild/ldTermClass.h"                        // ldTermClass, LD_TC_*
#include "corNgsild/LdAttrType.h"                         // LdAttrType
#include "corNgsild/LdOp.h"                               // LdOp
#include "corNgsild/LdCheck.h"                            // STRING_CHECK, URI_CHECK, ...
#include "corNgsild/LdVocab.h"                            // LD_VOCAB_*
#include "corNgsild/ldTypes.h"                            // ldAttrTypeToString
#include "corNgsild/ldAttrTypeDetect.h"                   // ldAttrTypeDetect
#include "corNgsild/ldError.h"                            // ldError
#include "corNgsild/ldInit.h"                             // ldTypedValueCheck
#include "corNgsild/ldCheckGeo.h"                         // ldCheckGeo
#include "corNgsild/ldTemporalValue.h"                    // ldTemporalForm, ldTemporalValueParse
#include "corNgsild/ldLanguageKey.h"                      // ldLanguageTag
#include "corNgsild/CorNgsild.h"                          // corNgsild
#include "corNgsild/ldCheckAttribute.h"                   // Own interface
#include "corNgsild/ldTraceLevels.h"                      // LdTCheckAttr
#include "corNgsild/ldTermId.h"                           // ldTermId, CorTerm*



// -----------------------------------------------------------------------------
//
// isWellKnownGeoName - match the three names spec § 5.2.6.4.1 reserves as GeoProperty
//
// Per § 5.2.6.4.1, `location`, `observationSpace`, `operationSpace` are well-known
// GeoProperty attribute names — entities MUST NOT use them for any other
// attribute type. The validator runs after parseHook expansion so we accept
// both the short form (raw application/json bodies) and the @vocab-expanded
// IRI form.
//
static bool isWellKnownGeoName(CorNode* nodeP)
{
  return (ldTermClass[ldTermId(nodeP)] & LD_TC_WELL_KNOWN_GEO) != 0;   // short or full IRI: ldTermId resolves both
}



// -----------------------------------------------------------------------------
//
// isSubAttrOnlyName - match core terms that are structural sub-attributes only
//
// `observedAt` (§ 5.2.4 TemporalProperty) and `unitCode` (§ 5.2.6) are defined
// by the core context exclusively as sub-attributes of an Attribute — they have
// no meaning as a top-level Attribute name. Core-context terms are not expanded,
// so they reach the validator in their short form.
//
static bool isSubAttrOnlyName(CorNode* nodeP)
{
  return (ldTermClass[ldTermId(nodeP)] & LD_TC_SUBATTR_ONLY) != 0;
}



// -----------------------------------------------------------------------------
//
// valueKeyForType - return the expected value key for an attribute type
//
static const char* valueKeyForType(LdAttrType attrType)
{
  switch (attrType)
  {
  case LdAttrProperty:         return LD_VOCAB_HAS_VALUE;
  case LdAttrRelationship:     return LD_VOCAB_HAS_OBJECT;
  case LdAttrGeoProperty:      return LD_VOCAB_HAS_VALUE;
  case LdAttrLanguageProperty: return LD_VOCAB_HAS_LANGUAGE_MAP;
  case LdAttrVocabProperty:    return LD_VOCAB_HAS_VOCAB;
  case LdAttrListProperty:     return LD_VOCAB_HAS_VALUE_LIST;
  case LdAttrListRelationship: return LD_VOCAB_HAS_OBJECT_LIST;
  case LdAttrJsonProperty:     return LD_VOCAB_HAS_JSON;
  case LdAttrTemporalProperty: return "dateTimeValue";          // or dateValue, timeValue - the key is the value's type
  default:                     return NULL;
  }
}



// -----------------------------------------------------------------------------
//
// checkDateTimeMember - observedAt and expiresAt: a DateTime (§ 5.2.2.4), or the NGSI-LD Null that removes the member
//
// The NGSI-LD Null is for the fragments of a merge or an update only (§ 5.4.1); its removal is applied downstream.
//
static bool checkDateTimeMember(CorNode* attrP, CorNode* memberP, bool nullAllowed)
{
  const char* title = (ldTermId(memberP) == CorTermExpiresAt) ? "Invalid expiresAt" : "Invalid observedAt";

  if (memberP->type != CorString)
  {
    ldError(400, LD_ERROR_BAD_REQUEST_DATA, title, "Attribute '%s': '%s' must be a string", attrP->name, memberP->name);
    return false;
  }

  if ((nullAllowed == true) && (strcmp(memberP->value.s, LD_VOCAB_NGSILD_NULL) == 0))
    return true;

  if (ldCheckDateTime(memberP->value.s, NULL) == false)
  {
    ldError(400, LD_ERROR_BAD_REQUEST_DATA, title, "Attribute '%s': '%s' is not a valid ISO 8601 DateTime: '%s'", attrP->name, memberP->name, memberP->value.s);
    return false;
  }

  return true;
}



// -----------------------------------------------------------------------------
//
// checkPartialSubAttrs - validate structural sub-attributes on a type-less fragment
//
// A partial update (Merge Entity / Partial Attribute Update) may carry a fragment
// with no detectable attribute type — e.g. `{"observedAt": "..."}` that touches
// only a structural sub-attribute of an existing instance. The main value/sub-
// field validation (Step 5) is skipped for such a fragment because no attribute
// type is known, so the structural core terms that have a FIXED shape regardless
// of the attribute type must still be validated here. Otherwise an invalid value
// (e.g. a non-DateTime observedAt) grafts unchecked onto the stored instance and
// is silently coerced (a bad observedAt became 1970-01-01T00:00:00Z).
//   § 5.2.4 observedAt and expiresAt are DateTimes · § 5.2.6.4.3 unitCode is a string ·
//   datasetId is a URI string.
//
static bool checkPartialSubAttrs(CorNode* attrP, bool nullAllowed)
{
  CorNode* observedAtP = corTreeLookup(attrP, LD_VOCAB_OBSERVED_AT);
  CorNode* expiresAtP  = corTreeLookup(attrP, LD_VOCAB_EXPIRES_AT);
  CorNode* unitCodeP   = corTreeLookup(attrP, LD_VOCAB_UNIT_CODE);
  CorNode* datasetIdP  = corTreeLookup(attrP, LD_VOCAB_DATASET_ID);

  if ((observedAtP != NULL) && (checkDateTimeMember(attrP, observedAtP, nullAllowed) == false))
    return false;

  if ((expiresAtP != NULL) && (checkDateTimeMember(attrP, expiresAtP, nullAllowed) == false))
    return false;

  if ((unitCodeP != NULL) && (unitCodeP->type != CorString))
  {
    ldError(400, LD_ERROR_BAD_REQUEST_DATA, "Invalid unitCode", "Attribute '%s': 'unitCode' must be a string", attrP->name);
    return false;
  }

  if (datasetIdP != NULL)
  {
    if (datasetIdP->type != CorString)
    {
      ldError(400, LD_ERROR_BAD_REQUEST_DATA, "Invalid datasetId", "Attribute '%s': 'datasetId' must be a URI string", attrP->name);
      return false;
    }
    if (strcmp(datasetIdP->value.s, LD_VOCAB_NGSILD_NULL) == 0)
    {
      ldError(400, LD_ERROR_BAD_REQUEST_DATA, "Invalid datasetId",
              "Attribute '%s': a 'datasetId' cannot be set to the NGSI-LD Null 'urn:ngsi-ld:null' — it identifies an Attribute instance and cannot be deleted this way (§ 8.4.2)", attrP->name);
      return false;
    }
    URI_CHECK(datasetIdP->value.s);
  }

  return true;
}



// -----------------------------------------------------------------------------
//
// isValueKey - check if a name is one of the NGSI-LD value keys
//
static bool isValueKey(CorNode* nodeP)
{
  return (ldTermClass[ldTermId(nodeP)] & LD_TC_VALUE_KEY) != 0;
}



// -----------------------------------------------------------------------------
//
// stringOrStrings - String or String[]
//
static bool stringOrStrings(CorNode* nodeP)
{
  if (nodeP->type == CorString)
    return true;

  if (nodeP->type != CorArray)
    return false;

  for (CorNode* itemP = nodeP->value.head; itemP != NULL; itemP = itemP->next)
  {
    if (itemP->type != CorString)
      return false;
  }

  return true;
}



// -----------------------------------------------------------------------------
//
// nullInside - the first member, at any depth of a value, that is the NGSI-LD Null (NULL: there is none)
//
// What a JSON-LD value object holds is opaque: a JSON literal's null is data.
//
static CorNode* nullInside(CorNode* containerP)
{
  if ((containerP->type == CorObject) && (corLdValueObjectIs(containerP) == true))
    return NULL;

  for (CorNode* childP = containerP->value.head; childP != NULL; childP = childP->next)
  {
    if ((childP->type == CorObject) || (childP->type == CorArray))
    {
      CorNode* foundP = nullInside(childP);

      if (foundP != NULL)
        return foundP;
    }
    else if ((containerP->type == CorObject) && (childP->type == CorString) && (strcmp(childP->value.s, LD_VOCAB_NGSILD_NULL) == 0))
      return childP;
  }

  return NULL;
}



// -----------------------------------------------------------------------------
//
// checkLanguageMap - validate a languageMap value (object with string values)
//
static bool checkLanguageMap(CorNode* lmP)
{
  if (lmP->type != CorObject)
  {
    ldError(400, LD_ERROR_BAD_REQUEST_DATA, "Invalid LanguageProperty", "'languageMap' must be a JSON object");
    return false;
  }

  for (CorNode* childP = lmP->value.head; childP != NULL; childP = childP->next)
  {
    // § 5.2.6.4.6 — a languageMap key shall be an RFC 5646 language tag, or @none
    // (the JSON-LD default when no more specific language matches; it is also what
    // the NGSI-LD Null encoding {"@none": "urn:ngsi-ld:null"} uses).
    //
    // The key arrives EXPANDED (the broker's internal encoding of a language tag -
    // see ldLanguageKey.h): every check below, and every error, is about the TAG.
    //
    const char* tag = (childP->name != NULL) ? ldLanguageTag(childP->name, corNgsild.contextP, &corRest.kalloc) : NULL;

    if ((tag == NULL) || (tag[0] == 0))
    {
      ldError(400, LD_ERROR_BAD_REQUEST_DATA, "Invalid LanguageProperty", "'languageMap' has an empty language key");
      return false;
    }

    if ((strcmp(tag, "@none") != 0) && (!corLanguageTagWellFormed(tag)))
    {
      ldError(400, LD_ERROR_BAD_REQUEST_DATA, "Invalid LanguageProperty",
              "'languageMap' key is not an RFC 5646 language tag: '%s'", tag);
      return false;
    }

    if (childP->type != CorString && childP->type != CorArray)
    {
      ldError(400, LD_ERROR_BAD_REQUEST_DATA, "Invalid LanguageProperty", "languageMap values must be strings or arrays of strings (key '%s')", tag);
      return false;
    }

    // A scalar value must be a non-empty string.
    if (childP->type == CorString && childP->value.s[0] == 0)
    {
      ldError(400, LD_ERROR_BAD_REQUEST_DATA, "Invalid LanguageProperty", "languageMap value for '%s' is an empty string", tag);
      return false;
    }

    // An array value must be non-empty and hold only non-empty strings.
    if (childP->type == CorArray)
    {
      if (childP->value.head == NULL)
      {
        ldError(400, LD_ERROR_BAD_REQUEST_DATA, "Invalid LanguageProperty", "languageMap value for '%s' is an empty array", tag);
        return false;
      }
      for (CorNode* elemP = childP->value.head; elemP != NULL; elemP = elemP->next)
      {
        if (elemP->type != CorString || elemP->value.s[0] == 0)
        {
          ldError(400, LD_ERROR_BAD_REQUEST_DATA, "Invalid LanguageProperty", "languageMap value for '%s' must be a non-empty string", tag);
          return false;
        }
      }
    }

    // § 5.2.6.4.6 - an array of ONE string is a string: reduced at the input boundary (corLdExpandEntityTree)
  }

  return true;
}



// -----------------------------------------------------------------------------
//
// checkObjectList - validate an objectList (array of URIs - its {"object": <URI>} items already reduced, ldListInputReduce)
//
static bool checkObjectList(CorNode* listP)
{
  if (listP->type != CorArray)
  {
    ldError(400, LD_ERROR_BAD_REQUEST_DATA, "Invalid ListRelationship", "'objectList' must be a JSON array");
    return false;
  }

  for (CorNode* itemP = listP->value.head; itemP != NULL; itemP = itemP->next)
  {
    if (itemP->type != CorString)
    {
      ldError(400, LD_ERROR_BAD_REQUEST_DATA, "Invalid ListRelationship", "'objectList' items must be URIs or {\"object\": <URI>}");
      return false;
    }
    URI_CHECK(itemP->value.s);
  }

  return true;
}



// -----------------------------------------------------------------------------
//
// datasetIdHash, datasetIdCompare - for the hash table of the datasetIds of one Attribute (its items: the strings)
//
static unsigned int datasetIdHash(const char* id)
{
  uint32_t h = 2166136261u;                                // FNV-1a

  for (const unsigned char* p = (const unsigned char*) id; *p != 0; p++)
    h = (h ^ *p) * 16777619u;

  return h;
}

static int datasetIdCompare(const char* id, void* itemP)
{
  return strcmp(id, (const char*) itemP);
}



// -----------------------------------------------------------------------------
//
// ldCheckAttributeInstances -
//
bool ldCheckAttributeInstances(CorNode* arrayP, LdOp op, LdAttrType attrTypeFromDb, CorAlloc* faP)
{
  if (arrayP->value.head == NULL)
  {
    ldError(400, LD_ERROR_BAD_REQUEST_DATA, "Invalid Multi-Attribute", "Multi-attribute '%s' must not be an empty array", arrayP->name);
    return false;
  }

  for (CorNode* instP = arrayP->value.head; instP != NULL; instP = instP->next)
  {
    if (instP->type != CorObject)
    {
      ldError(400, LD_ERROR_BAD_REQUEST_DATA, "Invalid Multi-Attribute", "Multi-attribute '%s': each instance must be a JSON object", arrayP->name);
      return false;
    }
  }

  // § 5.2.6.4.3 / § 8.5 — a single submitted multi-instance attribute must
  // have at most ONE default instance (no datasetId) and UNIQUE datasetIds.
  // (The § 8.5.3 tiebreaker is for conflicting instances assembled from
  // multiple Context Sources, not a single local write — so a conflicting
  // single payload is rejected, not resolved.)
  //
  // A few instances are compared with each other; many, by a hash table: there can be as many as a request has room for.
  //
  int instances = 0;
  for (CorNode* instP = arrayP->value.head; instP != NULL; instP = instP->next)
    ++instances;

  CorHashTable* datasetIds   = (instances > 16) ? corHashTableCreate(faP, datasetIdHash, datasetIdCompare, instances) : NULL;
  bool          defaultFound = false;

  for (CorNode* instP = arrayP->value.head; instP != NULL; instP = instP->next)
  {
    CorNode* dsP = corTreeLookup(instP, "datasetId");

    if (dsP == NULL)
    {
      if (defaultFound == true)
      {
        ldError(400, LD_ERROR_BAD_REQUEST_DATA, "Invalid Multi-Attribute", "Attribute '%s': more than one instance without a datasetId", arrayP->name);
        return false;
      }
      defaultFound = true;
    }
    else if (dsP->type == CorString)
    {
      // Duplicate datasetId among earlier instances of the same attribute?
      // (full datasetId URI validation is done by ldCheckAttribute below)
      if (datasetIds != NULL)
      {
        if (corHashItemLookup(datasetIds, dsP->value.s) != NULL)
        {
          ldError(400, LD_ERROR_BAD_REQUEST_DATA, "Invalid Multi-Attribute", "Attribute '%s': duplicate datasetId '%s'", arrayP->name, dsP->value.s);
          return false;
        }

        if (corHashItemAdd(datasetIds, dsP->value.s, dsP->value.s) == 0)
          continue;

        ldError(500, LD_ERROR_INTERNAL_ERROR, "Out of memory", "for the datasetIds of Attribute '%s'", arrayP->name);
        return false;
      }

      for (CorNode* otherP = arrayP->value.head; otherP != instP; otherP = otherP->next)
      {
        CorNode* otherDsP = corTreeLookup(otherP, "datasetId");
        if ((otherDsP != NULL) && (otherDsP->type == CorString) && (strcmp(otherDsP->value.s, dsP->value.s) == 0))
        {
          ldError(400, LD_ERROR_BAD_REQUEST_DATA, "Invalid Multi-Attribute", "Attribute '%s': duplicate datasetId '%s'", arrayP->name, dsP->value.s);
          return false;
        }
      }
    }
  }

  for (CorNode* instP = arrayP->value.head; instP != NULL; instP = instP->next)
  {
    ldNodeRename(instP, arrayP->name);
    if (ldCheckAttribute(instP, op, attrTypeFromDb, faP) == false)
      return false;
  }

  return true;
}



// -----------------------------------------------------------------------------
//
// checkSubAttribute - a member of an Attribute that is none of its own (ldAttrMember.h)
//
static bool checkSubAttribute(CorNode* attrP, CorNode* subP, LdOp op, bool nullAllowed, CorAlloc* faP)
{
  //
  // id cannot name a sub-attribute: the core @context maps it to the JSON-LD keyword @id - expanded, the
  // "sub-attribute" would be the node's identifier, not a Property of it. A term of the request's @context
  // aliasing @id arrives here as "@id".
  //
  if ((ldTermId(subP) == CorTermId) || (strcmp(subP->name, "@id") == 0))
  {
    ldError(400, LD_ERROR_BAD_REQUEST_DATA, "Invalid Attribute Member",
            "Attribute '%s' has a member '%s' - id is the Entity's identifier (JSON-LD @id), it cannot name a sub-attribute", attrP->name, subP->name);
    return false;
  }

  // § 5.2.2.3: no name starts with '@' - so no JSON-LD keyword (@value, @graph, ...) names one
  if (subP->name[0] == '@')
  {
    ldError(400, LD_ERROR_BAD_REQUEST_DATA, "Invalid Attribute Member",
            "Attribute '%s': the JSON-LD keyword '%s' cannot be the name of a sub-attribute", attrP->name, subP->name);
    return false;
  }

  if (subP->type == CorObject)
    return ldCheckAttribute(subP, op, LdAttrNone, faP);

  if (subP->type == CorArray)
    return ldCheckAttributeInstances(subP, op, LdAttrNone, faP);

  // The NGSI-LD Null as the whole sub-attribute deletes it (§ 5.4.1, concise) - where there is something to delete
  if ((nullAllowed == false) && (subP->type == CorString) && (strcmp(subP->value.s, LD_VOCAB_NGSILD_NULL) == 0))
  {
    ldError(400, LD_ERROR_BAD_REQUEST_DATA, "Invalid Value", "'urn:ngsi-ld:null' is not allowed as the value of attribute '%s'", subP->name);
    return false;
  }

  return true;
}



// -----------------------------------------------------------------------------
//
// ldCheckAttribute -
//
bool ldCheckAttribute(CorNode* attrP, LdOp op, LdAttrType attrTypeFromDb, CorAlloc* faP)
{
  if (attrP == NULL)
  {
    ldError(400, LD_ERROR_BAD_REQUEST_DATA, "Invalid Attribute", "Attribute is NULL");
    return false;
  }

  // If it's not an object, it's simplified format - nothing more to validate
  if (attrP->type != CorObject)
    return true;

  // A Service Description stored in the entity (ldServiceDescription.h) - its own members, no value
  if (ldServiceDescriptionIs(attrP))
    return ldServiceDescriptionCheck(attrP);

  // Step 1: Detect attribute type
  LdAttrType attrType = ldAttrTypeDetect(attrP);

  COR_LIB_T(LdTCheckAttr, "Checking attribute '%s', detected type: %s", attrP->name, ldAttrTypeToString(attrType));

  // § 5.2.6.4.1 — `location`, `observationSpace`, `operationSpace` are well-known
  // GeoProperty names; an attribute carrying one of these names cannot be
  // declared as anything else. Skip when type is unknown (partial update).
  if (attrType != LdAttrNone && attrType != LdAttrGeoProperty && isWellKnownGeoName(attrP))
  {
    ldError(400, LD_ERROR_BAD_REQUEST_DATA, "Invalid Attribute",
            "Attribute '%s' is reserved by spec § 5.2.6.4.1 and must be of type GeoProperty (got %s)",
            attrP->name, ldAttrTypeToString(attrType));
    return false;
  }

  // `observedAt` / `unitCode` are core structural sub-attributes (§ 5.2.4 /
  // § 5.2.6.4.3) — they have no meaning as a top-level Attribute name.
  if (isSubAttrOnlyName(attrP))
  {
    ldError(400, LD_ERROR_BAD_REQUEST_DATA, "Reserved Attribute Name",
            "'%s' is a structural sub-attribute and cannot be used as an Attribute name",
            attrP->name);
    return false;
  }

  // Step 2: Check for attribute type change
  if (attrTypeFromDb != LdAttrNone && attrType != LdAttrNone && attrType != attrTypeFromDb)
  {
    ldError(400, LD_ERROR_BAD_REQUEST_DATA, "Attribute Type Change", "Cannot change attribute '%s' type from %s to %s", attrP->name, ldAttrTypeToString(attrTypeFromDb), ldAttrTypeToString(attrType));
    return false;
  }

  // urn:ngsi-ld:null on an attribute value or sub-attribute is the delete marker,
  // permitted in the merge/update flows (§ 5.4.1). Computed here so the type-less
  // partial-fragment path honours it too (a bare {observedAt: "urn:ngsi-ld:null"}
  // removes observedAt), and reused for the value-marker check further down.
  const bool nullAllowed = (op == LdOpMergeEntity) || (op == LdOpBatchMerge) ||
                           (op == LdOpUpdateEntity) || (op == LdOpUpdateAttrs);

  //
  // A merge (§ 8.4.3) merges "up to an arbitrary depth": its fragment carries what changes, and an
  // attribute's value only when the value changes - {"type": "Property", "unitCode": "urn:ngsi-ld:null"}
  // touches unitCode alone. Whether the attribute ends up WITH a value is the merge's to know, not the
  // fragment's: ldEntityMerge refuses a new attribute or instance without one.
  //
  const bool mergeOp = (op == LdOpMergeEntity) || (op == LdOpBatchMerge);

  // If no type detected (might be a partial update), the type-specific value
  // checks below don't apply — but a structural sub-attribute carried by the
  // fragment (observedAt / unitCode / datasetId) still has a fixed shape and
  // must be validated, or an invalid value grafts unchecked onto the stored
  // instance.
  if (attrType == LdAttrNone)
  {
    if (checkPartialSubAttrs(attrP, nullAllowed) == false)
      return false;

    for (CorNode* childP = attrP->value.head; childP != NULL; childP = childP->next)
    {
      if ((ldAttrMemberOf(childP) == 0) && (checkSubAttribute(attrP, childP, op, nullAllowed, faP) == false))
        return false;
    }

    return true;
  }

  // Step 3: Check required value field and validate it
  const char*  expectedKey    = valueKeyForType(attrType);
  CorNode*     valueNodeP     = NULL;
  CorNode*     wrongValueKeyP = NULL;
  int          valueKeyCount  = 0;

  for (CorNode* childP = attrP->value.head; childP != NULL; childP = childP->next)
  {
    // JSON null not allowed inside attributes (except JsonProperty's "json" value is opaque)
    if (childP->type == CorNull && attrType != LdAttrJsonProperty)
    {
      ldError(400, LD_ERROR_BAD_REQUEST_DATA, "Invalid Value", "JSON null is not allowed in NGSI-LD (attribute '%s', field '%s')", attrP->name, childP->name);
      return false;
    }

    if (isValueKey(childP) == true)
    {
      ++valueKeyCount;
      if ((strcmp(childP->name, expectedKey) == 0) || ((attrType == LdAttrTemporalProperty) && (ldTemporalForm(childP) != LdTemporalNone)))
        valueNodeP = childP;
      else if (wrongValueKeyP == NULL)
        wrongValueKeyP = childP;  // a value-key of the wrong kind for this type (e.g. "value" on a Relationship)
    }
  }

  if (valueKeyCount > 1)
  {
    ldError(400, LD_ERROR_BAD_REQUEST_DATA, "Conflicting Value Keys", "Attribute '%s' has %d value keys (only one allowed)", attrP->name, valueKeyCount);
    return false;
  }

  if (valueNodeP == NULL)
  {
    if (wrongValueKeyP != NULL)
      // The user gave a value-key that belongs to a different attribute type — e.g. "value" on a
      // Relationship, whose value (its target) goes in "object". Name both so the fix is obvious.
      ldError(400, LD_ERROR_BAD_REQUEST_DATA, "Wrong Value Field",
              "Attribute '%s' of type %s carries its value in '%s', not '%s'",
              attrP->name, ldAttrTypeToString(attrType), expectedKey, wrongValueKeyP->name);
    else if (mergeOp)
      goto subFields;                     // the value is not touched - the sub-attributes still are checked
    else
      ldError(400, LD_ERROR_BAD_REQUEST_DATA, "Missing Value",
              "Attribute '%s' of type %s must have '%s'",
              attrP->name, ldAttrTypeToString(attrType), expectedKey);
    return false;
  }

  // urn:ngsi-ld:null on an attribute value is the delete marker (§ 5.4.1,
  // § 8.4.3, § 10.2.3.4). Permitted for Merge Entity, Batch Merge, and
  // Update Entity / Update Attributes (the spec allows instance-level
  // deletion via null in those flows). Rejected for other ops (Create,
  // Append, Replace) where null markers have no defined meaning.
  //
  // When the marker is permitted, short-circuit the rest of the value
  // validation — the type-specific checks below (ldCheckGeo for
  // GeoProperty, checkLanguageMap, etc.) would reject the bare string
  // as the wrong shape (ETSI 011_07_03 / 012_05_03 / 056_03_03 etc.).
  // nullAllowed is computed above (before the type-less partial-fragment path).

  // A scalar value/object/vocab carrying the sentinel. A JsonProperty's `json`
  // is opaque (value-opaqueness) — there the sentinel is literal data, never a
  // marker — so it is deliberately excluded.
  if (valueNodeP->type == CorString && strcmp(valueNodeP->value.s, "urn:ngsi-ld:null") == 0)
  {
    if (!nullAllowed && (attrType == LdAttrProperty || attrType == LdAttrRelationship || attrType == LdAttrVocabProperty ||
                         attrType == LdAttrListProperty || attrType == LdAttrListRelationship || attrType == LdAttrTemporalProperty))
    {
      ldError(400, LD_ERROR_BAD_REQUEST_DATA, "Invalid Value", "'urn:ngsi-ld:null' is not allowed as the value of attribute '%s'", attrP->name);
      return false;
    }
    if (nullAllowed)
      return true;  // skip type-specific shape checks for the marker
  }
  // A LanguageProperty carries the sentinel INSIDE the map, as
  // {"@none": "urn:ngsi-ld:null"} (§ 5.2.6.4.6), so the scalar test above never
  // sees it — the value node is an object. § 8.2.3 puts it under the same rule:
  // using that form as the right-hand side of languageMap is BadRequestData
  // except in the fragments of update/merge, and in notifications and the
  // temporal evolution. Without this a Create stored the delete marker as if it
  // were data: {"languageMap": {"@none": "urn:ngsi-ld:null"}} came back from a
  // subsequent GET verbatim.
  else if ((attrType == LdAttrLanguageProperty) && (valueNodeP->type == CorObject))
  {
    CorNode* noneP = corTreeLookup(valueNodeP, "@none");

    if ((noneP != NULL) && (noneP->type == CorString) && (strcmp(noneP->value.s, "urn:ngsi-ld:null") == 0))
    {
      if (!nullAllowed)
      {
        ldError(400, LD_ERROR_BAD_REQUEST_DATA, "Invalid Value",
                "'urn:ngsi-ld:null' is not allowed as the languageMap of attribute '%s'", attrP->name);
        return false;
      }

      return true;  // the delete marker — skip the type-specific shape checks
    }
  }
  // Inside a List value the sentinel can only be erroneous input: a single list
  // element is not a delete position (the merge/update flows delete a whole
  // attribute via a top-level sentinel). § 8.2.3: an NGSI-LD Null encountered
  // anywhere it has no delete meaning is BadRequestData.
  else if ((attrType == LdAttrListProperty || attrType == LdAttrListRelationship) && valueNodeP->type == CorArray)
  {
    for (CorNode* elemP = valueNodeP->value.head; elemP != NULL; elemP = elemP->next)
    {
      if (elemP->type == CorString && strcmp(elemP->value.s, "urn:ngsi-ld:null") == 0)
      {
        ldError(400, LD_ERROR_BAD_REQUEST_DATA, "Invalid Value", "'urn:ngsi-ld:null' is not allowed as a list element of attribute '%s'", attrP->name);
        return false;
      }
    }
  }

  // Step 4: Type-specific value validation
  switch (attrType)
  {
  case LdAttrRelationship:
    // 'object' is a URI string or, per spec clause 5 (String or String[]), an array of URI strings.
    if (valueNodeP->type == CorString)
      URI_CHECK(valueNodeP->value.s);
    else if (valueNodeP->type == CorArray)
    {
      for (CorNode* itemP = valueNodeP->value.head; itemP != NULL; itemP = itemP->next)
      {
        if (itemP->type != CorString)
        {
          ldError(400, LD_ERROR_BAD_REQUEST_DATA, "Invalid Relationship", "Relationship '%s': 'object' array items must be URI strings", attrP->name);
          return false;
        }
        URI_CHECK(itemP->value.s);
      }
    }
    else
    {
      ldError(400, LD_ERROR_BAD_REQUEST_DATA, "Invalid Relationship", "Relationship '%s': 'object' must be a URI string or an array of URI strings", attrP->name);
      return false;
    }
    break;

  case LdAttrGeoProperty:
    //
    // A merge descends into the value too: {"coordinates": [...]} with no "type" is a fragment of the
    // stored geometry, not a geometry. The merged one is checked where it is stored (DB_INVALID_GEOMETRY).
    //
    if (mergeOp && (valueNodeP->type == CorObject) && (corTreeLookup(valueNodeP, "type") == NULL))
      break;
    if (ldCheckGeo(valueNodeP) == false)
      return false;
    break;

  case LdAttrLanguageProperty:
    if (checkLanguageMap(valueNodeP) == false)
      return false;
    break;

  case LdAttrVocabProperty:
    if (stringOrStrings(valueNodeP) == false)
    {
      ldError(400, LD_ERROR_BAD_REQUEST_DATA, "Invalid VocabProperty", "VocabProperty '%s': 'vocab' must be a string or array of strings", attrP->name);
      return false;
    }

    // An array of one is its string: reduced at the input boundary (corLdExpandEntityTree)
    break;

  case LdAttrListProperty:
    if (valueNodeP->type != CorArray)
    {
      ldError(400, LD_ERROR_BAD_REQUEST_DATA, "Invalid ListProperty", "ListProperty '%s': 'valueList' must be an array", attrP->name);
      return false;
    }
    break;

  case LdAttrListRelationship:
    if (checkObjectList(valueNodeP) == false)
      return false;
    break;

  case LdAttrTemporalProperty:
    {
      LdTemporalForm form = ldTemporalForm(valueNodeP);
      int64_t        ns;

      if ((valueNodeP->type != CorString) || (ldTemporalValueParse(form, valueNodeP->value.s, &ns) == false))
      {
        static const char* expectV[] = { NULL, "a DateTime (YYYY-MM-DDThh:mm:ss[.f][Z|+-hh:mm])", "a Date (YYYY-MM-DD)", "a Time (hh:mm:ss[.f][Z|+-hh:mm])" };

        ldError(400, LD_ERROR_BAD_REQUEST_DATA, "Invalid TemporalProperty", "TemporalProperty '%s': '%s' must be %s",
                attrP->name, valueNodeP->name, expectV[form]);
        return false;
      }
    }
    break;

  case LdAttrProperty:
    //
    // § 8.2.3: the NGSI-LD Null as the value of a member inside the JSON object that is the value - a merge only,
    // where it removes that member (§ 8.4.3)
    //
    if ((mergeOp == false) && ((valueNodeP->type == CorObject) || (valueNodeP->type == CorArray)))
    {
      CorNode* nullP = nullInside(valueNodeP);

      if (nullP != NULL)
      {
        ldError(400, LD_ERROR_BAD_REQUEST_DATA, "Invalid Value", "'urn:ngsi-ld:null' is not allowed inside the value of attribute '%s' (member '%s')", attrP->name, nullP->name);
        return false;
      }
    }

    // A Property value may be a JSON-LD typed value { "@type":…, "@value":… }.
    // corJsonld owns its structural rules; NGSI-LD owns the datatype semantics
    // (e.g. @type:DateTime ⇒ @value must be a valid ISO 8601 DateTime).
    if ((valueNodeP->type == CorObject) && corLdValueObjectIs(valueNodeP))
    {
      char* detail = NULL;
      if (corLdValueObjectCheck(valueNodeP, &detail) == false)
      {
        ldError(400, LD_ERROR_BAD_REQUEST_DATA, "Invalid Value Object", "Attribute '%s': %s", attrP->name, detail);
        return false;
      }

      // Validate @value against its @type with the SHARED typed-value checker
      // (DateTime + every xsd datatype), so a value-object is validated the same
      // here as in the JSON-LD expansion / free-property path — not DateTime
      // only. NGSI-LD `DateTime` maps onto xsd:dateTime (the checker keys off
      // xsd local names); attrContext=true phrases the error as an attribute one.
      CorNode* atTypeP = corTreeLookup(valueNodeP, "@type");
      CorNode* atValueP = corTreeLookup(valueNodeP, "@value");
      if ((atTypeP != NULL) && (atTypeP->type == CorString) && (atValueP != NULL))
      {
        const char* dt = atTypeP->value.s;
        if ((strcmp(dt, "DateTime") == 0) || (strcmp(dt, "https://uri.etsi.org/ngsi-ld/DateTime") == 0))
          dt = "xsd:dateTime";
        if (ldTypedValueCheck(attrP->name, dt, atValueP, /*attrContext*/true) == false)
          return false;
      }
    }
    break;

  default:
    break;
  }

  //
  // Step 5: Check sub-fields - the Attribute's own members (ldAttrMember.h: one bit each,
  // allowed / dropped / forbidden by what a client may send for this type), and the
  // sub-attributes (everything that is not a member).
  //
  subFields:
  ;
  uint32_t seen = 0;
  uint32_t keep = ldAttrKeep[LdSourceEntityRequest][attrType];
  uint32_t drop = ldAttrDrop[LdSourceEntityRequest][attrType];
  CorNode* nextP;

  for (CorNode* childP = attrP->value.head; childP != NULL; childP = nextP)
  {
    nextP = childP->next;

    uint32_t member = ldAttrMemberOf(childP);

    if (member != 0)
    {
      if ((seen & member) != 0)
      {
        ldError(400, LD_ERROR_BAD_REQUEST_DATA, "Duplicate Attribute Member", "Attribute '%s' has the member '%s' twice", attrP->name, childP->name);
        return false;
      }
      seen |= member;

      if ((member & keep) == 0)
      {
        if ((member & drop) != 0)
        {
          corTreeChildRemove(attrP, childP);   // broker-generated - the client's copy is ignored
          continue;
        }

        ldError(400, LD_ERROR_BAD_REQUEST_DATA, "Invalid Attribute Member", "Attribute '%s' of type %s has a forbidden NGSI-LD term: '%s'", attrP->name, ldAttrTypeToString(attrType), childP->name);
        return false;
      }

      CorTerm term = ldTermId(childP);

      if ((term == CorTermObservedAt) || (term == CorTermExpiresAt))
      {
        if (checkDateTimeMember(attrP, childP, nullAllowed) == false)
          return false;
      }
      else if (term == CorTermUnitCode)
      {
        if (childP->type != CorString)
        {
          ldError(400, LD_ERROR_BAD_REQUEST_DATA, "Invalid unitCode", "Attribute '%s': 'unitCode' must be a string", attrP->name);
          return false;
        }
      }
      else if (term == CorTermDatasetId)
      {
        if (childP->type != CorString)
        {
          ldError(400, LD_ERROR_BAD_REQUEST_DATA, "Invalid datasetId", "Attribute '%s': 'datasetId' must be a URI string", attrP->name);
          return false;
        }
        if (strcmp(childP->value.s, LD_VOCAB_NGSILD_NULL) == 0)
        {
          ldError(400, LD_ERROR_BAD_REQUEST_DATA, "Invalid datasetId",
                  "Attribute '%s': a 'datasetId' cannot be set to the NGSI-LD Null 'urn:ngsi-ld:null' — it identifies an Attribute instance and cannot be deleted this way (§ 8.4.2)", attrP->name);
          return false;
        }
        URI_CHECK(childP->value.s);
      }
      else if (term == CorTermObjectType)
      {
        if (stringOrStrings(childP) == false)
        {
          ldError(400, LD_ERROR_BAD_REQUEST_DATA, "Invalid objectType", "Attribute '%s': 'objectType' must be a string or an array of strings", attrP->name);
          return false;
        }
      }
      else if (term == CorTermValueType)
      {
        if (childP->type != CorString)
        {
          ldError(400, LD_ERROR_BAD_REQUEST_DATA, "Invalid valueType", "Attribute '%s': 'valueType' must be a string", attrP->name);
          return false;
        }

        // § 5.2.6.4.6: a LanguageProperty's valueType "shall be equal to langString" - expanded by now (valueType
        // is @type:@vocab, the core context maps langString to rdf's IRI); the short forms for a tree not expanded
        if (attrType == LdAttrLanguageProperty)
        {
          const char* vt = childP->value.s;

          if ((strcmp(vt, "http://www.w3.org/1999/02/22-rdf-syntax-ns#langString") != 0) &&
              (strcmp(vt, "rdf:langString") != 0) &&
              (strcmp(vt, "langString") != 0))
          {
            ldError(400, LD_ERROR_BAD_REQUEST_DATA, "Invalid valueType", "Attribute '%s': the 'valueType' of a LanguageProperty must be langString, not '%s'", attrP->name, vt);
            return false;
          }
        }
      }

      continue;  // Core term handled -- skip sub-attribute recursion
    }

    if (checkSubAttribute(attrP, childP, op, nullAllowed, faP) == false)
      return false;
  }

  COR_LIB_T(LdTCheckAttr, "Attribute '%s' valid (type: %s)", attrP->name, ldAttrTypeToString(attrType));
  return true;
}



// -----------------------------------------------------------------------------
//
// temporalInstanceCheck - one instance of an Attribute's history
//
static bool temporalInstanceCheck(CorNode* instP, char* attrName, CorAlloc* faP)
{
  if (instP->type != CorObject)
  {
    ldError(400, LD_ERROR_BAD_REQUEST_DATA, "Invalid Attribute Instance", "Attribute '%s': each instance must be a JSON object", attrName);
    return false;
  }

  ldAttrMembersStrip(instP, LdSourceTemporalRequest, LdAttrNone);       // instanceId & co: ignored here, an error in an entity
  ldNodeRename(instP, attrName);
  return ldCheckAttribute(instP, LdOpAppendAttrs, LdAttrNone, faP);
}



// -----------------------------------------------------------------------------
//
// ldCheckEntityTemporalAttrs -
//
bool ldCheckEntityTemporalAttrs(CorNode* bodyP, CorAlloc* faP)
{
  for (CorNode* attrP = bodyP->value.head; attrP != NULL; attrP = attrP->next)
  {
    if ((attrP->name == NULL) || (attrP->name[0] == '@'))
      continue;

    switch (ldTermId(attrP))
    {
    case CorTermId:
    case CorTermType:
    case CorTermScope:
    case CorTermCreatedAt:
    case CorTermModifiedAt:
    case CorTermDeletedAt:
    case CorTermExpiresAt:
      continue;
    default:
      break;
    }

    if (strcmp(attrP->name, "expiresAtHistory") == 0)
      continue;

    if (attrP->type == CorArray)
    {
      for (CorNode* instP = attrP->value.head; instP != NULL; instP = instP->next)
      {
        if (temporalInstanceCheck(instP, attrP->name, faP) == false)
          return false;
      }
    }
    else if (temporalInstanceCheck(attrP, attrP->name, faP) == false)
      return false;
  }

  return true;
}
