//
// FILE            ldQueryBody.c
//
// AUTHOR          Ken Zangelin
//
// Copyright 2026 Seamware
// SPDX-License-Identifier: Apache-2.0
//
// Query-object translator (§ 5.2.6.5.1). See header for rationale.
//
// Scalars are passed through to ldParamHook as strings. Arrays of
// strings are comma-joined. GeoQuery is exploded into its URL-param
// constituents (georel/geometry/coordinates/geoproperty), and so are
// temporalQ, aggrParams and ordering. entities[]:
// one EntitySelector is the URL's ?id= / ?idPattern= / ?type=; several
// are kept as selectors, each matched on its own (collectFromEntities).
//

#include <stddef.h>                                    // NULL
#include <string.h>                                    // strcmp, strlen, memcpy
#include <stdio.h>                                     // snprintf

#include "corRest/corRest.h"                            // corRest
#include "corAlloc/corAlloc.h"                          // corAlloc

#include "corTree/CorNode.h"                            // CorNode
#include "corTree/corTreeLookup.h"                      // corTreeLookup
#include "corJson/corJsonRender.h"                      // corJsonFastRender
#include "corJson/corJsonRenderSize.h"                  // corJsonFastRenderSize

#include "corNgsild/corNgsild.h"                          // ldError, LD_ERROR_*, corNgsild, ldParamHook
#include "corNgsild/LdProblem.h"                         // LD_ERROR_BAD_REQUEST_DATA
#include "corNgsild/ldError.h"                           // ldError
#include "corNgsild/ldTermId.h"                          // ldTermId, CorTerm*
#include "corNgsild/ldExpandParams.h"                  // ldExpandParams
#include "corNgsild/ldNameList.h"                        // ldNameListCsv
#include "corNgsild/ldRegexValid.h"                      // ldRegexValid
#include "corNgsild/LdTypeExpr.h"                        // ldTypeExprParse
#include "corNgsild/LdEntitySelector.h"                  // LdEntitySelector
#include "corNgsild/ldEntityMatch.h"                      // ldEntitySelectorsCompile, ldEntitySelectorsRelease
#include "corNgsild/ldQueryBody.h"                       // Own interface



// -----------------------------------------------------------------------------
//
// arrayJoin - comma-join a CorArray of strings.
//
static const char* arrayJoin(CorNode* arrP)
{
  if (arrP == NULL || arrP->type != CorArray)
    return NULL;

  int total = 0;
  int n     = 0;
  for (CorNode* c = arrP->value.head; c != NULL; c = c->next)
  {
    if (c->type != CorString) continue;
    total += strlen(c->value.s) + 1;
    n++;
  }
  if (n == 0)
    return NULL;

  char* buf = (char*) corAlloc(&corRest.kalloc, total + 1);
  int pos = 0;
  for (CorNode* c = arrP->value.head; c != NULL; c = c->next)
  {
    if (c->type != CorString) continue;
    if (pos > 0) buf[pos++] = ',';
    int len = strlen(c->value.s);
    memcpy(buf + pos, c->value.s, len);
    pos += len;
  }
  buf[pos] = 0;
  return buf;
}



// -----------------------------------------------------------------------------
//
// selectorIds - a selector's id (String or String[], § 5.2.6.6.3) as a comma separated list; NULL: none
//
static const char* selectorIds(CorNode* selP)
{
  CorNode* idP = corTreeLookup(selP, "id");

  if (idP == NULL)
    return NULL;

  if (idP->type == CorString)
    return idP->value.s;

  return arrayJoin(idP);
}



