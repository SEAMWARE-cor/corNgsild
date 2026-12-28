//
// FILE            ldCheckRegistrationTest.c
//
// AUTHOR          Ken Zangelin
//
// Copyright 2026 Seamware
// SPDX-License-Identifier: Apache-2.0
//
// Context Source Registrations: TS 104-175 § 5.2.6.5.3, EntityInfo § 5.2.6.6.2, RegistrationInfo § 5.2.6.6.5,
//                               RegistrationManagementInfo § 5.2.6.6.6, contextSourceInfo § 9.5.2, operations § 9.2, exclusive § 9.3.3
//
#include "corTree/corTreeLookup.h"          // corTreeLookup

#include "corNgsild/ldCheckRegistration.h"  // ldCheckRegistration

#include "testNgsild.A.h"                   // test*



static CorNode* regP;                       // the registration of the last check


// -----------------------------------------------------------------------------
//
// check - NULL if the registration is accepted, else the detail of the 400
//
static const char* check(LdOp op, bool merged, const char* json)
{
  static char detail[sizeof(corRest.out.problemDetail)];

  if (testStateUsed == 0)
    testRequest("/");
  regP = testTree(json);

  if (ldCheckRegistration(regP, op, merged, &corRest.kalloc) == true)
  {
    testAccepted();
    return NULL;
  }

  COR_CHECK_INT(corRest.out.httpStatusCode, 400);
  COR_CHECK_STR(corRest.out.problemType, LD_ERROR_BAD_REQUEST_DATA);
  snprintf(detail, sizeof(detail), "%s", corRest.out.problemDetail);
  testProblemClear();
  return detail;
}

#define CREATE(json)  check(LdOpCreateRegistration, false, json)
#define UPDATE(json)  check(LdOpUpdateRegistration, false, json)
#define MERGED(json)  check(LdOpCreateRegistration, true,  json)

#define INFO          "'information': [{'entities': [{'type': 'Room'}]}]"
#define END           "'endpoint': 'http://a.b/c'"
#define REG(more)     "{" INFO ", " END ", " more "}"
#define INF(info)     "{'information': " info ", " END "}"
#define ENTI(info)    INF("[{'entities': " info "}]")

// The text is in the detail
#define HAS(got, text)  do { const char* d = got; if ((d == NULL) || (strstr(d, text) == NULL)) printf("  '%s'\n", (d != NULL) ? d : "accepted"); COR_CHECK((d != NULL) && (strstr(d, text) != NULL)); } while (0)


COR_TEST(accepted)
{
  COR_CHECK_STR(CREATE("{" INFO ", " END "}"), NULL);
  COR_CHECK_STR(CREATE(REG("'id': 'urn:r:1', 'type': 'ContextSourceRegistration', 'mode': 'redirect', 'description': 'd', 'registrationName': 'n', 'contextSourceAlias': 'a',"
                           "'tenant': 't1', 'scope': '/a/b', 'refreshRate': 'PT5M', 'expiresAt': '2036-01-01T00:00:00Z', 'datasetId': ['urn:d:1', '@none'],"
                           "'contextSourceInfo': [{'key': 'X-Site', 'value': 'urn:ngsi-ld:request'}, {'key': 'accept', 'value': 'application/json'},"
                           "{'key': 'contentType', 'value': 'application/ld+json'}, {'key': 'ngsildConformance', 'value': '1.6'}, {'key': 'jsonldContext', 'value': 'http://a.b/c'}],"
                           "'observationInterval': {'startAt': '2026-01-01T00:00:00Z', 'endAt': '2026-01-02T00:00:00Z'}, 'managementInterval': {'startAt': '2026-01-01T00:00:00Z'},"
                           "'management': {'cacheDuration': 'P1DT2H', 'timeout': 0.5, 'cooldown': 10, 'localOnly': true}, 'operations': ['federationOps', 'createEntity'],"
                           "'location': {'type': 'Point', 'coordinates': [1, 2]}, 'observationSpace': {'type': 'Polygon', 'coordinates': [[[0,0],[4,0],[4,4],[0,0]]]},"
                           "'operationSpace': {'type': 'Point', 'coordinates': [1, 2, 3]}")), NULL);
  COR_CHECK_STR(CREATE(REG("'expiresAt': '2261-12-31T23:59:59Z'")), NULL);
  COR_CHECK_STR(CREATE(REG("'scope': ['/a', 'b/c_1']")), NULL);
  COR_CHECK_STR(CREATE(REG("'mode': 'inclusive'")), NULL);
  COR_CHECK_STR(CREATE(INF("[{'attributeNames': ['p']}, {'entities': [{'type': ['A', 'B'], 'id': 'urn:e:1'}, {'type': 'C', 'idPattern': '^a.*'}], 'attributeNames': ['q', 'r']}]")), NULL);
}


