//
// FILE            ldQueryBodyTest.c
//
// AUTHOR          Ken Zangelin
//
// Copyright 2026 Seamware
// SPDX-License-Identifier: Apache-2.0
//
// The body of a POST Query (TS 104-175 § 5.2.6.5.1): checked, and made the URL parameters it stands for
//
#include "testNgsild.A.h"               // test*

#include "corRest/CorRestService.h"     // CorRestService

#include "corNgsild/LdEntitySelector.h" // LdEntitySelector
#include "corNgsild/LdOp.h"             // LdOp*
#include "corNgsild/LdQ.h"              // LdQNode
#include "corNgsild/ldQueryBody.h"      // Own interface
#include "corNgsild/ldQueryBodyCheck.h" // Own interface



static CorRestService service;


// -----------------------------------------------------------------------------
//
// body - a new request with this body, checked and taken: the members of a Query with "type" and what is given
//
static bool body(const char* members)
{
  char json[2048];

  ldEntitySelectorsRequestRelease();
  testRequest("/ngsi-ld/v1/entityOperations/query");
  corRest.serviceP = &service;
  snprintf(json, sizeof(json), "{'type': 'Query'%s%s}", (members[0] != 0) ? ", " : "", members);

  // the broker's hook keeps the type selections of the entities ("*", "(A;B)") out of the expansion
  CorNode* entitiesP = corTreeLookup(testTree(json), "entities");
  CorNode* typeNodeV[8];
  char*    typeV[8];
  int      types     = 0;

  for (CorNode* selP = ((entitiesP != NULL) && (entitiesP->type == CorArray)) ? entitiesP->value.head : NULL; selP != NULL; selP = selP->next)
  {
    CorNode* typeP = corTreeLookup(selP, "type");

    if ((typeP != NULL) && (typeP->type == CorString) && (strpbrk(typeP->value.s, "*(;,") != NULL))
    {
      typeNodeV[types] = typeP;
      typeV[types++]   = typeP->value.s;
      typeP->value.s   = (char*) "T";
    }
  }
  corLdExpandTree(corRest.in.requestTree, corLdCoreContext(), &corRest.kalloc);
  ldParseAliasesApply();
  for (int ix = 0; ix < types; ix++)
    typeNodeV[ix]->value.s = typeV[ix];

  return ldQueryBodyCheck();
}

static void refusedAt(const char* members, const char* title, const char* text, int line)
{
  corUnitTestCheck(body(members) == false, members, __FILE__, line);
  if (title != NULL)
    corUnitTestCheckStr(corRest.out.problemTitle, title, members, __FILE__, line);
  if (testRejectedAt(400, LD_ERROR_BAD_REQUEST_DATA, text, __FILE__, line) == false)
    printf("  %s\n", members);
}
#define refused(members, title, text)  refusedAt(members, title, text, __LINE__)

static void acceptedAt(const char* members, int line)
{
  corUnitTestCheck(body(members) == true, members, __FILE__, line);
  if (corRest.out.problemType != NULL)
    printf("  %s: %s\n", members, corRest.out.problemDetail);
  testAccepted();
}
#define accepted(members)  acceptedAt(members, __LINE__)