// -----------------------------------------------------------------------------
//
// selectorIdV - a selector's ids, NULL-terminated; NULL: none
//
static char** selectorIdV(CorNode* selP)
{
  CorNode* idP = corTreeLookup(selP, "id");

  if (idP == NULL)
    return NULL;

  int n = (idP->type == CorString) ? 1 : 0;

  if (idP->type == CorArray)              // of strings: selectorsCheck
  {
    for (CorNode* elemP = idP->value.head; elemP != NULL; elemP = elemP->next)
      ++n;
  }

  char** idV = (char**) corAlloc(&corRest.kalloc, (n + 1) * sizeof(char*));

  if (idP->type == CorString)
    idV[0] = idP->value.s;
  else
  {
    n = 0;
    for (CorNode* elemP = idP->value.head; elemP != NULL; elemP = elemP->next)
      idV[n++] = elemP->value.s;
  }

  idV[n] = NULL;
  return idV;
}



// -----------------------------------------------------------------------------
//
// selectorString - a string member of a selector; NULL: none
//
static const char* selectorString(CorNode* selP, const char* name)
{
  CorNode* nodeP = corTreeLookup(selP, name);

  return ((nodeP != NULL) && (nodeP->type == CorString)) ? nodeP->value.s : NULL;
}



// -----------------------------------------------------------------------------
//
// selectorType - a selector's type selection; "*" (any type) for none - the payload check makes it mandatory, a
// query body taken without it (an EntityMap's) has none
//
static const char* selectorType(CorNode* selP)
{
  const char* type = selectorString(selP, "type");

  return (type != NULL) ? type : "*";
}



// -----------------------------------------------------------------------------
//
// selectorsCheck - every entity selector is an object, and its id a string or an array of strings
//
// ldQueryBodyCheck says so too, but not every Query comes past it (POST /entityMaps).
//
static bool selectorsCheck(CorNode* entsArr)
{
  for (CorNode* selP = entsArr->value.head; selP != NULL; selP = selP->next)
  {
    CorNode* idP = corTreeLookup(selP, "id");
    bool     ok  = (selP->type == CorObject);

    if ((ok == true) && (idP != NULL) && (idP->type != CorString))
    {
      ok = (idP->type == CorArray) && (idP->value.head != NULL);

      for (CorNode* elemP = (ok == true) ? idP->value.head : NULL; elemP != NULL; elemP = elemP->next)
      {
        if (elemP->type != CorString)
          ok = false;
      }
    }

    if (ok == false)
    {
      ldError(400, LD_ERROR_BAD_REQUEST_DATA, "Invalid Entity selector", "an Entity selector is a JSON object, and its id a URI or an array of URIs");
      return false;
    }
  }

  return true;
}