COR_TEST(mandatory)
{
  COR_CHECK_STR(CREATE("[]"), "Registration payload must be a JSON object");
  COR_CHECK_STR(CREATE("{" END "}"), "Registration 'information' is mandatory for create");
  COR_CHECK_STR(CREATE("{" INFO "}"), "Registration 'endpoint' is mandatory for create");
  COR_CHECK_STR(MERGED("{" INFO "}"), "Registration 'endpoint' is mandatory for create");
  COR_CHECK_STR(UPDATE("{'description': 'd'}"), NULL);
  COR_CHECK_STR(CREATE("{" INFO ", 'endpoint': 5}"), "Registration 'endpoint' must be a URI string");
  HAS(CREATE("{" INFO ", 'endpoint': 'nouri'}"), "Not a valid URI");
  HAS(CREATE("{" INFO ", 'endpoint': 'https://me:pw@a.b'}"), "an http(s) URI has no user information");
}


// "implementations shall ignore them", and a GET gives them
COR_TEST(readOnly)
{
  static const char* memberV[] = { "status", "lastFailure", "lastSuccess", "timesFailed", "timesSent", "createdAt", "modifiedAt" };

  COR_CHECK_STR(CREATE(REG("'status': 'ok', 'lastFailure': 1, 'lastSuccess': 1, 'timesFailed': 1, 'timesSent': 1, 'createdAt': 1, 'modifiedAt': 1")), NULL);
  for (int ix = 0; ix < 7; ix++)
    COR_CHECK(corTreeLookup(regP, memberV[ix]) == NULL);

  COR_CHECK_STR(MERGED(REG("'status': 'ok', 'timesSent': 7")), NULL);
  COR_CHECK_INT(corTreeLookup(regP, "timesSent")->value.i, 7);
}


COR_TEST(nulls)
{
  HAS(CREATE(REG("'description': 'urn:ngsi-ld:null'")), "'urn:ngsi-ld:null' is not allowed as a first-level value in Create Registration (field: 'description')");
  HAS(UPDATE("{'description': null}"), "JSON null is not allowed in NGSI-LD; use the 'urn:ngsi-ld:null' delete-marker (field: 'description')");
  COR_CHECK_STR(UPDATE("{'information': 'urn:ngsi-ld:null'}"), "'information' is mandatory and cannot be deleted");
  COR_CHECK_STR(UPDATE("{'endpoint': 'urn:ngsi-ld:null'}"), "'endpoint' is mandatory and cannot be deleted");
  COR_CHECK_STR(UPDATE("{'scope': 'urn:ngsi-ld:null'}"), NULL);
  COR_CHECK_INT(corTreeLookup(regP, "scope")->type, CorNull);
}


