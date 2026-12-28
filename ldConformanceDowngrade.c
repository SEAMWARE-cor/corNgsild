//
// FILE            ldConformanceDowngrade.c
//
// AUTHOR          Ken Zangelin
//
// Copyright 2026 Seamware
// SPDX-License-Identifier: Apache-2.0
//
// § 9.5.3 backwards-compatibility transformations for outbound payloads.
//
#include <stdbool.h>                                     // bool
#include <string.h>                                      // strcmp, strchr

#include "corAlloc/CorAlloc.h"                           // CorAlloc
#include "corTree/CorNode.h"                             // CorNode, CorValueType
#include "corTree/corTreeBuilder.h"                      // corTreeString, corTreeChildAdd, corTreeChildRemove
#include "corTree/corTreeLookup.h"                       // corTreeLookup
#include "corTree/corTreeChildReplace.h"                 // corTreeChildReplace

#include "corNgsild/ldTermId.h"                           // ldTermId, CorTerm*
#include "corNgsild/ldAttrMember.h"                       // ldAttrMemberOf
#include "corNgsild/ldObjectList.h"                       // ldObjectListUnwrap
#include "corNgsild/ldConformanceDowngrade.h"             // Own interface



// -----------------------------------------------------------------------------
//
// versionPart - the digits at *strP as a number of 0..32767, and *strP past them. -1: no such number
//
static int versionPart(const char** strP)
{
  const char*  s = *strP;
  int          n = 0;

  while ((*s >= '0') && (*s <= '9') && (n <= 32767))
    n = n * 10 + (*s++ - '0');

  if ((s == *strP) || (n > 32767))
    return -1;

  *strP = s;
  return n;
}



// -----------------------------------------------------------------------------
//
// ldConformanceParse -
//
bool ldConformanceParse(const char* str, short* majorOut, short* minorOut)
{
  if (str == NULL)
    return false;

  int major = versionPart(&str);
  if ((major == -1) || (*str++ != '.'))
    return false;

  int minor = versionPart(&str);
  if ((minor == -1) || (*str != 0))
    return false;

  if (majorOut != NULL) *majorOut = (short) major;
  if (minorOut != NULL) *minorOut = (short) minor;
  return true;
}



// olderThan - true if (target.major, target.minor) < (cmpMajor, cmpMinor)
//
static bool olderThan(short targetMajor, short targetMinor, short cmpMajor, short cmpMinor)
{
  if (targetMajor < cmpMajor) return true;
  if (targetMajor > cmpMajor) return false;
  return targetMinor < cmpMinor;
}



// attrType - read "type" from an attribute / instance object
//
static const char* attrType(CorNode* attrP)
{
  CorNode* tP = corTreeLookup(attrP, "type");
  if (tP != NULL && tP->type == CorString)
    return tP->value.s;
  return NULL;
}



// reformatAttr - apply per-version "reformat as Property/Relationship" fallback
//
// LanguageProperty → Property: rename "languageMap" to "value"
// JsonProperty     → Property: rename "json" to "value"
// VocabProperty    → Property: rename "vocab" to "value"
// ListProperty     → Property: rename "valueList" to "value"
// ListRelationship → Relationship: rename "objectList" to "object" (single-string
//                    or array — keep as-is; the consumer treats it as Relationship)
//
static void reformatAttr(CorNode* attrP)
{
  if (attrP == NULL || attrP->type != CorObject)
    return;

  CorNode* typeP = corTreeLookup(attrP, "type");
  if (typeP == NULL || typeP->type != CorString)
    return;

  const char* t = typeP->value.s;
  const char* renameKey  = NULL;
  const char* renameDest = NULL;
  const char* newType    = NULL;

  if      (strcmp(t, "LanguageProperty") == 0) { renameKey = "languageMap"; renameDest = "value";  newType = "Property"; }
  else if (strcmp(t, "JsonProperty")     == 0) { renameKey = "json";        renameDest = "value";  newType = "Property"; }
  else if (strcmp(t, "VocabProperty")    == 0) { renameKey = "vocab";       renameDest = "value";  newType = "Property"; }
  else if (strcmp(t, "ListProperty")     == 0) { renameKey = "valueList";   renameDest = "value";  newType = "Property"; }
  else if (strcmp(t, "ListRelationship") == 0) { renameKey = "objectList";  renameDest = "object"; newType = "Relationship"; }
  else
    return;

  CorNode* srcP = corTreeLookup(attrP, renameKey);
  if (srcP != NULL)
  {
    ldNodeRename(srcP, (char*) renameDest);

    // A Relationship's object is URIs - the normalized ListRelationship's {"object": <URI>} items are not
    if (strcmp(t, "ListRelationship") == 0)
      ldObjectListUnwrap(srcP);
  }

  typeP->value.s = (char*) newType;
}



// stripField - remove a named child from a CorObject if present
//
static void stripField(CorNode* parentP, const char* name)
{
  if (parentP == NULL || parentP->type != CorObject || name == NULL) return;
  CorNode* p = corTreeLookup(parentP, name);
  if (p != NULL)
    corTreeChildRemove(parentP, p);
}



