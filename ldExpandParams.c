//
// FILE            ldExpandParams.c
//
// AUTHOR          Ken Zangelin
//
// Copyright 2026 Seamware
// SPDX-License-Identifier: Apache-2.0
//
#include <stdbool.h>                                   // bool
#include <stddef.h>                                    // NULL
#include <string.h>                                    // strcmp

#include "corAlloc/CorAlloc.h"                         // CorAlloc, corAlloc
#include "corAlloc/corAllocStrdup.h"                   // corAllocStrdup
#include "corRest/CorRestState.h"                        // corRest
#include "corJsonld/corLdExpand.h"                       // corLdExpand
#include "corNgsild/CorNgsild.h"                         // corNgsild
#include "corNgsild/LdProj.h"                           // LdProjItem
#include "corNgsild/LdQ.h"                              // LdQNode

#include "corNgsild/ldQExpandValues.h"                 // ldQExpandValues
#include "corNgsild/ldGeopropertyAny.h"                 // ldGeopropertyAny
#include "corNgsild/ldExpandParams.h"                   // Own interface



// -----------------------------------------------------------------------------
//
// expandString - expand a single string field, return expanded or original
//
// Reserved entity-member names (id / type / scope / @context) are kept as-is:
// the broker stores them under those bare names (not the @id / @type IRIs the
// JSON-LD core context would map them to), so a downstream string compare
// against an attribute name in storage form must match the bare form.
//
// Other NGSI-LD core terms (createdAt / modifiedAt / observedAt / deletedAt /
// type names defined in the core context) don't need an entry here because
// corLdInit's coreContextRewriteToShort makes corLdExpand return the bare name
// for any core-context term. We only list the four where the core context
// maps to a JSON-LD keyword (`@id`, `@type`, ...) — the rewrite skips those
// to keep the @-keyword bypass paths happy, so the bare-name guarantee has
// to come from this string-compare instead.
//
static bool isReservedMember(const char* s)
{
  return (strcmp(s, "id")       == 0 ||
          strcmp(s, "type")     == 0 ||
          strcmp(s, "scope")    == 0 ||
          strcmp(s, "@context") == 0);
}

static char* expandString(char* s, CorAlloc* kaP)
{
  if (s == NULL)
    return NULL;

  if (isReservedMember(s))
    return s;

  char* expanded = corLdExpand(corNgsild.contextP, s, kaP, NULL, NULL);
  return (expanded != NULL) ? expanded : s;
}



// -----------------------------------------------------------------------------
//
// expandArray - expand each entry in a NULL-terminated string array in-place
//
static void expandArray(char** v, CorAlloc* kaP)
{
  if (v == NULL)
    return;

  for (int i = 0; v[i] != NULL; i++)
    v[i] = expandString(v[i], kaP);
}



// -----------------------------------------------------------------------------
//
// expandProjection - expand every name of a projection tree (pick, omit), at every level
//
static void expandProjection(LdProjItem* itemP, CorAlloc* kaP)
{
  for ( ; itemP != NULL; itemP = itemP->next)
  {
    itemP->name = expandString(itemP->name, kaP);
    expandProjection(itemP->child, kaP);
  }
}



// -----------------------------------------------------------------------------
//
// ldExpandParamsQ - what goes WITH q: expandValues, jsonKeys and langProperties, applied to the parsed q
//
// q was parsed when its param arrived - before expandValues / jsonKeys / langProperties were known, as
// params come in any order. So, once all of them are in: the values expandValues names are expanded,
// and a q [..] under an attribute jsonKeys or langProperties names goes back to the segments as sent
// (ldQRawValuePaths).
//
// Run by ldExpandParams. Every step is idempotent (expanding an IRI leaves it as it is): ldExpandParams
// runs a second time for a POST Query, its body turned into params (ldQueryBodyToParams).
//
bool ldExpandParamsQ(CorAlloc* kaP)
{
  expandArray(corNgsild.expandValuesV,   kaP);
  expandArray(corNgsild.langPropertiesV, kaP);
  expandArray(corNgsild.jsonKeysV,       kaP);

  ldQExpandValues(corNgsild.qExpr, corNgsild.expandValuesV, corNgsild.contextP, kaP);

  ldQRawValuePaths(corNgsild.qExpr, corNgsild.langPropertiesV);
  ldQRawValuePaths(corNgsild.qExpr, corNgsild.jsonKeysV);
  return true;
}