COR_TEST(information)
{
  COR_CHECK_STR(CREATE(INF("5")), "'information' must be a JSON array");
  COR_CHECK_STR(CREATE(INF("[]")), "'information' must have at least one element");
  COR_CHECK_STR(CREATE(INF("[5]")), "'information' items must be JSON objects");
  HAS(CREATE(INF("[{'entities': [{'type': 'A'}], 'more': 1}]")), "'information[]' element has unknown member 'more'");
  COR_CHECK_STR(CREATE(INF("[{}]")), "'information' element must have at least one of 'entities', 'attributeNames'");
  HAS(CREATE(INF("[{'attributeNames': ['a'], 'propertyNames': ['b']}]")), "not both");
  HAS(CREATE(INF("[{'attributeNames': ['a'], 'relationshipNames': ['b']}]")), "not both");
  COR_CHECK_STR(CREATE(INF("[{'entities': 5}]")), "'information[].entities' must be an array");
  COR_CHECK_STR(CREATE(INF("[{'entities': []}]")), "'information[].entities' must not be empty");

  static const char* nameV[] = { "attributeNames", "propertyNames", "relationshipNames" };
  for (int ix = 0; ix < 3; ix++)
  {
    char json[256];
    char want[128];

    snprintf(json, sizeof(json), INF("[{'%s': 'a'}]"), nameV[ix]);
    snprintf(want, sizeof(want), "'%s' must be an array of strings", nameV[ix]);
    COR_CHECK_STR(CREATE(json), want);
    snprintf(json, sizeof(json), INF("[{'%s': []}]"), nameV[ix]);
    snprintf(want, sizeof(want), "'information[].%s' must not be empty", nameV[ix]);
    COR_CHECK_STR(CREATE(json), want);
    snprintf(want, sizeof(want), "'%s' items must be non-empty strings", nameV[ix]);
    snprintf(json, sizeof(json), INF("[{'%s': ['a', '']}]"), nameV[ix]);
    COR_CHECK_STR(CREATE(json), want);
    snprintf(json, sizeof(json), INF("[{'%s': [5]}]"), nameV[ix]);
    COR_CHECK_STR(CREATE(json), want);
  }
}


COR_TEST(entityInfo)
{
  COR_CHECK_STR(CREATE(ENTI("[5]")), "'information[].entities[]' items must be JSON objects");
  HAS(CREATE(ENTI("[{'type': 'A', 'more': 1}]")), "'entities[]' item has unknown member 'more'");
  COR_CHECK_STR(CREATE(ENTI("[{'id': 'urn:e:1'}]")), "'entities[].type' is mandatory");
  COR_CHECK_STR(CREATE(ENTI("[{'type': ''}]")), "'entities[].type' must not be empty");
  COR_CHECK_STR(CREATE(ENTI("[{'type': []}]")), "'entities[].type' array must not be empty");
  COR_CHECK_STR(CREATE(ENTI("[{'type': ['A', 5]}]")), "'entities[].type' array items must be strings");
  COR_CHECK_STR(CREATE(ENTI("[{'type': ['A', '']}]")), "'entities[].type' must not be empty");
  COR_CHECK_STR(CREATE(ENTI("[{'type': 5}]")), "'entities[].type' must be a string or array of strings");
  COR_CHECK_STR(CREATE(ENTI("[{'type': 'A', 'id': 5}]")), "'entities[].id' must be a URI string");
  HAS(CREATE(ENTI("[{'type': 'A', 'id': 'nouri'}]")), "Not a valid URI");
  COR_CHECK_STR(CREATE(ENTI("[{'type': 'A', 'idPattern': 5}]")), "'entities[].idPattern' must be a regex string");
  COR_CHECK_STR(CREATE(ENTI("[{'type': 'A', 'idPattern': ''}]")), "'entities[].idPattern' must not be empty");
  HAS(CREATE(ENTI("[{'type': 'A', 'idPattern': '['}]")), "'entities[].idPattern' is not a valid regular expression: ");
}