// -----------------------------------------------------------------------------
//
// collectFromEntities - the Query's EntitySelectors (§ 5.2.6.6.3), checked by ldQueryBodyCheck
//
// An entity matches a selector when it has one of the selector's ids - or, with no id, an id its idPattern matches:
// id takes precedence over idPattern - and a type its type selection names.
//
// - One selector is the URL's id, idPattern and type.
// - Selectors with types only are the URL's type: their type selections in OR.
// - Other selectors are kept as such (corNgsild.selectorV) - an entity matches when one of them does - and their
//   types in OR are the URL's type: the set they narrow. A "*" (any type) in any of them: no type.
//
// A "*" is any type, implying local scope (§ 5.2.6.6.3): local=true.
//
static void collectFromEntities(CorNode* entsArr)
{
  if (entsArr->type != CorArray)
    return;

  if (selectorsCheck(entsArr) == false)
    return;

  int  n         = 0;
  int  typesLen  = 0;
  bool anyType   = false;
  bool typesOnly = true;

  for (CorNode* selP = entsArr->value.head; selP != NULL; selP = selP->next)
  {
    const char* type = selectorType(selP);

    if ((corTreeLookup(selP, "id") != NULL) || (corTreeLookup(selP, "idPattern") != NULL))
      typesOnly = false;

    if (strcmp(type, "*") == 0)
      anyType = true;

    typesLen += strlen(type) + 1;
    ++n;
  }

  if (n == 0)
    return;

  if (n == 1)
  {
    CorNode*    selP      = entsArr->value.head;
    const char* ids       = selectorIds(selP);
    const char* idPattern = selectorString(selP, "idPattern");
    const char* type      = selectorType(selP);

    if (ids != NULL)
      ldParamHook("id", ids);
    else if (idPattern != NULL)
      ldParamHook("idPattern", idPattern);

    if (strcmp(type, "*") != 0)
      ldParamHook("type", type);
    else
      ldParamHook("local", "true");    // "*": any type, implying local scope (§ 5.2.6.6.3)

    return;
  }

  //
  // The types in OR: "T1,T2" - each a type selection of its own, "(A;B),C" as the URL's type has it (§ 7.2.2)
  //
  if (anyType == false)
  {
    char* types = (char*) corAlloc(&corRest.kalloc, typesLen + 1);
    int   pos   = 0;

    for (CorNode* selP = entsArr->value.head; selP != NULL; selP = selP->next)
    {
      const char* type = selectorType(selP);
      int         len  = strlen(type);

      if (pos > 0)
        types[pos++] = ',';

      memcpy(&types[pos], type, len);
      pos += len;
    }

    types[pos] = 0;
    ldParamHook("type", types);
  }
  else
    ldParamHook("local", "true");      // "*": any type, implying local scope (§ 5.2.6.6.3)

  if (typesOnly == true)
    return;

  LdEntitySelector* selV = (LdEntitySelector*) corAlloc(&corRest.kalloc, n * sizeof(LdEntitySelector));
  int               ix   = 0;

  for (CorNode* selP = entsArr->value.head; selP != NULL; selP = selP->next)
  {
    const char*       type = selectorType(selP);
    LdEntitySelector* sP   = &selV[ix++];

    memset(sP, 0, sizeof(LdEntitySelector));

    sP->idV = selectorIdV(selP);

    if (sP->idV == NULL)
    {
      char errBuf[160];

      sP->idPattern = (char*) selectorString(selP, "idPattern");

      if ((sP->idPattern != NULL) && (ldRegexValid(sP->idPattern, errBuf, sizeof(errBuf)) == false))
      {
        ldError(400, LD_ERROR_BAD_REQUEST_DATA, "Invalid idPattern", "'idPattern' is not a valid regex: %s", errBuf);
        return;
      }
    }

    if (strcmp(type, "*") != 0)
    {
      sP->typeExpr = ldTypeExprParse(type, &corRest.kalloc);     // expanded with the request's @context

      if (sP->typeExpr == NULL)                                  // the 400 is raised
        return;
    }
  }

  //
  // The idPatterns compiled once for the request: the stores and the broker match with them; released with the
  // request (ldEntitySelectorsRequestRelease)
  //
  ldEntitySelectorsCompile(selV, n);

  corNgsild.selectorV     = selV;
  corNgsild.selectorCount = n;
}



// -----------------------------------------------------------------------------
//
// ldEntitySelectorsRequestRelease - see ldQueryBody.h
//
void ldEntitySelectorsRequestRelease(void)
{
  if (corNgsild.selectorV != NULL)
    ldEntitySelectorsRelease(corNgsild.selectorV, corNgsild.selectorCount);

  corNgsild.selectorV     = NULL;
  corNgsild.selectorCount = 0;
}



// -----------------------------------------------------------------------------
//
// jsonParam - a JSON value as the text of a URL parameter (coordinates)
//
static void jsonParam(const char* name, CorNode* nodeP)
{
  int   bufSize = corJsonFastRenderSize(nodeP) + 1;
  char* buf     = (char*) corAlloc(&corRest.kalloc, bufSize);

  corJsonFastRender(nodeP, buf);
  ldParamHook(name, buf);
}



