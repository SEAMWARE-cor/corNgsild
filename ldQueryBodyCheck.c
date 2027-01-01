//
// FILE            ldQueryBodyCheck.c
//
// AUTHOR          Ken Zangelin
//
// Copyright 2026 Seamware
// SPDX-License-Identifier: Apache-2.0
//
// Payload-body validator for POST /ngsi-ld/v1/entityOperations/query (§ 5.2.6.5.1
// Query). Run as the route's 'payloadCheck' hook before the service routine.
// The handler (ldQueryBodyToParams) is permissive — it extracts the filters it
// recognises and forwards the rest, so a malformed body would slip through as a
// 200. This validator rejects each malformed shape up front with a pinpointed
// 400, before the service routine runs (registered as the route's payloadCheck
// hook), so nothing malformed reaches the query handler.
//
#include <stdbool.h>                                     // bool
#include <string.h>                                      // strcmp

#include "corRest/CorRestState.h"                          // corRest
#include "corTree/CorNode.h"                             // CorNode
#include "corTree/corTreeLookup.h"                       // corTreeLookup

#include "corNgsild/corNgsild.h"                           // ldError, LD_ERROR_*
#include "corNgsild/ldQParse.h"                           // ldQParse
#include "corNgsild/ldCheckUri.h"                         // ldCheckUri
#include "corNgsild/LdGeoRel.h"                           // ldGeoRelParse
#include "corNgsild/ldQueryBody.h"                        // ldQueryBodyToParams
#include "corNgsild/ldNameList.h"                        // ldNameListCheck
#include "corNgsild/ldTermId.h"                          // ldNodeRename
#include "corNgsild/ldQueryBodyCheck.h"                      // Own interface



// -----------------------------------------------------------------------------
//
// Field descriptor flags
//
#define PC_MANDATORY  0x01



// -----------------------------------------------------------------------------
//
// LdField - one entry of a payload-body field descriptor table
//
// 'typeMask' is a bitmask of allowed CorValueType values (1 << CorString, ...).
// 'nodeP' is filled in by ldFieldsExtract with the matched body node (NULL if
// the field is absent) — also used to detect duplicates.
//
typedef struct LdField
{
  const char*  name;
  int          typeMask;
  int          flags;
  CorNode*     nodeP;
} LdField;



// -----------------------------------------------------------------------------
//
// typeTitle - "Not a JSON Xxx" title for a single-type field
//
static const char* typeTitle(int typeMask)
{
  if (typeMask == (1 << CorString))  return "Not a JSON String";
  if (typeMask == (1 << CorArray))   return "Not a JSON Array";
  if (typeMask == (1 << CorObject))  return "Not a JSON Object";
  if (typeMask == (1 << CorBoolean)) return "Not a JSON Boolean";
  return "Invalid JSON type";
}



// -----------------------------------------------------------------------------
//
// defaultVocabMember - the name after the default vocabulary's IRI, or NULL when the name is not in it
//
static const char* defaultVocabMember(const char* name)
{
  static const char prefix[] = "https://uri.etsi.org/ngsi-ld/default-context/";

  if (strncmp(name, prefix, sizeof(prefix) - 1) != 0)
    return NULL;

  return &name[sizeof(prefix) - 1];
}



// -----------------------------------------------------------------------------
//
// temporalQMembersName - a TemporalQuery's members (TS 104-175 § 5.2.6.7.4) named by their names
//
// firstN and offsetN came after the v1.9 core context: expanded with it, they are in the default
// vocabulary (see defaultVocabMember)
//
static void temporalQMembersName(CorNode* temporalQP)
{
  static const char* memberV[] = { "timerel", "timeAt", "endTimeAt", "timeproperty", "lastN", "firstN", "offsetN",
                                   "aggrMethods", "aggrPeriodDuration", NULL };

  for (CorNode* nodeP = temporalQP->value.head; nodeP != NULL; nodeP = nodeP->next)
  {
    const char* member = (nodeP->name != NULL) ? defaultVocabMember(nodeP->name) : NULL;

    for (int ix = 0; (member != NULL) && (memberV[ix] != NULL); ix++)
    {
      if (strcmp(memberV[ix], member) == 0)
      {
        ldNodeRename(nodeP, memberV[ix]);
        break;
      }
    }
  }
}