// "propertyNames ... Deprecated: the field is included in attributeNames"
COR_TEST(oldNames)
{
  static const char* infoV[] = { "{'propertyNames': ['a', 'b'], 'relationshipNames': ['c', 'd']}", "{'relationshipNames': ['c', 'd'], 'propertyNames': ['a', 'b']}" };

  for (int ix = 0; ix < 2; ix++)
  {
    char json[256];

    snprintf(json, sizeof(json), INF("[{'attributeNames': ['x']}, %s]"), infoV[ix]);
    COR_CHECK_STR(CREATE(json), NULL);

    CorNode* infoP  = corTreeLookup(regP, "information")->value.tail;
    CorNode* namesP = corTreeLookup(infoP, "attributeNames");
    int      n      = 0;

    COR_CHECK(corTreeLookup(infoP, "propertyNames") == NULL);
    COR_CHECK(corTreeLookup(infoP, "relationshipNames") == NULL);
    for (CorNode* nameP = namesP->value.head; nameP != NULL; nameP = nameP->next)
    {
      COR_CHECK_INT(nameP->value.s[0], 'a' + n);
      ++n;
    }
    COR_CHECK_INT(n, 4);
  }

  COR_CHECK_STR(CREATE(INF("[{'relationshipNames': ['r']}]")), NULL);
  COR_CHECK_STR(corTreeLookup(corTreeLookup(regP, "information")->value.head, "attributeNames")->value.head->value.s, "r");
}


COR_TEST(modes)
{
  COR_CHECK_STR(CREATE(REG("'mode': 5")), "Registration 'mode' must be a string");
  COR_CHECK_STR(CREATE(REG("'mode': 'shared'")), "Registration 'mode' must be one of: inclusive, exclusive, redirect, auxiliary (got 'shared')");

#define EXCL(info)  CREATE("{'mode': 'exclusive', " END ", 'information': [" info "]}")
  COR_CHECK_STR(EXCL("{'entities': [{'type': 'A', 'id': 'urn:e:1'}], 'attributeNames': ['p']}"), NULL);
  COR_CHECK_STR(EXCL("{'entities': [{'type': 'A', 'id': 'urn:e:1'}], 'propertyNames': ['p']}"), NULL);
  HAS(EXCL("{'attributeNames': ['p']}"), "to carry 'entities[]'");
  HAS(EXCL("{'entities': [{'type': 'A'}], 'attributeNames': ['p']}"), "must specify a specific 'id'");
  HAS(EXCL("{'entities': [{'type': 'A', 'idPattern': 'a', 'id': 'urn:e:1'}], 'attributeNames': ['p']}"), "must specify a specific 'id'");
  HAS(EXCL("{'entities': [{'type': 'A', 'id': 'urn:e:1'}]}"), "must declare 'attributeNames'");
}


COR_TEST(operations)
{
  static const char* nameV[] =
  {
    "createEntity", "updateEntity", "appendAttrs", "updateAttrs", "deleteAttrs", "deleteEntity", "createBatch", "upsertBatch", "updateBatch", "deleteBatch",
    "upsertTemporal", "appendAttrsTemporal", "deleteAttrsTemporal", "updateAttrInstanceTemporal", "deleteAttrInstanceTemporal", "deleteTemporal", "mergeEntity",
    "replaceEntity", "replaceAttrs", "mergeBatch", "purgeEntity", "retrieveEntity", "queryEntity", "queryBatch", "retrieveTemporal", "queryTemporal",
    "retrieveEntityTypes", "retrieveEntityTypeDetails", "retrieveEntityTypeInfo", "retrieveAttrTypes", "retrieveAttrTypeDetails", "retrieveAttrTypeInfo",
    "createSubscription", "updateSubscription", "retrieveSubscription", "querySubscription", "deleteSubscription",
    "retrieveEntityMap", "updateEntityMap", "deleteEntityMap", "createEntityMapQueryEntity", "retrieveContextSourceIdentity",
    "federationOps", "updateOps", "retrieveOps", "redirectionOps"
  };

  for (unsigned int ix = 0; ix < sizeof(nameV) / sizeof(nameV[0]); ix++)
  {
    char json[256];

    snprintf(json, sizeof(json), REG("'operations': ['%s']"), nameV[ix]);
    COR_CHECK_STR(CREATE(json), NULL);
  }

  COR_CHECK_STR(CREATE(REG("'operations': 'createEntity'")), "'operations' must be an array of strings");
  COR_CHECK_STR(CREATE(REG("'operations': []")), "'operations' array must not be empty");
  COR_CHECK_STR(CREATE(REG("'operations': [5]")), "'operations' items must be strings");
  HAS(CREATE(REG("'operations': ['createEntity', 'createEntityz']")), "unknown operation or operation-group name 'createEntityz'");
  HAS(CREATE(REG("'operations': ['']")), "unknown operation or operation-group name ''");

  COR_CHECK_STR(CREATE(REG("'mode': 'auxiliary', 'operations': ['retrieveOps', 'retrieveEntity', 'queryEntity']")), NULL);
  HAS(CREATE(REG("'mode': 'auxiliary', 'operations': ['queryEntity', 'createEntity']")), "auxiliary registration 'operations' must be one of");
}