// -----------------------------------------------------------------------------
//
// collectFromGeoQ - explode a GeoQuery object (§ 5.2.6.7.2).
//
static void collectFromGeoQ(CorNode* geoQ)
{
  if (geoQ == NULL || geoQ->type != CorObject)
    return;

  CorNode* georel     = corTreeLookup(geoQ, "georel");
  CorNode* geometry   = corTreeLookup(geoQ, "geometry");
  CorNode* coords     = corTreeLookup(geoQ, "coordinates");
  CorNode* geoproperty = corTreeLookup(geoQ, "geoproperty");

  if (georel      != NULL && georel->type      == CorString) ldParamHook("georel",     georel->value.s);
  if (geometry    != NULL && geometry->type    == CorString) ldParamHook("geometry",   geometry->value.s);
  if (geoproperty != NULL && geoproperty->type == CorString) ldParamHook("geoproperty", geoproperty->value.s);

  if ((coords != NULL) && (coords->type == CorString))     // "JSON Array or String": as the URL parameter
    ldParamHook("coordinates", coords->value.s);
  else if (coords != NULL)
    jsonParam("coordinates", coords);
}



// -----------------------------------------------------------------------------
//
// collectFromOrdering - an OrderingParams object (§ 5.2.6.7.5): orderBy, collation, and the reference geometry of an
// order by distance - its geometry and coordinates are the URL's orderGeometry and orderFrom (TS 104-176 § 7)
//
static void collectFromOrdering(CorNode* orderingP)
{
  CorNode*    collationP   = corTreeLookup(orderingP, "collation");
  CorNode*    geometryP    = corTreeLookup(orderingP, "geometry");
  CorNode*    coordinatesP = corTreeLookup(orderingP, "coordinates");
  const char* orderBy      = arrayJoin(corTreeLookup(orderingP, "orderBy"));

  if (orderBy != NULL)
    ldParamHook("orderBy", orderBy);
  if ((collationP != NULL) && (collationP->type == CorString))
    ldParamHook("collation", collationP->value.s);
  if ((geometryP != NULL) && (geometryP->type == CorString))
    ldParamHook("orderGeometry", geometryP->value.s);
  if ((coordinatesP != NULL) && (coordinatesP->type == CorArray))
    jsonParam("orderFrom", coordinatesP);
}



// -----------------------------------------------------------------------------
//
// numberParam - a number as the URL parameter it stands for; true: it is a number
//
// 2.0 is 2, and 1.5 is what the parameter's own check refuses.
//
static bool numberParam(CorNode* nodeP)
{
  if ((nodeP->type != CorInt) && (nodeP->type != CorFloat))
    return false;

  const int bufSize = 32;
  char*     buf     = (char*) corAlloc(&corRest.kalloc, bufSize);      // not on the stack: a parameter that is a string (idPattern) is kept as it is

  if (buf == NULL)
    return true;

  if (nodeP->type == CorInt)
    snprintf(buf, bufSize, "%lld", nodeP->value.i);
  else
    snprintf(buf, bufSize, "%.15g", nodeP->value.f);

  ldParamHook(nodeP->name, buf);
  return true;
}