// -----------------------------------------------------------------------------
//
// ldFieldsExtract - generic first-level validation of an object's members
//
// Detects: unknown field, duplicated field, wrong JSON type, empty array/object,
// empty string. Then checks for mandatory-but-missing. On the first violation it
// sets the ProblemDetails (ldError) and returns false; on success every present
// field is recorded in its descriptor's 'nodeP'.
//
static bool ldFieldsExtract(CorNode* objP, LdField* fieldV, int fields)
{
  for (CorNode* nodeP = objP->value.head; nodeP != NULL; nodeP = nodeP->next)
  {
    if (nodeP->name == NULL || nodeP->name[0] == '@')   // skip @context et al.
      continue;

    LdField* fP = NULL;
    for (int ix = 0; ix < fields; ix++)
    {
      if (strcmp(fieldV[ix].name, nodeP->name) == 0)
      {
        fP = &fieldV[ix];
        break;
      }
    }

    //
    // A member the request's @context has no term for came out of the expansion in the default
    // vocabulary - createEntityMap with the v1.9 core context, which predates it. The members of these
    // objects are fixed names, the data type's: the name is the member, whatever the vocabulary
    //
    if (fP == NULL)
    {
      const char* member = defaultVocabMember(nodeP->name);

      for (int ix = 0; (member != NULL) && (ix < fields); ix++)
      {
        if (strcmp(fieldV[ix].name, member) == 0)
        {
          ldNodeRename(nodeP, fieldV[ix].name);
          fP = &fieldV[ix];
          break;
        }
      }
    }

    if (fP == NULL)
    {
      ldError(400, LD_ERROR_BAD_REQUEST_DATA, "Invalid field for query", "%s", nodeP->name);
      return false;
    }

    // Duplicate fields are rejected uniformly by the duplicate-member check in
    // ldParseHook, before this validation runs.
    if (((1 << nodeP->type) & fP->typeMask) == 0)
    {
      ldError(400, LD_ERROR_BAD_REQUEST_DATA, typeTitle(fP->typeMask), "%s", nodeP->name);
      return false;
    }
    if ((nodeP->type == CorArray || nodeP->type == CorObject) && nodeP->value.head == NULL)
    {
      ldError(400, LD_ERROR_BAD_REQUEST_DATA, (nodeP->type == CorArray) ? "Empty Array" : "Empty Object", "%s", nodeP->name);
      return false;
    }
    if (nodeP->type == CorString && nodeP->value.s[0] == 0)
    {
      ldError(400, LD_ERROR_BAD_REQUEST_DATA, "Empty String", "%s", nodeP->name);
      return false;
    }

    fP->nodeP = nodeP;
  }

  for (int ix = 0; ix < fields; ix++)
  {
    if ((fieldV[ix].flags & PC_MANDATORY) && fieldV[ix].nodeP == NULL)
    {
      ldError(400, LD_ERROR_BAD_REQUEST_DATA, "Mandatory field missing", "%s", fieldV[ix].name);
      return false;
    }
  }

  return true;
}



// -----------------------------------------------------------------------------
//
// findField - the body node for a descriptor field by name (NULL if absent)
//
static CorNode* findField(LdField* fieldV, int fields, const char* name)
{
  for (int ix = 0; ix < fields; ix++)
    if (strcmp(fieldV[ix].name, name) == 0)
      return fieldV[ix].nodeP;
  return NULL;
}



// -----------------------------------------------------------------------------
//
// entitiesCheck - each member of the Query 'entities' array is a valid selector
//
static bool entitiesCheck(CorNode* entitiesP)
{
  for (CorNode* entityP = entitiesP->value.head; entityP != NULL; entityP = entityP->next)
  {
    if (entityP->type != CorObject)
    {
      ldError(400, LD_ERROR_BAD_REQUEST_DATA, "Not a JSON Object", "entities array member");
      return false;
    }

    LdField selV[] =
    {
      { "id",        (1 << CorString) | (1 << CorArray), 0,            NULL },
      { "idPattern", (1 << CorString),                   0,            NULL },
      { "type",      (1 << CorString),                   PC_MANDATORY, NULL }
    };

    if (ldFieldsExtract(entityP, selV, 3) == false)
      return false;

    //
    // § 5.2.6.6.3: the selector's id is one Entity id or several - URIs
    //
    CorNode* idP = selV[0].nodeP;

    if ((idP != NULL) && (idP->type == CorString) && (ldCheckUri(idP->value.s) == false))
      return false;

    if ((idP != NULL) && (idP->type == CorArray))
    {
      for (CorNode* elemP = idP->value.head; elemP != NULL; elemP = elemP->next)
      {
        if (elemP->type != CorString)
        {
          ldError(400, LD_ERROR_BAD_REQUEST_DATA, "Invalid Entity id", "an EntitySelector's id is a URI or an array of URIs");
          return false;
        }

        if (ldCheckUri(elemP->value.s) == false)
          return false;
      }
    }
  }

  return true;
}