COR_TEST(times)
{
  COR_CHECK_STR(CREATE(REG("'expiresAt': 5")), "'expiresAt' must be a DateTime string");
  COR_CHECK_STR(CREATE(REG("'expiresAt': 'soon'")), "'expiresAt' is not a valid ISO 8601 DateTime");
  static const char* pastV[] = { "2020-01-01T00:00:00Z", "1970-01-01T00:00:00Z", "1969-12-31T23:59:59Z", "1900-01-01T00:00:00Z" };
  for (int ix = 0; ix < 4; ix++)
  {
    char json[256];

    snprintf(json, sizeof(json), REG("'expiresAt': '%s'"), pastV[ix]);
    COR_CHECK_STR(CREATE(json), "'expiresAt' must be a DateTime in the future");
    COR_CHECK_STR(MERGED(json), NULL);
    snprintf(json, sizeof(json), "{'expiresAt': '%s'}", pastV[ix]);
    COR_CHECK_STR(UPDATE(json), "'expiresAt' must be a DateTime in the future");
  }

  static const char* memberV[] = { "observationInterval", "managementInterval" };
  static const struct { const char* value; const char* detail; } intervalV[] =
  {
    { "5",                                                                 "'%s' must be a JSON object"                },
    { "{}",                                                                "'%s.startAt' is mandatory"                 },
    { "{'endAt': '2026-01-01T00:00:00Z'}",                                 "'%s.startAt' is mandatory"                 },
    { "{'startAt': 5}",                                                    "'%s.startAt' must be a DateTime string"    },
    { "{'startAt': 'x'}",                                                  "'%s.startAt' is not a valid ISO 8601 DateTime" },
    { "{'startAt': '2026-01-01T00:00:00Z', 'endAt': 5}",                   "'%s.endAt' must be a DateTime string"      },
    { "{'startAt': '2026-01-01T00:00:00Z', 'endAt': 'x'}",                 "'%s.endAt' is not a valid ISO 8601 DateTime" },
    { "{'startAt': '2026-01-01T00:00:00Z', 'endAt': '2026-01-01T00:00:00Z'}", "'%s.endAt' must be after '%s.startAt'"  },
    { "{'startAt': '2026-01-01T00:00:00Z', 'endAt': '1960-01-01T00:00:00Z'}", "'%s.endAt' must be after '%s.startAt'"  },
    { "{'startAt': '1960-01-01T00:00:00Z', 'endAt': '2026-01-01T00:00:00Z'}", NULL                                     }
  };
  for (int ix = 0; ix < 20; ix++)
  {
    char        json[256];
    char        want[256];
    const char* member = memberV[ix % 2];

    snprintf(json, sizeof(json), REG("'%s': %s"), member, intervalV[ix / 2].value);
    if (intervalV[ix / 2].detail == NULL)
      COR_CHECK_STR(CREATE(json), NULL);
    else
    {
      snprintf(want, sizeof(want), intervalV[ix / 2].detail, member, member);
      COR_CHECK_STR(CREATE(json), want);
    }
  }
  COR_CHECK_STR(UPDATE("{'observationInterval': {'endAt': '2026-01-01T00:00:00Z'}, 'managementInterval': {}}"), NULL);
}