// downgradeAttrInstance - apply attr-level fallbacks to a single instance object
//
// (Both single-attr and multi-instance array elements share the same shape.)
//
static void downgradeAttrInstance(CorNode* instP, short tMajor, short tMinor)
{
  if (instP == NULL || instP->type != CorObject) return;

  // < 1.9: strip attr expiresAt, valueType
  if (olderThan(tMajor, tMinor, 1, 9))
  {
    stripField(instP, "expiresAt");
    stripField(instP, "valueType");
  }

  // < 1.8: strip objectType, reformat 1.8+ attribute kinds
  if (olderThan(tMajor, tMinor, 1, 8))
  {
    stripField(instP, "objectType");

    const char* t = attrType(instP);
    if (t != NULL && (strcmp(t, "JsonProperty") == 0 ||
                      strcmp(t, "VocabProperty") == 0 ||
                      strcmp(t, "ListProperty") == 0 ||
                      strcmp(t, "ListRelationship") == 0))
      reformatAttr(instP);
  }

  // < 1.4: reformat LanguageProperty
  if (olderThan(tMajor, tMinor, 1, 4))
  {
    const char* t = attrType(instP);
    if (t != NULL && strcmp(t, "LanguageProperty") == 0)
      reformatAttr(instP);
  }

  // < 1.3: strip attr-level datasetId, observedAt, unitCode
  if (olderThan(tMajor, tMinor, 1, 3))
  {
    stripField(instP, "datasetId");
    stripField(instP, "observedAt");
    stripField(instP, "unitCode");
  }

  //
  // The sub-attributes are Properties and Relationships like any other - of an attribute with a value: an object
  // without one is itself a value (simplified format)
  //
  if ((corTreeLookup(instP, "value") == NULL) && (corTreeLookup(instP, "object") == NULL) && (corTreeLookup(instP, "languageMap") == NULL))
    return;

  for (CorNode* nextP, *subP = instP->value.head; subP != NULL; subP = nextP)
  {
    nextP = subP->next;
    if ((subP->type == CorObject) && (ldAttrMemberOf(subP) == 0))
      downgradeAttrInstance(subP, tMajor, tMinor);
  }
}



// downgradeAttr - apply downgrade to an attribute (which may be a single
// instance or a multi-instance array); for < 1.3, collapse multi-instance
// arrays to a single instance object (lifted in place of the array — pre-1.3
// didn't have attribute arrays at all) - "with preference to the default instance", the one without datasetId.
//
static void downgradeAttr(CorNode* entityP, CorNode* attrP, short tMajor, short tMinor)
{
  if (attrP->type == CorArray)
  {
    // < 1.3: lift the default instance, else the first one, in place of the array. Before its datasetId is stripped
    if (olderThan(tMajor, tMinor, 1, 3))
    {
      CorNode* keptP = attrP->value.head;

      for (CorNode* instP = attrP->value.head; instP != NULL; instP = instP->next)
      {
        if ((instP->type == CorObject) && (corTreeLookup(instP, "datasetId") == NULL))
        {
          keptP = instP;
          break;
        }
      }

      if ((keptP != NULL) && (keptP->type == CorObject))
      {
        ldNodeRename(keptP, attrP->name);
        corTreeChildReplace(entityP, attrP, keptP);
        downgradeAttrInstance(keptP, tMajor, tMinor);
        return;
      }
    }

    for (CorNode* instP = attrP->value.head; instP != NULL; instP = instP->next)
      downgradeAttrInstance(instP, tMajor, tMinor);
  }
  else
  {
    downgradeAttrInstance(attrP, tMajor, tMinor);
  }
}



// downgradeEntity - apply entity-level + per-attr downgrades
//
static void downgradeEntity(CorNode* entityP, short tMajor, short tMinor)
{
  if (entityP == NULL || entityP->type != CorObject) return;

  // < 1.9: strip entity-level expiresAt
  if (olderThan(tMajor, tMinor, 1, 9))
    stripField(entityP, "expiresAt");

  // < 1.4: strip entity-level scope
  if (olderThan(tMajor, tMinor, 1, 4))
    stripField(entityP, "scope");

  // < 1.3: collapse multi-type to first element
  if (olderThan(tMajor, tMinor, 1, 3))
  {
    CorNode* typeP = corTreeLookup(entityP, "type");
    if (typeP != NULL && typeP->type == CorArray && typeP->value.head != NULL)
    {
      CorNode* firstP = typeP->value.head;
      if (firstP->type == CorString)
      {
        // Replace the array node with a string node holding firstP's value
        typeP->type    = CorString;
        typeP->value.s = firstP->value.s;
      }
    }
  }

  // Recurse into attrs. downgradeAttr may replace a child (multi-instance
  // → single object collapse on < 1.3); capture next pointer up front so
  // iteration is safe across replacement.
  CorNode* attrP = entityP->value.head;
  while (attrP != NULL)
  {
    CorNode* nextP = attrP->next;

    bool skip = (attrP->name == NULL || attrP->name[0] == '@')              ||
                (ldTermId(attrP) == CorTermId)                    ||
                (ldTermId(attrP) == CorTermType)                    ||
                (ldTermId(attrP) == CorTermScope)                    ||
                (ldTermId(attrP) == CorTermExpiresAt)                    ||
                (ldTermId(attrP) == CorTermCreatedAt)                    ||
                (ldTermId(attrP) == CorTermModifiedAt);
    if (!skip)
      downgradeAttr(entityP, attrP, tMajor, tMinor);

    attrP = nextP;
  }
}



// ldConformanceDowngrade -
//
void ldConformanceDowngrade(CorNode* treeP, short targetMajor, short targetMinor, CorAlloc* allocP)
{
  (void) allocP;  // reserved for future replacement allocations

  if (treeP == NULL) return;
  if (targetMajor == 0 && targetMinor == 0) return;  // unset → no-op

  if (treeP->type == CorArray)
  {
    for (CorNode* entP = treeP->value.head; entP != NULL; entP = entP->next)
      downgradeEntity(entP, targetMajor, targetMinor);
  }
  else if (treeP->type == CorObject)
  {
    downgradeEntity(treeP, targetMajor, targetMinor);
  }
}