COR_TEST(everyMember)
{
  accepted("'q': 'a[k]==\\\"x\\\"', 'scopeQ': '/a', 'csf': 'b', 'lang': 'en', 'join': 'flat', 'joinLevel': 2, 'splitEntities': true,"
           "'geometryProperty': 'g', 'local': true, 'createEntityMap': true, 'entityMapLifetime': 'PT1M', 'datasetId': ['urn:d:1', '@none'],"
           "'expandValues': 'a', 'jsonKeys': ['a'], 'langProperties': 'l,m', 'pick': ['id', 'a{b}'], 'omit': ['c'],"
           "'temporalQ': {'timerel': 'after', 'timeAt': '2021-01-01T00:00:00Z', 'lastN': 5, 'firstN': 3, 'offsetN': 1, 'aggrMethods': ['min', 'max'], 'timeproperty': 'createdAt'},"
           "'geoQ': {'georel': 'within', 'geometry': 'Point', 'coordinates': [1, 2.5], 'geoproperty': 'h'}, 'ordering': {'orderBy': ['a;desc', 'b'], 'collation': 'sv'}");
  COR_CHECK_STR(corNgsild.qExpr->term.value.s, VOCAB "x");
  COR_CHECK_STR(corNgsild.qExpr->term.valuePathV[0], "k");
  COR_CHECK_STR(corNgsild.scopeQ, "/a");
  COR_CHECK_STR(corNgsild.csf, "b");
  COR_CHECK_STR(corNgsild.lang, "en");
  COR_CHECK_STR(corNgsild.join, "flat");
  COR_CHECK_INT(corNgsild.joinLevel, 2);
  COR_CHECK_INT(corNgsild.splitEntitiesVal, true);
  COR_CHECK_STR(corNgsild.geometryProperty, VOCAB "g");
  COR_CHECK_INT(corNgsild.local, true);
  COR_CHECK_INT(corNgsild.entityMapCreate, true);
  COR_CHECK_INT(corNgsild.entityMapLifetimeNs, 60000000000LL);
  COR_CHECK_STR(corNgsild.datasetIdV[1], "@none");
  COR_CHECK_STR(corNgsild.langPropertiesV[1], VOCAB "m");
  COR_CHECK_STR(corNgsild.pickV[1], VOCAB "a");
  COR_CHECK_STR(corNgsild.omitV[0], VOCAB "c");
  COR_CHECK_STR(corNgsild.timerel, "after");
  COR_CHECK_INT(corNgsild.timeAtNs, 1609459200000000000LL);
  COR_CHECK_INT(corNgsild.lastN, 5);
  COR_CHECK_INT(corNgsild.firstN, 3);
  COR_CHECK_INT(corNgsild.offsetN, 1);
  COR_CHECK_STR(corNgsild.aggrMethodsV[1], "max");
  COR_CHECK_STR(corNgsild.timeproperty, "createdAt");
  COR_CHECK_STR(corNgsild.geometry, "Point");
  COR_CHECK_STR(corNgsild.coordinates, "[1,2.5]");
  COR_CHECK_STR(corNgsild.geoproperty, VOCAB "h");
  COR_CHECK_INT(corNgsild.orderByCount, 2);

  accepted("'attrs': ['a', 'b'], 'createEntityMap': false, 'splitEntities': false");
  COR_CHECK_STR(corNgsild.attrsV[1], VOCAB "b");
  COR_CHECK_INT(corNgsild.entityMapCreate, false);
  accepted("");
  accepted("'@context': 'http://a.b/c'");
}


COR_TEST(oneSelector)
{
  accepted("'entities': [{'type': 'T', 'id': 'urn:a:1', 'idPattern': 'x'}]");
  COR_CHECK_STR(corNgsild.idV[0], "urn:a:1");
  COR_CHECK(corNgsild.idPattern == NULL);                                             // "id takes precedence over idPattern"
  COR_CHECK_STR(corNgsild.typeV[0], VOCAB "T");
  COR_CHECK_INT(corNgsild.selectorCount, 0);

  accepted("'entities': [{'type': '*', 'id': ['urn:a:1', 'urn:a:2']}]");
  COR_CHECK_STR(corNgsild.idV[1], "urn:a:2");
  COR_CHECK(corNgsild.type == NULL);
  COR_CHECK_INT(corNgsild.local, true);                                               // "*": "implying local scope"

  accepted("'entities': [{'type': 'T', 'idPattern': '^urn'}]");
  COR_CHECK_STR(corNgsild.idPattern, "^urn");
}