COR_TEST(durations)
{
  static const char* okV[]  = { "P1Y", "P1M", "P2W", "P1D", "PT1H", "PT1M", "PT1S", "P1Y2M3DT4H5M6S", "PT0.5S", "PT0,5S", "P0D", "P1Y3D", "PT36H", "P0.5Y" };
  static const char* badV[] = { "", "P", "PT", "P1", "1D", "p1D", "P1H", "PT1D", "P1DT", "P1DT1", "PD", "P-1D", "P1.D", "P.5D", "P1DT1HT1M", "P1D ", "5 minutes", "PT1Y",
                                "P1D1Y", "P1D2D", "PT5S5M", "PT1M1M", "P1.5Y2M", "PT0.5H10M", "P1D2W" };

  for (unsigned int ix = 0; ix < sizeof(okV) / sizeof(okV[0]); ix++)
  {
    char json[256];

    snprintf(json, sizeof(json), REG("'refreshRate': '%s', 'management': {'cacheDuration': '%s'}"), okV[ix], okV[ix]);
    COR_CHECK_STR(CREATE(json), NULL);
  }
  for (unsigned int ix = 0; ix < sizeof(badV) / sizeof(badV[0]); ix++)
  {
    char json[256];

    snprintf(json, sizeof(json), REG("'refreshRate': '%s'"), badV[ix]);
    HAS(CREATE(json), "'refreshRate' must be an ISO 8601 duration string");
    snprintf(json, sizeof(json), REG("'management': {'cacheDuration': '%s'}"), badV[ix]);
    HAS(CREATE(json), "'management.cacheDuration' must be an ISO 8601 duration string");
  }
  COR_CHECK_STR(CREATE(REG("'refreshRate': 5")), "'refreshRate' must be a string");
}


COR_TEST(management)
{
#define MGMT(m)  CREATE(REG("'management': " m))
  COR_CHECK_STR(MGMT("5"), "'management' must be a JSON object");
  HAS(MGMT("{'cacheDuration': 5}"), "'management.cacheDuration' must be an ISO 8601 duration string");
  COR_CHECK_STR(MGMT("{'timeout': '5'}"), "'management.timeout' must be a positive number");
  COR_CHECK_STR(MGMT("{'cooldown': true}"), "'management.cooldown' must be a positive number");
  COR_CHECK_STR(MGMT("{'timeout': 0}"), "'management.timeout' must be greater than 0");
  COR_CHECK_STR(MGMT("{'cooldown': -0.5}"), "'management.cooldown' must be greater than 0");
  COR_CHECK_STR(MGMT("{'localOnly': 'true'}"), "'management.localOnly' must be a boolean");
  HAS(MGMT("{'more': 5}"), "'management' has unknown member 'more'");
}