// -----------------------------------------------------------------------------
//
// ldQueryBodyToParams -
//
bool ldQueryBodyToParams(CorNode* bodyP)
{
  if (bodyP == NULL || bodyP->type != CorObject)
  {
    ldError(400, LD_ERROR_BAD_REQUEST_DATA, "Not a JSON Object",
            "Query body must be a JSON object");
    return false;
  }

  CorNode* typeP = corTreeLookup(bodyP, "type");
  if (typeP == NULL)
  {
    ldError(400, LD_ERROR_BAD_REQUEST_DATA, "Mandatory Field Missing",
            "Query body must carry \"type\": \"Query\"");
    return false;
  }

  //
  // The parseHook ran JSON-LD expansion on the body, so "type": "Query"
  // is now either the literal "Query" or the expanded default-vocab IRI.
  // Accept both.
  //
  const char* expandedQuery = "https://uri.etsi.org/ngsi-ld/default-context/Query";
  if (typeP->type != CorString ||
      (strcmp(typeP->value.s, "Query") != 0 &&
       strcmp(typeP->value.s, expandedQuery) != 0))
  {
    ldError(400, LD_ERROR_BAD_REQUEST_DATA, "Mandatory Field Missing",
            "Query body must carry \"type\": \"Query\"");
    return false;
  }

  for (CorNode* fP = bodyP->value.head; fP != NULL; fP = fP->next)
  {
    if (fP->name == NULL)                       continue;
    if (fP->name[0] == '@')                     continue;
    if (ldTermId(fP) == CorTermType)  continue;

    if (ldTermId(fP) == CorTermEntities)
    {
      collectFromEntities(fP);
      continue;
    }

    if (ldTermId(fP) == CorTermGeoQ)
    {
      collectFromGeoQ(fP);
      continue;
    }

    if ((ldTermId(fP) == CorTermOrdering) && (fP->type == CorObject))
    {
      collectFromOrdering(fP);
      continue;
    }

    // § 5.2.6.7.4 TemporalQuery sub-object — flatten to URL-style params
    // (timerel, timeAt, endTimeAt, lastN, timeproperty, aggrMethods,
    // aggrPeriodDuration). Used by POST /temporal/entityOperations/query
    // (§ 11.3.3 / TS 104-176 § 8.7.3.1). And § 5.2.6.7.6 AggregationParams,
    // whose two members are the temporalQ's.
    if (((ldTermId(fP) == CorTermTemporalQ) || (ldTermId(fP) == CorTermAggrParams)) && fP->type == CorObject)
    {
      for (CorNode* tP = fP->value.head; tP != NULL; tP = tP->next)
      {
        if (tP->name == NULL || tP->name[0] == '@') continue;

        if (tP->type == CorString)
          ldParamHook(tP->name, tP->value.s);
        else if (tP->type == CorArray)                      // aggrMethods: String or String[] (§ 5.2.6.7.4)
        {
          const char* csv = ldNameListCsv(tP, &corRest.kalloc);
          if (csv != NULL)
            ldParamHook(tP->name, csv);
        }
        else
          numberParam(tP);
      }
      continue;
    }

    //
    // expandValues, jsonKeys, langProperties: String or String[] (§ 5.2.6.5.1) - the URL parameter's
    // comma separated list either way (ldQueryBodyCheck has checked an array's items)
    //
    if ((ldTermId(fP) == CorTermExpandValues) || (ldTermId(fP) == CorTermJsonKeys) || (ldTermId(fP) == CorTermLangProperties))
    {
      const char* csv = ldNameListCsv(fP, &corRest.kalloc);
      if (csv != NULL)
        ldParamHook(fP->name, csv);
      continue;
    }

    if (ldTermId(fP) == CorTermAttrs ||
        ldTermId(fP) == CorTermPick ||
        ldTermId(fP) == CorTermOmit ||
        ldTermId(fP) == CorTermDatasetId ||
        strcmp(fP->name, "containedBy") == 0)
    {
      const char* joined = arrayJoin(fP);
      if (joined != NULL)
        ldParamHook(fP->name, joined);
      continue;
    }

    //
    // createEntityMap (§ 5.2.6.5.1): the URL parameter entityMap of a GET query. false asks for nothing
    //
    if (strcmp(fP->name, "createEntityMap") == 0)
    {
      if ((fP->type == CorBoolean) && (fP->value.b == true))
        ldParamHook("entityMap", "true");
      continue;
    }

    if (fP->type == CorBoolean)
    {
      ldParamHook(fP->name, fP->value.b ? "true" : "false");
      continue;
    }

    if (fP->type == CorString)
    {
      ldParamHook(fP->name, fP->value.s);
      continue;
    }

    numberParam(fP);
  }

  //
  // The params expanded as the URL's are: ldExpandParams ran in the pre-service hook, before the body
  // became params - its names (pick, omit, attrs, a geoQ's geoproperty, what goes with q) would otherwise
  // stay as sent. Every step is idempotent: the URL's params, expanded already, stay as they are.
  //
  ldExpandParams(&corRest.kalloc);

  return (corRest.out.problemType == NULL);
}