COR_TEST(severalSelectors)
{
  accepted("'entities': [{'type': 'T'}, {'type': '(A;B),C'}]");
  COR_CHECK_INT(corNgsild.typeExpr->groupCount, 3);
  COR_CHECK_INT(corNgsild.selectorCount, 0);

  accepted("'entities': [{'type': 'T', 'id': ['urn:a:1', 'urn:a:2']}, {'type': 'U', 'idPattern': '^urn:b'}, {'type': 'V', 'id': 'urn:c:1'}, {'type': 'W'}]");
  COR_CHECK_INT(corNgsild.selectorCount, 4);
  COR_CHECK_STR(corNgsild.selectorV[0].idV[1], "urn:a:2");
  COR_CHECK(corNgsild.selectorV[0].idV[2] == NULL);
  COR_CHECK_STR(corNgsild.selectorV[0].typeExpr->groupV[0].typeV[0], VOCAB "T");
  COR_CHECK_STR(corNgsild.selectorV[1].idPattern, "^urn:b");
  COR_CHECK_STR(corNgsild.selectorV[2].idV[0], "urn:c:1");
  COR_CHECK(corNgsild.selectorV[3].idV == NULL);
  COR_CHECK(corNgsild.typeExpr != NULL);
  COR_CHECK_INT(corNgsild.local, false);

  accepted("'entities': [{'type': '*', 'id': 'urn:a:1'}, {'type': 'U'}]");
  COR_CHECK(corNgsild.selectorV[0].typeExpr == NULL);
  COR_CHECK(corNgsild.typeExpr == NULL);
  COR_CHECK_INT(corNgsild.local, true);
  ldEntitySelectorsRequestRelease();
  COR_CHECK_INT(corNgsild.selectorCount, 0);

  refused("'entities': [{'type': 'T', 'idPattern': '['}, {'type': 'U'}]", "Invalid idPattern", "not a valid regex");
  refused("'entities': [{'type': '*', 'id': 'urn:a:1'}, {'type': '(A'}]", NULL, "");
}


COR_TEST(entitiesRefused)
{
  refused("'entities': {'type': 'T'}",                       "Not a JSON Array",        "entities");
  refused("'entities': []",                                  "Empty Array",             "entities");
  refused("'entities': ['T']",                               "Not a JSON Object",       "entities array member");
  refused("'entities': [{'id': 'urn:a:1'}]",                 "Mandatory field missing", "type");
  refused("'entities': [{'type': 'T', 'id': 'abc'}]",        NULL,                      "abc");
  refused("'entities': [{'type': 'T', 'id': 5}]",            "Invalid JSON type",       "id");
  refused("'entities': [{'type': 'T', 'id': []}]",           "Empty Array",             "id");
  refused("'entities': [{'type': 'T', 'id': ['urn:a:1', 5]}]", "Invalid Entity id",     "a URI or an array of URIs");
  refused("'entities': [{'type': 'T', 'id': ['urn:a:1', 'b']}]", NULL,                  "'b'");
  refused("'entities': [{'type': 'T', 'foo': 1}]",           "Invalid field for query", "foo");
  refused("'entities': [{'type': ['T']}]",                   "Not a JSON String",       "type");
  refused("'entities': [{'type': 'T', 'idPattern': '['}]",   "Invalid idPattern",       "not a valid regex");
}


COR_TEST(membersRefused)
{
  refused("'foo': 1",                         "Invalid field for query",  "foo");
  refused("'q': 5",                           "Not a JSON String",        "q");
  refused("'q': ''",                          "Empty String",             "q");
  refused("'q': 'a=5'",                       NULL,                       "unrecognized operator");
  refused("'scopeQ': '/a//b'",                NULL,                       "");
  refused("'local': 'true'",                  "Not a JSON Boolean",       "local");
  refused("'geoQ': 'x'",                      "Not a JSON Object",        "geoQ");
  refused("'geoQ': {}",                       "Empty Object",             "geoQ");
  refused("'joinLevel': 'x'",                 "Invalid JSON type",        "joinLevel");
  refused("'joinLevel': 0",                   NULL,                       "'joinLevel' must be a positive integer");
  refused("'attrs': [5]",                     "Not a JSON String",        "attrs array member");
  refused("'attrs': ['']",                    "Empty String",             "attrs array member");
  refused("'attrs': ['a'], 'pick': ['b']",    "Invalid request",          "'attrs' cannot be combined");
  refused("'attrs': ['a'], 'omit': ['b']",    "Invalid request",          "'attrs' cannot be combined");
  refused("'datasetId': [5]",                 "Not a JSON String",        "datasetId array member");
  refused("'datasetId': ['x']",               NULL,                       "'x'");
  refused("'expandValues': [5]",              NULL,                       "expandValues");
  refused("'jsonKeys': []",                   NULL,                       "jsonKeys");
  refused("'temporalQ': {'aggrMethods': [5]}", NULL,                      "aggrMethods");
  refused("'temporalQ': {'timerel': 'x'}",    NULL,                       "timerel must be");
  refused("'timeAt': '2021-01-01T00:00:00Z'", "Invalid field for query",  "timeAt");
  refused("'geoQ': {'geometry': 'Point', 'coordinates': [1,2]}",                        "Mandatory field missing", "georel");
  refused("'geoQ': {'geometry': 'Point', 'coordinates': [1,2], 'georel': 'x'}",         NULL, "");
  refused("'geoQ': {'geometry': 'Point', 'coordinates': [1,2], 'georel': 'within', 'x': 1}", "Invalid field for query", "x");
}