// -----------------------------------------------------------------------------
//
// geoQCheck - validate the Query 'geoQ' (§ 5.2.6.7.2 GeoQuery) sub-object
//
// geometry, coordinates and georel are mandatory; geoproperty is optional. The
// geometry-type and coordinates-shape values are deep-checked by the handler's
// URL-param path (ldParamHook) — here we own the structure (mandatory/type/
// unknown/duplicate) plus the georel parse, which the handler does not check.
//
static bool geoQCheck(CorNode* geoQP)
{
  LdField geoV[] =
  {
    { "geometry",    (1 << CorString),                 PC_MANDATORY, NULL },
    { "coordinates", (1 << CorString) | (1 << CorArray), PC_MANDATORY, NULL },
    { "georel",      (1 << CorString),                 PC_MANDATORY, NULL },
    { "geoproperty", (1 << CorString),                 0,            NULL }
  };

  if (ldFieldsExtract(geoQP, geoV, 4) == false)
    return false;

  // georel syntax (near;maxDistance==N, within, ...) — ldGeoRelParse sets its
  // own ProblemDetails; add a fallback in case it returns NULL silently.
  if (ldGeoRelParse(geoV[2].nodeP->value.s, &corRest.kalloc) == NULL)
  {
    if (corRest.out.problemType == NULL)
      ldError(400, LD_ERROR_BAD_REQUEST_DATA, "Invalid georel", "%s", geoV[2].nodeP->value.s);
    return false;
  }

  return true;
}



// -----------------------------------------------------------------------------
//
// stringsCheck - each member of an array of the Query (attrs, pick, omit, containedBy) is a non-empty string
//
static bool stringsCheck(CorNode* arrayP, const char* what)
{
  for (CorNode* itemP = arrayP->value.head; itemP != NULL; itemP = itemP->next)
  {
    if (itemP->type != CorString)
    {
      ldError(400, LD_ERROR_BAD_REQUEST_DATA, "Not a JSON String", "%s array member", what);
      return false;
    }
    if (itemP->value.s[0] == 0)
    {
      ldError(400, LD_ERROR_BAD_REQUEST_DATA, "Empty String", "%s array member", what);
      return false;
    }
  }

  return true;
}



// -----------------------------------------------------------------------------
//
// orderingCheck - validate the Query 'ordering' (§ 5.2.6.7.5 OrderingParams) sub-object
//
// The structure, as for geoQ. The values - the terms of orderBy, the collation, the geometry type - are checked where
// the URL's are (ldParamHook), and what needs more than one of them in ldParamsValidate.
//
static bool orderingCheck(CorNode* orderingP)
{
  LdField orderV[] =
  {
    { "orderBy",     (1 << CorArray),  PC_MANDATORY, NULL },
    { "collation",   (1 << CorString), 0,            NULL },
    { "geometry",    (1 << CorString), 0,            NULL },
    { "coordinates", (1 << CorArray),  0,            NULL }
  };

  if (ldFieldsExtract(orderingP, orderV, 4) == false)
    return false;

  if (stringsCheck(orderV[0].nodeP, "ordering.orderBy") == false)
    return false;

  //
  // One member of the Entity per item - the comma is the URL's, where the list is a string
  //
  for (CorNode* itemP = orderV[0].nodeP->value.head; itemP != NULL; itemP = itemP->next)
  {
    if (strchr(itemP->value.s, ',') != NULL)
    {
      ldError(400, LD_ERROR_BAD_REQUEST_DATA, "Invalid orderBy", "'%s' - each item of ordering.orderBy is one Entity member", itemP->value.s);
      return false;
    }
  }

  return true;
}



// -----------------------------------------------------------------------------
//
// aggrParamsCheck - validate the Query 'aggrParams' (§ 5.2.6.7.6 AggregationParams) sub-object
//
static bool aggrParamsCheck(CorNode* aggrParamsP)
{
  LdField aggrV[] =
  {
    { "aggrMethods",        (1 << CorString) | (1 << CorArray), PC_MANDATORY, NULL },
    { "aggrPeriodDuration", (1 << CorString),                   0,            NULL }
  };

  if (ldFieldsExtract(aggrParamsP, aggrV, 2) == false)
    return false;

  return ldNameListCheck(aggrV[0].nodeP, "Invalid field for query", "aggrParams.aggrMethods");
}