// -----------------------------------------------------------------------------
//
// ldExpandParams - expand all vocab-bearing URL params in corNgsild
//
// Called from the preServiceHook, after the payload body has been parsed (@context available) and all
// URL params stored - and again by ldQueryBodyToParams for a POST Query, once its body is params too.
//
// Expands: typeV[], pickV[], omitV[], jsonKeysV[], expandValuesV[],
//          geoproperty, geometryProperty.
// Does NOT expand: scopeQ, q, datasetId, lang, coordinates.
//
void ldExpandParams(CorAlloc* kaP)
{
  if (corRest.out.problemType != NULL)
    return;

  // type: only expand typeV[] entries (the parsed list). corNgsild.type is the
  // raw string (may be "T1,T2") — not meaningful as a single expanded IRI.
  expandArray(corNgsild.typeV,             kaP);
  expandArray(corNgsild.pickV,             kaP);
  expandArray(corNgsild.attrsV,            kaP);
  expandArray(corNgsild.omitV,             kaP);
  expandArray(corNgsild.jsonKeysV,         kaP);

  // Expand the projection trees recursively so the linked-entity walker can
  // match against expanded IRIs inside nested entities.
  expandProjection(corNgsild.pickTree, kaP);
  expandProjection(corNgsild.omitTree, kaP);

  if (ldGeopropertyAny(corNgsild.geoproperty) == false)   // "*" (any GeoProperty) is no name: never expanded
    corNgsild.geoproperty    = expandString(corNgsild.geoproperty, kaP);
  corNgsild.geometryProperty = expandString(corNgsild.geometryProperty, kaP);

  if (ldExpandParamsQ(kaP) == false)
    return;

  // orderBy: expand each dot-separated segment of each term's attrName.
  // Store the expanded segments as a separate array (pathSegV) — the joined
  // form is unsafe to walk because expanded IRIs contain dots themselves
  // (`https://uri.etsi.org/...`).
  if (corNgsild.orderByV != NULL)
  {
    for (int i = 0; i < corNgsild.orderByCount; i++)
    {
      //
      // Expanded already: a POST query's body runs ldExpandParams a second time (ldQueryBody), and the joined
      // attrName - expanded IRIs, dots inside - must not be split on '.' again
      //
      if (corNgsild.orderByV[i].pathSegV != NULL)
        continue;

      char* in = corNgsild.orderByV[i].attrName;    // never NULL: ldParamHook

      // Count segments first
      int   segCount = 1;
      for (char* p = in; *p != 0; p++)
        if (*p == '.') segCount++;

      char** segV = (char**) corAlloc(kaP, (segCount + 1) * sizeof(char*));
      char*  tmp  = corAllocStrdup(kaP, in);    // strtok_r mutates
      char*  save;
      int    ix   = 0;
      for (char* tok = strtok_r(tmp, ".", &save); tok != NULL; tok = strtok_r(NULL, ".", &save))
      {
        segV[ix++] = expandString(tok, kaP);
      }
      segV[ix] = NULL;
      corNgsild.orderByV[i].pathSegV = segV;
      corNgsild.orderByV[i].pathSegN = ix;

      // Keep attrName as the joined-expanded form for logging; sort uses pathSegV.
      // Recompute joined form for backward compat.
      size_t bound = 1;
      for (int s = 0; s < ix; s++)
        bound += strlen(segV[s]) + 1;

      char*  out    = (char*) corAlloc(kaP, bound);
      size_t outLen = 0;
      for (int s = 0; s < ix; s++)
      {
        size_t segLen = strlen(segV[s]);

        if (s > 0)
          out[outLen++] = '.';
        memcpy(out + outLen, segV[s], segLen);
        outLen += segLen;
      }
      out[outLen] = 0;
      corNgsild.orderByV[i].attrName = out;

      //
      // The trailing path ("attr[a.b]", § 7.6.2.3) points into a compound value,
      // whose member names are expanded like the value's own keys were - with
      // corLdExpandValueKey: no name-grammar check.
      //
      for (int v = 0; v < corNgsild.orderByV[i].valuePathN; v++)
      {
        char* exp = corLdExpandValueKey(corNgsild.contextP, corNgsild.orderByV[i].valuePathV[v], kaP, NULL, NULL);

        if (exp != NULL)
          corNgsild.orderByV[i].valuePathV[v] = exp;
      }
    }
  }
}