// -----------------------------------------------------------------------------
//
// § 5.2.6.7.5 OrderingParams: the URL's orderBy, collation, orderGeometry and orderFrom
//
COR_TEST(ordering)
{
  accepted("'ordering': {'orderBy': ['a;desc', 'b[c.d]', 'id', 'e.f;dist-asc'], 'collation': 'und-u-kn', 'geometry': 'LineString', 'coordinates': [[1, 2.5], [3, 4]]}");
  COR_CHECK_INT(corNgsild.orderByCount, 4);
  COR_CHECK_STR(corNgsild.orderByV[0].attrName, VOCAB "a");
  COR_CHECK_INT(corNgsild.orderByV[0].dir, LdOrderDesc);
  COR_CHECK_INT(corNgsild.orderByV[0].byDistance, false);
  COR_CHECK_STR(corNgsild.orderByV[1].pathSegV[0], VOCAB "b");
  COR_CHECK_INT(corNgsild.orderByV[1].dir, LdOrderAsc);
  COR_CHECK_INT(corNgsild.orderByV[1].valuePathN, 2);
  COR_CHECK_STR(corNgsild.orderByV[2].attrName, "id");
  COR_CHECK_INT(corNgsild.orderByV[3].pathSegN, 2);
  COR_CHECK_INT(corNgsild.orderByV[3].byDistance, true);
  COR_CHECK_STR(corNgsild.collation, "und-u-kn");
  COR_CHECK_STR(corNgsild.orderGeometry, "LineString");
  COR_CHECK_STR(corNgsild.orderFrom, "[[1,2.5],[3,4]]");

  accepted("'ordering': {'orderBy': ['a']}");
  COR_CHECK_INT(corNgsild.orderByCount, 1);
  COR_CHECK(corNgsild.collation == NULL);
  COR_CHECK(corNgsild.orderGeometry == NULL);
  COR_CHECK(corNgsild.orderFrom == NULL);

  refused("'ordering': 'a'",                                            "Not a JSON Object",       "ordering");
  refused("'ordering': {}",                                             "Empty Object",            "ordering");
  refused("'ordering': {'collation': 'sv'}",                            "Mandatory field missing", "orderBy");
  refused("'ordering': {'orderBy': 'a'}",                               "Not a JSON Array",        "orderBy");
  refused("'ordering': {'orderBy': []}",                                "Empty Array",             "orderBy");
  refused("'ordering': {'orderBy': [5]}",                               "Not a JSON String",       "ordering.orderBy array member");
  refused("'ordering': {'orderBy': ['']}",                              "Empty String",            "ordering.orderBy array member");
  refused("'ordering': {'orderBy': ['a,b']}",                           "Invalid orderBy",         "'a,b'");
  refused("'ordering': {'orderBy': ['a;up']}",                          "Invalid orderBy",         "direction 'up'");
  refused("'ordering': {'orderBy': ['a[b']}",                           "Invalid orderBy",         "malformed trailing path");
  refused("'ordering': {'orderBy': ['a'], 'collation': '!invalid!'}",   "Invalid collation",       "!invalid!");
  refused("'ordering': {'orderBy': ['a'], 'collation': 'abcdefghij'}",  "Invalid collation",       "abcdefghij");
  refused("'ordering': {'orderBy': ['a'], 'collation': 5}",             "Not a JSON String",       "collation");
  refused("'ordering': {'orderBy': ['a'], 'geometry': 'GeometryCollection'}", "Invalid orderBy",   "GeometryCollection");
  refused("'ordering': {'orderBy': ['a'], 'coordinates': '[1,2]'}",     "Not a JSON Array",        "coordinates");
  refused("'ordering': {'orderBy': ['a'], 'x': 1}",                     "Invalid field for query", "x");
}