// -----------------------------------------------------------------------------
//
// uriArrayCheck - every member of a URI array (e.g. datasetId) is a URI
//
// The reserved keyword '@none' (instances without the field) is exempt.
//
static bool uriArrayCheck(CorNode* arrayP, const char* what)
{
  for (CorNode* memberP = arrayP->value.head; memberP != NULL; memberP = memberP->next)
  {
    if (memberP->type != CorString)
    {
      ldError(400, LD_ERROR_BAD_REQUEST_DATA, "Not a JSON String", "%s array member", what);
      return false;
    }
    if (strcmp(memberP->value.s, "@none") == 0)
      continue;
    if (ldCheckUri(memberP->value.s) == false)
      return false;
  }

  return true;
}



// -----------------------------------------------------------------------------
//
// ldQueryBodyCheck -
//
bool ldQueryBodyCheck(void)
{
  CorNode* bodyP = corRest.in.requestTree;

  if (bodyP == NULL)                                     // dispatcher already 400s an empty POST body
    return true;

  if (bodyP->type != CorObject)
  {
    ldError(400, LD_ERROR_BAD_REQUEST_DATA, "Not a JSON Object", "the POST Query payload body must be a JSON object");
    return false;
  }

  // § 5.2.6.5.1 Query data type — the complete member set. 'type' is the only
  // mandatory member; entities/attrs/omit/pick/containedBy/datasetId are arrays,
  // geoQ/temporalQ/aggrParams/ordering are nested objects, the rest are scalars.
  // geometryProperty and local are URL-param filters the body may mirror. Any
  // field not in this set is rejected as unknown (catches typos that would
  // otherwise silently widen the query).
  #define PC_STR  (1 << CorString)
  #define PC_ARR  (1 << CorArray)
  #define PC_OBJ  (1 << CorObject)
  #define PC_BOOL (1 << CorBoolean)
  #define PC_NUM  ((1 << CorInt) | (1 << CorFloat))
  LdField fieldV[] =
  {
    { "type",              PC_STR,  PC_MANDATORY, NULL },
    { "entities",          PC_ARR,  0,            NULL },
    { "q",                 PC_STR,  0,            NULL },
    { "geoQ",              PC_OBJ,  0,            NULL },
    { "scopeQ",            PC_STR,  0,            NULL },
    { "temporalQ",         PC_OBJ,  0,            NULL },
    { "attrs",             PC_ARR,  0,            NULL },
    { "omit",              PC_ARR,  0,            NULL },
    { "pick",              PC_ARR,  0,            NULL },
    { "aggrParams",        PC_OBJ,  0,            NULL },
    { "csf",               PC_STR,  0,            NULL },
    { "containedBy",       PC_ARR,  0,            NULL },
    { "createEntityMap",   PC_BOOL, 0,            NULL },
    { "datasetId",         PC_ARR,  0,            NULL },
    { "expandValues",      PC_STR | PC_ARR, 0,   NULL },
    { "langProperties",    PC_STR | PC_ARR, 0,   NULL },   // not NGSI-LD - spec-doubts #134
    { "entityMapLifetime", PC_STR,  0,            NULL },
    { "jsonKeys",          PC_STR | PC_ARR, 0,   NULL },
    { "join",              PC_STR,  0,            NULL },
    { "joinLevel",         PC_NUM,  0,            NULL },
    { "lang",              PC_STR,  0,            NULL },
    { "ordering",          PC_OBJ,  0,            NULL },
    { "splitEntities",     PC_BOOL, 0,            NULL },
    { "geometryProperty",  PC_STR,  0,            NULL },
    { "local",             PC_BOOL, 0,            NULL },
    { "timeAt",            PC_STR,  0,            NULL }    // the timepoint query's only (below)
  };
  int fields = sizeof(fieldV) / sizeof(fieldV[0]);

  if (ldFieldsExtract(bodyP, fieldV, fields) == false)
    return false;

  //
  // timeAt: the point in time of a timepoint query (POST /temporal/timepoint/entityOperations/query) - a
  // member of that Query only. It picks the instance of each attribute an entity had then; a temporalQ
  // selects entities by their history, which a timepoint query does not: there, a temporalQ is refused.
  //
  bool timepoint = (corRest.serviceP != NULL) && (corRest.serviceP->ldOp == LdOpQueryEntityTimepoint);

  if ((fieldV[fields - 1].nodeP != NULL) && (timepoint == false))
  {
    ldError(400, LD_ERROR_BAD_REQUEST_DATA, "Invalid field for query", "timeAt");
    return false;
  }

  if (timepoint && (fieldV[5].nodeP != NULL))     // temporalQ
  {
    ldError(400, LD_ERROR_BAD_REQUEST_DATA, "Invalid field for query", "temporalQ - a timepoint query's timeAt is a member of the Query");
    return false;
  }

  // type must be the string "Query" (the parseHook may have expanded it to the
  // default-vocab IRI — accept both, matching ldQueryBodyToParams).
  const char* typeS = fieldV[0].nodeP->value.s;
  if (strcmp(typeS, "Query") != 0 &&
      strcmp(typeS, "https://uri.etsi.org/ngsi-ld/default-context/Query") != 0)
  {
    ldError(400, LD_ERROR_BAD_REQUEST_DATA, "Invalid value for 'type' member of a POST Query",
            "must be a JSON String with the value 'Query'");
    return false;
  }

  CorNode* entitiesP   = findField(fieldV, fields, "entities");
  CorNode* attrsP      = findField(fieldV, fields, "attrs");
  CorNode* qP          = findField(fieldV, fields, "q");
  CorNode* geoQP       = findField(fieldV, fields, "geoQ");
  CorNode* datasetIdP  = findField(fieldV, fields, "datasetId");
  CorNode* orderingP   = findField(fieldV, fields, "ordering");
  CorNode* aggrParamsP = findField(fieldV, fields, "aggrParams");

  if (entitiesP != NULL && entitiesCheck(entitiesP) == false)  return false;

  const char* stringsV[] = { "attrs", "pick", "omit", "containedBy" };
  for (unsigned int ix = 0; ix < sizeof(stringsV) / sizeof(stringsV[0]); ix++)
  {
    CorNode* arrayP = findField(fieldV, fields, stringsV[ix]);
    if ((arrayP != NULL) && (stringsCheck(arrayP, stringsV[ix]) == false))
      return false;
  }

  // attrs is the deprecated synonym for pick: with pick or omit it is contradictory - said in the body's words
  // (the URL's check, ldParamsValidate, would name ?attrs= and ?pick=, parameters the request does not have)
  if ((attrsP != NULL) && ((findField(fieldV, fields, "pick") != NULL) || (findField(fieldV, fields, "omit") != NULL)))
  {
    ldError(400, LD_ERROR_BAD_REQUEST_DATA, "Invalid request", "the Query's 'attrs' cannot be combined with its 'pick' or 'omit'");
    return false;
  }

  // q-expression: reject a syntactically broken filter up front (ldQParse sets
  // its own ProblemDetails; add a fallback in case it returns NULL silently).
  if (qP != NULL)
  {
    if (ldQParse(qP->value.s, &corRest.kalloc) == NULL)
    {
      if (corRest.out.problemType == NULL)
        ldError(400, LD_ERROR_BAD_REQUEST_DATA, "Parse Error in q-expression", "%s", qP->value.s);
      return false;
    }
  }

  if (geoQP      != NULL && geoQCheck(geoQP)                       == false)  return false;
  if (datasetIdP != NULL && uriArrayCheck(datasetIdP, "datasetId") == false)  return false;
  if ((orderingP   != NULL) && (orderingCheck(orderingP)     == false))  return false;
  if ((aggrParamsP != NULL) && (aggrParamsCheck(aggrParamsP) == false))  return false;

  //
  // The lists of names - expandValues, jsonKeys, langProperties, and the temporalQ's aggrMethods
  // (TemporalParams § 5.2.6.7.4): a String, comma separated, or a String[], one name per item
  //
  const char* listV[] = { "expandValues", "jsonKeys", "langProperties" };
  for (unsigned int ix = 0; ix < sizeof(listV) / sizeof(listV[0]); ix++)
  {
    CorNode* listP = findField(fieldV, fields, listV[ix]);

    if ((listP != NULL) && (ldNameListCheck(listP, "Invalid field for query", listV[ix]) == false))
      return false;
  }

  CorNode* temporalQP   = findField(fieldV, fields, "temporalQ");

  if (temporalQP != NULL)
    temporalQMembersName(temporalQP);

  CorNode* aggrMethodsP = (temporalQP != NULL) ? corTreeLookup(temporalQP, "aggrMethods") : NULL;

  if ((aggrMethodsP != NULL) && (ldNameListCheck(aggrMethodsP, "Invalid field for query", "temporalQ.aggrMethods") == false))
    return false;

  //
  // The body is the query's parameters: made them now, expanded (ldQueryBodyToParams) - the service
  // routine gets the query ready, whichever form it came in
  //
  return ldQueryBodyToParams(bodyP);
}