COR_TEST(contextSourceInfo)
{
#define CSI(items)    CREATE(REG("'contextSourceInfo': " items))
#define KV(k, v)      CSI("[{'key': '" k "', 'value': '" v "'}]")
  COR_CHECK_STR(CSI("5"), "'contextSourceInfo' must be an array");
  COR_CHECK_STR(CSI("[5]"), "'contextSourceInfo' items must be {key,value} objects");
  HAS(CSI("[{'key': 'a', 'value': 'b', 'more': 1}]"), "'contextSourceInfo' item has unknown member 'more'");
  COR_CHECK_STR(CSI("[{'value': 'b'}]"), "'contextSourceInfo' item missing 'key'");
  COR_CHECK_STR(CSI("[{'key': 'b'}]"), "'contextSourceInfo' item missing 'value'");
  COR_CHECK_STR(CSI("[{'key': 5, 'value': 'b'}]"), "'contextSourceInfo.key' must be a string");
  COR_CHECK_STR(CSI("[{'key': 'a', 'value': 5}]"), "'contextSourceInfo.value' must be a string");
  COR_CHECK_STR(KV("accept", "text/html"), "contextSourceInfo 'accept' must be 'application/json' or 'application/ld+json'");
  COR_CHECK_STR(KV("contentType", "text/plain"), "contextSourceInfo 'contentType' must be 'application/json' or 'application/ld+json'");
  static const char* badV[] = { "", "1", "1.", "latest", "1.6.1", "v1.6", "-1.6" };
  for (int ix = 0; ix < 7; ix++)
  {
    char json[256];

    snprintf(json, sizeof(json), REG("'contextSourceInfo': [{'key': 'ngsildConformance', 'value': '%s'}]"), badV[ix]);
    COR_CHECK_STR(CREATE(json), "contextSourceInfo 'ngsildConformance' must be a 'major.minor' version");
  }
  COR_CHECK_STR(KV("jsonldContext", "https://a.b/c.jsonld"), NULL);
  COR_CHECK_STR(KV("jsonldContext", ""), "contextSourceInfo 'jsonldContext' must be an http(s) URL");
  COR_CHECK_STR(KV("jsonldContext", "ctx.jsonld"), "contextSourceInfo 'jsonldContext' must be an http(s) URL");
}


COR_TEST(simpleMembers)
{
  static const char* memberV[] = { "description", "registrationName", "contextSourceAlias", "tenant" };

  for (int ix = 0; ix < 4; ix++)
  {
    char json[256];
    char want[128];

    snprintf(json, sizeof(json), REG("'%s': 5"), memberV[ix]);
    snprintf(want, sizeof(want), "'%s' must be a string", memberV[ix]);
    COR_CHECK_STR(CREATE(json), want);
    snprintf(json, sizeof(json), REG("'%s': ''"), memberV[ix]);
    snprintf(want, sizeof(want), "'%s' must not be empty", memberV[ix]);
    COR_CHECK_STR(CREATE(json), want);
  }

  COR_CHECK_STR(CREATE(REG("'datasetId': 'urn:d:1'")), "'datasetId' must be a JSON array");
  COR_CHECK_STR(CREATE(REG("'datasetId': []")), "'datasetId' array must not be empty");
  COR_CHECK_STR(CREATE(REG("'datasetId': [5]")), "'datasetId' items must be strings");
  HAS(CREATE(REG("'datasetId': ['@none', 'nouri']")), "Not a valid URI");

  static const char* geoV[] = { "location", "observationSpace", "operationSpace" };
  for (int ix = 0; ix < 3; ix++)
  {
    char json[256];

    snprintf(json, sizeof(json), REG("'%s': {'type': 'Point', 'coordinates': [1]}"), geoV[ix]);
    HAS(CREATE(json), "GeoJSON");
  }
}


COR_TEST(scopes)
{
  COR_CHECK_STR(CREATE(REG("'scope': '/a/#'")), NULL);
  COR_CHECK_STR(CREATE(REG("'scope': 5")), "'scope' must be a string or array of strings");
  COR_CHECK_STR(CREATE(REG("'scope': ''")), "'scope' must not be empty");
  COR_CHECK_STR(CREATE(REG("'scope': []")), "'scope' array must not be empty");
  COR_CHECK_STR(CREATE(REG("'scope': ['/a', 5]")), "'scope' array items must be non-empty strings");
  COR_CHECK_STR(CREATE(REG("'scope': ['/a', '']")), "'scope' array items must be non-empty strings");
}