// -----------------------------------------------------------------------------
//
// § 5.2.6.7.6 AggregationParams: the URL's aggrMethods and aggrPeriodDuration
//
COR_TEST(aggrParams)
{
  accepted("'aggrParams': {'aggrMethods': 'min,max', 'aggrPeriodDuration': 'PT1H'}");
  COR_CHECK_STR(corNgsild.aggrMethodsV[0], "min");
  COR_CHECK_STR(corNgsild.aggrMethodsV[1], "max");
  COR_CHECK_STR(corNgsild.aggrPeriodDuration, "PT1H");

  accepted("'aggrParams': {'aggrMethods': ['min', 'max']}");
  COR_CHECK_STR(corNgsild.aggrMethodsV[1], "max");
  COR_CHECK(corNgsild.aggrPeriodDuration == NULL);

  refused("'aggrParams': 'min'",                                                "Not a JSON Object",       "aggrParams");
  refused("'aggrParams': {'aggrPeriodDuration': 'PT1H'}",                       "Mandatory field missing", "aggrMethods");
  refused("'aggrParams': {'aggrMethods': [5]}",                                 NULL,                      "aggrMethods");
  refused("'aggrParams': {'aggrMethods': 'min', 'aggrPeriodDuration': 'x'}",    "Invalid temporal query",  "'x'");
  refused("'aggrParams': {'aggrMethods': 'min', 'x': 1}",                       "Invalid field for query", "x");
}


COR_TEST(aQueryObject)
{
  testRequest("/ngsi-ld/v1/entityOperations/query");
  COR_CHECK_INT(ldQueryBodyCheck(), true);                                            // no body: not refused here
  testExpanded("['type']");
  COR_CHECK_INT(ldQueryBodyCheck(), false);
  testRejected(400, LD_ERROR_BAD_REQUEST_DATA, "must be a JSON object");
  testExpanded("{'q': 'a'}");
  COR_CHECK_INT(ldQueryBodyCheck(), false);
  testBad("type");
  testExpanded("{'type': 'Entity'}");
  COR_CHECK_INT(ldQueryBodyCheck(), false);
  testBad("'Query'");

  // the body of an EntityMap's creation is taken without ldQueryBodyCheck
  static const char* badV[] = { "['type']", "{'q': 'a'}", "{'type': 'Entity'}", "{'type': ['Query', 'x']}" };
  for (unsigned int ix = 0; ix < sizeof(badV) / sizeof(badV[0]); ix++)
  {
    COR_CHECK_INT(ldQueryBodyToParams(testExpanded(badV[ix])), false);
    testBad("Query");
  }
  COR_CHECK_INT(ldQueryBodyToParams(NULL), false);
  testBad("Query");
}


COR_TEST(timepointQuery)
{
  service.ldOp = LdOpQueryEntityTimepoint;
  accepted("'timeAt': '2021-01-01T00:00:00Z'");
  COR_CHECK_INT(corNgsild.timeAtNs, 1609459200000000000LL);
  refused("'timeAt': '2021-01-01T00:00:00Z', 'temporalQ': {'timerel': 'after'}", "Invalid field for query", "temporalQ");
  service.ldOp = 0;
}


// -----------------------------------------------------------------------------
//
// § 5.2.6.7.2, coordinates: "JSON Array or String"
//
COR_TEST(coordinatesAsAString)
{
  accepted("'geoQ': {'georel': 'within', 'geometry': 'Point', 'coordinates': '[1,2]'}");
  COR_CHECK_STR(corNgsild.coordinates, "[1,2]");
}


COR_TEST(containedBy)
{
  accepted("'containedBy': ['urn:a:1', 'urn:a:2']");
  COR_CHECK_INT(corNgsild.containedByCount, 2);
  COR_CHECK((corNgsild.containedByV != NULL) && (strcmp(corNgsild.containedByV[1], "urn:a:2") == 0));
  refused("'containedBy': [5]", "Not a JSON String", "containedBy array member");
}


COR_TEST(namesAreStrings)
{
  refused("'pick': ['a', 5]", "Not a JSON String", "pick array member");
  refused("'omit': [5]",      "Not a JSON String", "omit array member");
  refused("'pick': ['']",     "Empty String",      "pick array member");
}


COR_TEST(wholeNumbers)
{
  refused("'joinLevel': 1.5",            NULL, "'joinLevel' must be a positive integer (got '1.5')");
  refused("'temporalQ': {'lastN': 2.5}", NULL, "'lastN' must be a positive integer (got '2.5')");
  accepted("'joinLevel': 2.0");
  COR_CHECK_INT(corNgsild.joinLevel, 2);
}
