//
// FILE            ldCheckSubscriptionTest.c
//
// AUTHOR          Ken Zangelin
//
// Copyright 2026 Seamware
// SPDX-License-Identifier: Apache-2.0
//
// Subscriptions: TS 104-175 § 5.2.6.5.2, Endpoint § 5.2.6.6.1, EntitySelector § 5.2.6.6.3, GeoParams § 5.2.6.7.2,
//                NotificationParams § 5.2.6.7.3, TemporalParams § 5.2.6.7.4
//
#include "corTree/corTreeLookup.h"          // corTreeLookup

#include "corNgsild/ldCheckSubscription.h"  // ldCheckSubscription, ldSubEntityTypeExprsRelease
#include "corNgsild/ldNotifyTransport.h"    // ldNotifyTransportSet
#include "corNgsild/ldNotifyStream.h"       // ldNotifyStreamSet
#include "corNgsild/ldNotifyV2.h"           // ldNotifyV2Hook, ldNotifyV2CustomCheck, ldSubV2JexlMatch

#include "testNgsild.A.h"                   // test*
#include "mocks.h"                          // callocMock



static CorNode* subP;                       // the subscription of the last check


// -----------------------------------------------------------------------------
//
// check - NULL if the subscription is accepted, else the detail of the 400
//
static const char* check(LdOp op, bool merged, const char* json)
{
  static char detail[sizeof(corRest.out.problemDetail)];
  LdFormat    format = LdFormatUnset;

  if (testStateUsed == 0)
    testRequest("/");
  subP = testTree(json);

  bool ok = ldCheckSubscription(subP, op, merged, &format, &corRest.kalloc);

  ldSubEntityTypeExprsRelease();
  if (ok == true)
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

#define CREATE(json)  check(LdOpCreateSubscription, false, json)
#define UPDATE(json)  check(LdOpUpdateSubscription, false, json)
#define MERGED(json)  check(LdOpCreateSubscription, true,  json)
#define CSR(json)     check(LdOpCreateCsourceSubscription, false, json)

#define ENT           "'entities': [{'type': 'Room'}]"
#define NOTIF         "'notification': {'endpoint': {'uri': 'http://a.b/n'}}"
#define SUB(more)     "{" ENT ", " NOTIF ", " more "}"
#define EP(more)      "{" ENT ", 'notification': {'endpoint': {'uri': 'http://a.b/n', " more "}}}"
#define URI(uri)      "{" ENT ", 'notification': {'endpoint': {'uri': '" uri "'}}}"
#define NP(more)      "{" ENT ", 'notification': {'endpoint': {'uri': 'http://a.b/n'}, " more "}}"
#define ES(entities)  "{'entities': " entities ", " NOTIF "}"

// The text is in the detail
#define HAS(got, text)  do { const char* d = got; if ((d == NULL) || (strstr(d, text) == NULL)) printf("  '%s'\n", (d != NULL) ? d : "accepted"); COR_CHECK((d != NULL) && (strstr(d, text) != NULL)); } while (0)


COR_TEST(accepted)
{
  COR_CHECK_STR(CREATE("{" ENT ", " NOTIF "}"), NULL);
  COR_CHECK_STR(CREATE("{'watchedAttributes': ['p', 'p@urn:d:1'], " NOTIF "}"), NULL);
  COR_CHECK_STR(CREATE(SUB("'id': 'urn:s:1', 'type': 'Subscription', 'subscriptionName': 'n', 'description': 'd', 'watchedAttributes': ['p'],"
                           "'notificationTrigger': ['entityCreated', 'entityUpdated', 'entityDeleted', 'attributeCreated', 'attributeUpdated', 'attributeDeleted'],"
                           "'q': 'p>1', 'csf': 'a==1', 'scopeQ': '/a/#', 'lang': 'en', 'expandValues': 'a,b', 'jsonKeys': ['c', 'd'], 'langProperties': 'e',"
                           "'throttling': 0.5, 'expiresAt': '2036-01-01T00:00:00Z', 'isActive': false, 'localOnly': true, 'splitEntities': false, 'oneshot': true,"
                           "'datasetId': ['urn:d:1', '@none'], 'jsonldContext': 'https://a.b/c.jsonld', 'ngsildConformance': '1.6', 'whatever': 5,"
                           "'geoQ': {'geometry': 'Point', 'coordinates': [1, 2], 'georel': 'near;maxDistance==10', 'geoproperty': 'location'}")), NULL);
  COR_CHECK_STR(CREATE(SUB("'timeInterval': 0.5")), NULL);
  COR_CHECK_STR(CREATE(SUB("'timeInterval': 5, 'oneshot': false, 'scopeQ': ''")), NULL);
  COR_CHECK_STR(CREATE(SUB("'jsonldContext': 'http://a.b/c.jsonld'")), NULL);
  COR_CHECK_STR(CREATE(ES("[{'type': 'Room|Hall', 'id': 'urn:e:1', 'idPattern': '^urn:.*'}, {'type': '*'}]")), NULL);
  COR_CHECK_STR(CREATE(NP("'attributes': ['p'], 'format': 'keyValues', 'showChanges': false, 'sysAttrs': true, 'join': 'flat', 'joinLevel': 2")), NULL);
  COR_CHECK_STR(CREATE(NP("'pick': ['id', 'p'], 'omit': ['r'], 'format': 'concise', 'showChanges': true, 'join': 'inline'")), NULL);
  COR_CHECK_STR(CREATE(NP("'join': '@none'")), NULL);
  COR_CHECK_STR(CREATE(EP("'accept': 'application/ld+json', 'timeout': 0.5, 'cooldown': 10")), NULL);
  COR_CHECK_STR(CREATE("{" ENT ", 'notification': {'geometryProperty': 'entrance', 'endpoint': {'uri': 'https://a.b/n', 'accept': 'application/geo+json'}}}"), NULL);
}


COR_TEST(theFormatIsHandedOut)
{
  static const struct { const char* json; LdFormat format; } fV[] =
  {
    { NP("'sysAttrs': false"),       LdFormatNone       },
    { NP("'format': 'normalized'"),  LdFormatNormalized },
    { NP("'format': 'concise'"),     LdFormatConcise    },
    { NP("'format': 'simplified'"),  LdFormatSimplified },
    { NP("'format': 'keyValues'"),   LdFormatSimplified }
  };

  testRequest("/");
  for (unsigned int ix = 0; ix < sizeof(fV) / sizeof(fV[0]); ix++)
  {
    LdFormat format = LdFormatUnset;

    COR_CHECK_INT(ldCheckSubscription(testTree(fV[ix].json), LdOpCreateSubscription, false, &format, &corRest.kalloc), true);
    COR_CHECK_INT(format, fV[ix].format);
    COR_CHECK_INT(ldCheckSubscription(testTree(fV[ix].json), LdOpCreateSubscription, false, NULL, &corRest.kalloc), true);
  }
  ldSubEntityTypeExprsRelease();
}


COR_TEST(mandatory)
{
  COR_CHECK_STR(CREATE("[]"), "Subscription payload must be a JSON object");
  COR_CHECK_STR(CREATE("{" NOTIF "}"), "Subscription must have 'entities' or 'watchedAttributes'");
  COR_CHECK_STR(MERGED("{" NOTIF "}"), "Subscription must have 'entities' or 'watchedAttributes'");
  COR_CHECK_STR(CREATE("{" ENT "}"), "Subscription::notification");
  COR_CHECK_STR(CREATE("{" ENT ", 'notification': {'format': 'concise'}}"), "'notification.endpoint' is mandatory");
  COR_CHECK_STR(CREATE("{" ENT ", 'notification': {'endpoint': {'accept': 'application/json'}}}"), "'notification.endpoint.uri' is mandatory");
  COR_CHECK_STR(CREATE("{" ENT ", 'notification': 5}"), "'notification' must be a JSON object");
  COR_CHECK_STR(CREATE("{" ENT ", 'notification': {}}"), "'notification' must not be empty");
  COR_CHECK_STR(CREATE("{" ENT ", 'notification': {'endpoint': 5}}"), "'notification.endpoint' must be a JSON object");
  COR_CHECK_STR(CREATE("{" ENT ", 'notification': {'endpoint': {}}}"), "'notification.endpoint' must not be empty");

  // The fragment of an update has what changes
  COR_CHECK_STR(UPDATE("{'isActive': true}"), NULL);
  COR_CHECK_STR(UPDATE("{'notification': {'format': 'concise'}}"), NULL);
  COR_CHECK_STR(UPDATE("{'notification': {'endpoint': {'accept': 'application/json'}}}"), NULL);
  COR_CHECK_STR(UPDATE("{'geoQ': {'georel': 'within'}}"), NULL);
  COR_CHECK_STR(UPDATE("{'expiresAt': '2020-01-01T00:00:00Z'}"), NULL);
}


COR_TEST(twice)
{
  static const char* memberV[] =
  {
    "'type': 1", "'id': 1", "'entities': 1", "'watchedAttributes': 1", "'timeInterval': 1", "'notification': 1", "'throttling': 1", "'expiresAt': 1", "'isActive': 1",
    "'notificationTrigger': []", "'oneshot': true", "'q': 1", "'csf': 1", "'lang': 1", "'localOnly': 1", "'splitEntities': 1", "'temporalQ': 1", "'expandValues': 1",
    "'langProperties': 1", "'jsonKeys': 1", "'geoQ': 1", "'scopeQ': 1", "'subscriptionName': 1", "'description': 1", "'x-ngsiv2-notifyOn': 'change'",
    "'x-ngsiv2-maxFailsLimit': 1"
  };

  for (unsigned int ix = 0; ix < sizeof(memberV) / sizeof(memberV[0]); ix++)
  {
    char json[256];
    char name[64];

    snprintf(json, sizeof(json), "{%s, %s}", memberV[ix], memberV[ix]);
    snprintf(name, sizeof(name), "%s", &memberV[ix][1]);
    *strchr(name, '\'') = 0;
    COR_CHECK_STR(UPDATE(json), name);
  }

  COR_CHECK_STR(UPDATE("{'notification': {'endpoint': 1, 'endpoint': 1}}"),                     "notification.endpoint");
  COR_CHECK_STR(UPDATE("{'notification': {'format': 'a', 'format': 'a'}}"),                     "notification.format");
  COR_CHECK_STR(UPDATE("{'notification': {'attributes': ['a'], 'attributes': ['a']}}"),         "notification.attributes");
  COR_CHECK_STR(UPDATE("{'notification': {'pick': ['a'], 'pick': ['a']}}"),                     "notification.pick");
  COR_CHECK_STR(UPDATE("{'notification': {'omit': ['a'], 'omit': ['a']}}"),                     "notification.omit");
  COR_CHECK_STR(UPDATE("{'notification': {'showChanges': true, 'showChanges': true}}"),         "notification.showChanges");
  COR_CHECK_STR(UPDATE("{'notification': {'geometryProperty': 'a', 'geometryProperty': 'a'}}"), "notification.geometryProperty");
  COR_CHECK_STR(UPDATE("{'notification': {'x-ngsiv2-onlyChangedAttrs': true, 'x-ngsiv2-onlyChangedAttrs': true}}"), "notification.x-ngsiv2-onlyChangedAttrs");
  COR_CHECK_STR(UPDATE("{'notification': {'x-ngsiv2-covered': true, 'x-ngsiv2-covered': true}}"), "notification.x-ngsiv2-covered");
  COR_CHECK_STR(UPDATE("{'notification': {'x-ngsiv2-metadata': [], 'x-ngsiv2-metadata': []}}"), "notification.x-ngsiv2-metadata");
  COR_CHECK_STR(UPDATE("{'notification': {'endpoint': {'uri': 'http://a', 'uri': 'http://a'}}}"), "notification.endpoint.uri");
  COR_CHECK_STR(UPDATE("{'notification': {'endpoint': {'accept': 'application/json', 'accept': 'application/json'}}}"), "notification.endpoint.accept");
  COR_CHECK_STR(UPDATE("{'geoQ': {'geometry': 'Point', 'geometry': 'Point'}}"),                 "geoQ.geometry");
  COR_CHECK_STR(UPDATE("{'geoQ': {'coordinates': [], 'coordinates': []}}"),                     "geoQ.coordinates");
  COR_CHECK_STR(UPDATE("{'geoQ': {'georel': 'within', 'georel': 'within'}}"),                   "geoQ.georel");
  COR_CHECK_STR(UPDATE("{'geoQ': {'geoproperty': 'a', 'geoproperty': 'a'}}"),                   "geoQ.geoproperty");
}


COR_TEST(nulls)
{
  COR_CHECK_STR(CREATE(SUB("'q': 'urn:ngsi-ld:null'")), "'urn:ngsi-ld:null' is not allowed as a first-level value in Create Subscription (field: 'q')");
  COR_CHECK_STR(UPDATE("{'q': null}"), "JSON null is not allowed in NGSI-LD; use the 'urn:ngsi-ld:null' delete-marker (field: 'q')");
  COR_CHECK_STR(UPDATE("{'notification': 'urn:ngsi-ld:null'}"), "'notification' is mandatory and cannot be deleted");
  COR_CHECK_STR(check(LdOpUpdateCsourceSubscription, false, "{'csf': null}"), "JSON null is not allowed in NGSI-LD; use the 'urn:ngsi-ld:null' delete-marker (field: 'csf')");
  COR_CHECK_STR(UPDATE("{'q': 'urn:ngsi-ld:null', 'isActive': 'urn:ngsi-ld:null'}"), NULL);
  COR_CHECK_INT(corTreeLookup(subP, "q")->type, CorNull);
  COR_CHECK_INT(corTreeLookup(subP, "isActive")->type, CorNull);
}


COR_TEST(readOnly)
{
  static const char* memberV[] = { "status", "createdAt", "modifiedAt" };

  for (int ix = 0; ix < 3; ix++)
  {
    char json[256];
    char want[128];

    snprintf(json, sizeof(json), SUB("'%s': 'x'"), memberV[ix]);
    snprintf(want, sizeof(want), "'%s' is read-only and cannot be set", memberV[ix]);
    COR_CHECK_STR(CREATE(json), want);
    COR_CHECK_STR(MERGED(json), NULL);
  }

  static const char* notifV[] = { "status", "timesSent", "timesFailed", "lastNotification", "lastSuccess", "lastFailure" };
  for (int ix = 0; ix < 6; ix++)
  {
    char json[256];
    char want[128];

    snprintf(json, sizeof(json), NP("'%s': 'x'"), notifV[ix]);
    snprintf(want, sizeof(want), "'notification.%s' is read-only and cannot be set", notifV[ix]);
    COR_CHECK_STR(CREATE(json), want);
    COR_CHECK_STR(MERGED(json), NULL);
  }

  COR_CHECK_STR(CREATE(SUB("'id': 5")), "'id' must be a string");
  COR_CHECK_STR(CREATE(SUB("'id': ''")), "'id' must not be empty");
  HAS(CREATE(SUB("'id': 'no uri'")), "Not a valid URI");
  COR_CHECK_STR(UPDATE("{'id': 'urn:s:1'}"), "'id' cannot be modified");
  COR_CHECK_STR(check(LdOpUpdateCsourceSubscription, false, "{'id': 'urn:s:1'}"), "'id' cannot be modified");
}


COR_TEST(entities)
{
  COR_CHECK_STR(CREATE(ES("5")), "'entities' must be a JSON array");
  COR_CHECK_STR(CREATE(ES("[]")), "'entities' must not be empty");
  COR_CHECK_STR(CREATE(ES("[{'type': 'A'}, 5]")), "'entities' items must be JSON objects");
  COR_CHECK_STR(CREATE(ES("[{'id': 'urn:e:1'}]")), "'entities[].type' is mandatory");
  COR_CHECK_STR(CREATE(ES("[{'type': 5}]")), "'entities[].type' must be a string");
  COR_CHECK_STR(CREATE(ES("[{'type': ''}]")), "'entities[].type' must not be empty");
  COR_CHECK(CREATE(ES("[{'type': 'A'}, {'type': '(A|B'}]")) != NULL);
  COR_CHECK_STR(CREATE(ES("[{'type': 'A', 'id': 5}]")), "'entities[].id' must be a string");
  COR_CHECK_STR(CREATE(ES("[{'type': 'A', 'id': ''}]")), "'entities[].id' must not be empty");
  HAS(CREATE(ES("[{'type': 'A', 'id': 'no uri'}]")), "Not a valid URI");
  COR_CHECK_STR(CREATE(ES("[{'type': 'A', 'idPattern': 5}]")), "'entities[].idPattern' must be a string");
  COR_CHECK_STR(CREATE(ES("[{'type': 'A', 'idPattern': ''}]")), "'entities[].idPattern' must not be empty");
  HAS(CREATE(ES("[{'type': 'A', 'idPattern': '('}]")), "'entities[].idPattern' is not a valid regular expression: ");
  COR_CHECK_STR(CREATE(ES("[{'x-ngsiv2-typePattern': 'A.*'}]")), NULL);
  COR_CHECK_STR(CREATE(ES("[{'x-ngsiv2-typePattern': 5}]")), "'entities[].x-ngsiv2-typePattern' must be a string");
  COR_CHECK_STR(CREATE(ES("[{'x-ngsiv2-typePattern': ''}]")), "'entities[].x-ngsiv2-typePattern' must not be empty");
  HAS(CREATE(ES("[{'x-ngsiv2-typePattern': '('}]")), "'entities[].x-ngsiv2-typePattern' is not a valid regular expression: ");
  COR_CHECK_STR(CREATE(ES("[{'type': 'A', 'x-ngsiv2-typePattern': 'A'}]")), "'entities[]': 'type' and 'x-ngsiv2-typePattern' exclude each other");
}


//
// The parsed types are left for the subscription cache, and freed if it does not take them
//
COR_TEST(typeExpressions)
{
  testRequest("/");
  COR_CHECK_INT(ldCheckSubscription(testTree(ES("[{'type': 'A|B'}, {'type': '*'}, {'type': 'C'}]")), LdOpCreateSubscription, false, NULL, &corRest.kalloc), true);
  COR_CHECK_INT(corNgsild.subEntityTypeExprsN, 3);
  COR_CHECK(corNgsild.subEntityTypeExprsV[0] != NULL);
  COR_CHECK(corNgsild.subEntityTypeExprsV[1] == NULL);
  COR_CHECK(corNgsild.subEntityTypeExprsV[2] != NULL);

  // Another one: the ones of the first are freed (a leak, if not)
  COR_CHECK_INT(ldCheckSubscription(testTree("{" ENT ", " NOTIF "}"), LdOpCreateSubscription, false, NULL, &corRest.kalloc), true);
  COR_CHECK_INT(corNgsild.subEntityTypeExprsN, 1);
  ldSubEntityTypeExprsRelease();
  ldSubEntityTypeExprsRelease();
  COR_CHECK(corNgsild.subEntityTypeExprsV == NULL);
  COR_CHECK_INT(corNgsild.subEntityTypeExprsN, 0);
}


#if defined(__linux__)    // mocks
static void* noMemory(size_t count, size_t size)
{
  return NULL;
}


COR_TEST(outOfMemory)
{
  testRequest("/");
  CorNode* treeP = testTree("{" ENT ", " NOTIF "}");

  callocMock = noMemory;
  bool ok = ldCheckSubscription(treeP, LdOpCreateSubscription, false, NULL, &corRest.kalloc);
  callocMock = NULL;
  COR_CHECK_INT(ok, false);
  testRejected(500, LD_ERROR_INTERNAL_ERROR, "memory");
  ldSubEntityTypeExprsRelease();
}
#endif  // mocks


COR_TEST(watchedAttributesAndTimes)
{
  COR_CHECK_STR(CREATE("{'watchedAttributes': 5, " NOTIF "}"), "'watchedAttributes' must be an array");
  COR_CHECK_STR(CREATE("{'watchedAttributes': [], " NOTIF "}"), "'watchedAttributes' must not be empty");
  COR_CHECK_STR(CREATE("{'watchedAttributes': ['a', 5], " NOTIF "}"), "'watchedAttributes' items must be strings");
  HAS(CREATE("{'watchedAttributes': ['a@nouri'], " NOTIF "}"), "Not a valid URI");
  HAS(CREATE("{'watchedAttributes': ['a@'], " NOTIF "}"), "Not a valid URI");

  COR_CHECK_STR(CREATE(SUB("'timeInterval': 5, 'watchedAttributes': ['a']")), "'timeInterval' and 'watchedAttributes' are mutually exclusive");
  COR_CHECK_STR(CREATE(SUB("'timeInterval': 5, 'throttling': 5")), "'timeInterval' and 'throttling' are mutually exclusive");
  COR_CHECK_STR(CREATE(SUB("'timeInterval': 5, 'oneshot': true")), "'timeInterval' and 'oneshot' are mutually exclusive");
  COR_CHECK_STR(CREATE(SUB("'timeInterval': 5, 'x-ngsiv2-maxFailsLimit': 1")), "'timeInterval' and 'x-ngsiv2-maxFailsLimit' are mutually exclusive");

  static const char* memberV[] = { "timeInterval", "throttling" };
  for (int ix = 0; ix < 2; ix++)
  {
    static const char* valueV[] = { "0", "-1", "0.0", "-0.5" };
    char json[256];
    char want[128];

    snprintf(want, sizeof(want), "'%s' must be greater than 0", memberV[ix]);
    for (int jx = 0; jx < 4; jx++)
    {
      snprintf(json, sizeof(json), SUB("'%s': %s"), memberV[ix], valueV[jx]);
      COR_CHECK_STR(CREATE(json), want);
    }
    snprintf(json, sizeof(json), SUB("'%s': '5'"), memberV[ix]);
    snprintf(want, sizeof(want), "'%s' must be a number", memberV[ix]);
    COR_CHECK_STR(CREATE(json), want);
  }

  COR_CHECK_STR(CREATE(SUB("'expiresAt': 5")), "'expiresAt' must be a DateTime string");
  COR_CHECK_STR(CREATE(SUB("'expiresAt': 'soon'")), "'expiresAt' is not a valid ISO 8601 DateTime");
  COR_CHECK_STR(CREATE(SUB("'expiresAt': '2020-01-01T00:00:00Z'")), "'expiresAt' must be in the future");
  COR_CHECK_STR(CSR(SUB("'expiresAt': '1960-01-01T00:00:00Z'")), "'expiresAt' must be in the future");
  COR_CHECK_STR(MERGED(SUB("'expiresAt': '2020-01-01T00:00:00Z'")), NULL);
}


COR_TEST(simpleMembers)
{
  COR_CHECK_STR(CREATE(SUB("'isActive': 'yes'")), "'isActive' must be a boolean");
  COR_CHECK_STR(CREATE(SUB("'localOnly': 'yes'")), "'localOnly' must be a boolean");
  COR_CHECK_STR(CREATE(SUB("'splitEntities': 1")), "'splitEntities' must be a boolean");
  COR_CHECK_STR(CREATE(SUB("'oneshot': 1")), "'oneshot' must be a boolean, on an entity subscription");
  COR_CHECK_STR(CSR(SUB("'oneshot': true")), "'oneshot' must be a boolean, on an entity subscription");
  COR_CHECK_STR(CREATE(SUB("'subscriptionName': 5")), "'subscriptionName' must be a string");
  COR_CHECK_STR(CREATE(SUB("'description': 5")), "'description' must be a string");
  COR_CHECK_STR(CREATE(SUB("'lang': 5")), "'lang' must be a string");
  COR_CHECK_STR(CREATE(SUB("'lang': ''")), "'lang' must not be empty");
  COR_CHECK_STR(CREATE(SUB("'q': 5")), "'q' must be a string");
  COR_CHECK(CREATE(SUB("'q': 'a=='")) != NULL);
  COR_CHECK_STR(CREATE(SUB("'csf': 5")), "'csf' must be a string");
  COR_CHECK(CREATE(SUB("'csf': 'a=='")) != NULL);
  COR_CHECK_STR(CREATE(SUB("'scopeQ': 5")), "'scopeQ' must be a string");
  COR_CHECK(CREATE(SUB("'scopeQ': '/a//b'")) != NULL);
  COR_CHECK_STR(CREATE(SUB("'expandValues': 5")), "'expandValues' must be a string or an array of strings");
  COR_CHECK_STR(CREATE(SUB("'jsonKeys': []")), "'jsonKeys': an empty array");
  COR_CHECK_STR(CREATE(SUB("'langProperties': ['a', 5]")), "'langProperties': each item of the array must be a string");
  COR_CHECK_STR(CREATE(SUB("'notificationTrigger': 'entityCreated'")), "'notificationTrigger' must be a JSON array");
  COR_CHECK_STR(CREATE(SUB("'notificationTrigger': [5]")), "'notificationTrigger' items must be strings");
  COR_CHECK_STR(CREATE(SUB("'notificationTrigger': ['entityCreated', 'never']")), "'notificationTrigger' has an invalid value: 'never'");
  COR_CHECK_STR(CREATE(SUB("'jsonldContext': 5")), "'jsonldContext' must be a string");
  COR_CHECK_STR(CREATE(SUB("'jsonldContext': 'urn:a:b'")), "'jsonldContext' must be an http(s) URL: 'urn:a:b'");
  COR_CHECK_STR(CREATE(SUB("'ngsildConformance': 1.6")), "'ngsildConformance' must be a string");
  COR_CHECK_STR(CREATE(SUB("'ngsildConformance': '1.6.1'")), "'ngsildConformance' must be a 'major.minor' version string (got '1.6.1')");
}


// "Valid URIs, @none for including the default Attribute instances"
COR_TEST(datasetIds)
{
  COR_CHECK_STR(CREATE(SUB("'datasetId': 'urn:d:1'")), "'datasetId' must be a JSON array");
  COR_CHECK_STR(CREATE(SUB("'datasetId': ['urn:d:1', 5]")), "'datasetId' items must be strings");
  HAS(CREATE(SUB("'datasetId': ['urn:d:1', 'nouri']")), "Not a valid URI: 'nouri'");
  HAS(CREATE(SUB("'datasetId': ['']")), "Not a valid URI");
}


COR_TEST(geoQ)
{
#define GEO(geoQ)  CREATE(SUB("'geoQ': " geoQ))
  COR_CHECK_STR(GEO("5"), "'geoQ' must be a JSON object");
  COR_CHECK_STR(GEO("{'geometry': 5}"), "'geoQ.geometry' must be a string");
  COR_CHECK_STR(GEO("{'geometry': 'GeometryCollection'}"), "'geoQ.geometry' has invalid value 'GeometryCollection'");
  COR_CHECK_STR(GEO("{'coordinates': 5}"), "'geoQ.coordinates' must be an array or string");
  COR_CHECK_STR(GEO("{'georel': 5}"), "'geoQ.georel' must be a string");
  COR_CHECK_STR(GEO("{'georel': 'beside'}"), "'geoQ.georel' is not a valid geo-relationship: 'beside'");
  COR_CHECK_STR(GEO("{'geoproperty': 5}"), "'geoQ.geoproperty' must be a string");
  HAS(GEO("{'georel': 'within'}"), "missing 'geometry'");
  HAS(GEO("{'geometry': 'Point', 'georel': 'within'}"), "missing 'coordinates'");
  HAS(GEO("{'geometry': 'Point', 'coordinates': [1, 2]}"), "missing 'georel'");
  COR_CHECK_STR(UPDATE("{'geoQ': {'geometry': 'Point'}}"), NULL);
  HAS(UPDATE("{'geoQ': {'geometry': 'Point', 'coordinates': [1]}}"), "GeoJSON position must have 2 or 3 elements");
  HAS(GEO("{'geometry': 'Polygon', 'coordinates': [1, 2], 'georel': 'within'}"), "GeoJSON");
  HAS(GEO("{'geometry': 'Point', 'coordinates': '[1, 2', 'georel': 'within'}"), "coordinates must be a valid JSON array");

  static const char* typeV[] = { "MultiPoint", "LineString", "MultiLineString", "Polygon", "MultiPolygon" };
  static const char* coordV[] = { "[[1,2]]", "[[1,2],[3,4]]", "[[[1,2],[3,4]]]", "[[[0,0],[4,0],[4,4],[0,0]]]", "[[[[0,0],[4,0],[4,4],[0,0]]]]" };
  for (int ix = 0; ix < 5; ix++)
  {
    char json[512];

    snprintf(json, sizeof(json), SUB("'geoQ': {'geometry': '%s', 'coordinates': %s, 'georel': 'within'}"), typeV[ix], coordV[ix]);
    COR_CHECK_STR(CREATE(json), NULL);
  }

  // Coordinates as a String: an array from here on
  COR_CHECK_STR(GEO("{'geometry': 'Point', 'coordinates': '[1.5, 2]', 'georel': 'within'}"), NULL);
  CorNode* coordP = corTreeLookup(corTreeLookup(subP, "geoQ"), "coordinates");
  COR_CHECK_INT(coordP->type, CorArray);
  COR_CHECK(coordP->value.head->value.f == 1.5);
  COR_CHECK_INT(coordP->value.tail->value.i, 2);
  COR_CHECK_STR(coordP->next->name, "georel");
}


COR_TEST(notifications)
{
  COR_CHECK_STR(CREATE(NP("'format': 5")), "'notification.format' must be a string");
  COR_CHECK_STR(CREATE(NP("'format': 'short'")), "'notification.format' must be one of normalized, concise, simplified, keyValues");
  COR_CHECK_STR(CREATE(NP("'attributes': 5")), "'notification.attributes' must be an array");
  COR_CHECK_STR(CREATE(NP("'attributes': []")), "'notification.attributes' must not be empty");
  COR_CHECK_STR(CREATE(NP("'attributes': [5]")), "'notification.attributes' items must be strings");
  static const char* reservedV[][2] = { { "id", "id" }, { "@id", "id" }, { "type", "type" }, { "@type", "type" }, { "scope", "scope" } };
  for (int ix = 0; ix < 5; ix++)
  {
    char json[256];
    char want[128];

    snprintf(json, sizeof(json), NP("'attributes': ['p', '%s']"), reservedV[ix][0]);
    snprintf(want, sizeof(want), "'notification.attributes' must not include '%s' (§ 5.2.6.7.3)", reservedV[ix][1]);
    COR_CHECK_STR(CREATE(json), want);
  }
  COR_CHECK_STR(CREATE(NP("'pick': 5")), "'notification.pick' must be an array");
  COR_CHECK_STR(CREATE(NP("'pick': []")), "'notification.pick' must not be empty");
  COR_CHECK_STR(CREATE(NP("'pick': [5]")), "'notification.pick' items must be strings");
  COR_CHECK_STR(CREATE(NP("'omit': 5")), "'notification.omit' must be an array");
  COR_CHECK_STR(CREATE(NP("'omit': []")), "'notification.omit' must not be empty");
  COR_CHECK_STR(CREATE(NP("'omit': [5]")), "'notification.omit' items must be strings");
  COR_CHECK_STR(CREATE(NP("'pick': ['a'], 'attributes': ['a']")), "'notification.pick' and 'notification.attributes' are mutually exclusive");
  COR_CHECK_STR(CREATE(NP("'omit': ['a'], 'attributes': ['b']")), "'notification.omit' and 'notification.attributes' are mutually exclusive");
  COR_CHECK_STR(CREATE(NP("'pick': ['a', 'b'], 'omit': ['c', 'b']")), "'notification.pick' and 'notification.omit' must not share member 'b'");
  COR_CHECK_STR(CREATE(NP("'showChanges': 1")), "'notification.showChanges' must be a boolean");
  COR_CHECK_STR(CREATE(NP("'showChanges': true, 'format': 'keyValues'")), "'notification.showChanges' cannot be true with the keyValues/simplified format");
  COR_CHECK_STR(CREATE(NP("'showChanges': true, 'format': 'simplified'")), "'notification.showChanges' cannot be true with the keyValues/simplified format");
  COR_CHECK_STR(CREATE(NP("'geometryProperty': ''")), "'notification.geometryProperty' must be a non-empty string - the name of a GeoProperty");
  COR_CHECK_STR(CREATE(NP("'geometryProperty': 5")), "'notification.geometryProperty' must be a non-empty string - the name of a GeoProperty");
  COR_CHECK_STR(CREATE(NP("'" VOCAB "geometryProperty': 'a'")), "'notification.geometryProperty' needs 'notification.endpoint.accept' application/geo+json");
  COR_CHECK_STR(CREATE("{" ENT ", 'notification': {'geometryProperty': 'a'}}"), "'notification.geometryProperty' needs 'notification.endpoint.accept' application/geo+json");
  COR_CHECK_STR(CREATE(NP("'sysAttrs': 'true'")), "'notification.sysAttrs' must be a boolean");
  COR_CHECK_STR(CREATE(NP("'join': 'deep'")), "'notification.join' must be 'flat', 'inline' or '@none'");
  COR_CHECK_STR(CREATE(NP("'join': true")), "'notification.join' must be 'flat', 'inline' or '@none'");
  COR_CHECK_STR(CREATE(NP("'joinLevel': 0")), "'notification.joinLevel' must be a positive integer");
  COR_CHECK_STR(CREATE(NP("'joinLevel': 1.5")), "'notification.joinLevel' must be a positive integer");
  COR_CHECK_STR(CREATE(NP("'joinLevel': '1'")), "'notification.joinLevel' must be a positive integer");
}


static bool transportHas(const char* uri)
{
  return (strncmp(uri, "mqtt://", 7) == 0) || (strncmp(uri, "kafka://", 8) == 0);
}


static bool transportSend(const char* uri, const char* payload, const char* notifierInfoJson)
{
  return true;
}


static bool streamPut(void* tenantP, const char* subId, bool csrSub, const char* json)
{
  return true;
}


COR_TEST(endpoints)
{
  COR_CHECK_STR(CREATE("{" ENT ", 'notification': {'endpoint': {'uri': 5}}}"), "'notification.endpoint.uri' must be a string");
  COR_CHECK_STR(CREATE(URI("")), "'notification.endpoint.uri' must not be empty");
  HAS(CREATE(URI("nouri")), "Not a valid URI");
  COR_CHECK_STR(CREATE(URI("mqtt://a.b/t")), "'notification.endpoint.uri': no notification transport for this scheme is loaded");
  HAS(CREATE(URI("http://me:secret@a.b/t")), "an http(s) URI has no user information");
  COR_CHECK_STR(CREATE(URI("urn:ngsi-ld:self")), "'notification.endpoint.uri': this broker serves no event streams");
  ldNotifyStreamSet(streamPut);
  COR_CHECK_STR(CREATE(URI("urn:ngsi-ld:self")), NULL);

  COR_CHECK_STR(CREATE(EP("'accept': 5")), "'notification.endpoint.accept' must be a string");
  COR_CHECK_STR(CREATE(EP("'accept': 'text/html'")), "'notification.endpoint.accept' must be one of 'application/json', 'application/ld+json' or 'application/geo+json'");

  static const char* memberV[] = { "timeout", "cooldown" };
  static const char* valueV[]  = { "0", "-1", "0.0", "-0.5", "'5'", "true" };
  for (int ix = 0; ix < 12; ix++)
  {
    char json[256];
    char want[128];

    snprintf(json, sizeof(json), EP("'%s': %s"), memberV[ix % 2], valueV[ix / 2]);
    snprintf(want, sizeof(want), "'notification.endpoint.%s' must be a number greater than 0", memberV[ix % 2]);
    COR_CHECK_STR(CREATE(json), want);
  }
}


COR_TEST(kafkaUris)
{
  testRequest("/");
  ldNotifyTransportSet(transportHas, transportSend);

  static const char* okV[] = { "kafka://a/t", "kafka://a:9092,b:9093/my.Topic_1-x", "kafka://a/...", "mqtt://me:pw@a.b/t" };
  for (int ix = 0; ix < 4; ix++)
  {
    char json[256];

    snprintf(json, sizeof(json), URI("%s"), okV[ix]);
    COR_CHECK_STR(CREATE(json), NULL);
  }

  static const char* badV[] = { "kafka://a", "kafka:///t", "kafka://a/", "kafka://a/.", "kafka://a/..", "kafka://a/t/u", "kafka://a/t$" };
  for (int ix = 0; ix < 7; ix++)
  {
    char json[256];

    snprintf(json, sizeof(json), URI("%s"), badV[ix]);
    HAS(CREATE(json), "a topic is 1-249 of A-Z a-z 0-9 . _ -");
  }

  for (int len = 249; len <= 250; len++)
  {
    char topic[256];
    char json[512];

    memset(topic, 'a', len);
    topic[len] = 0;
    snprintf(json, sizeof(json), URI("kafka://a/%s"), topic);
    COR_CHECK_INT(CREATE(json) == NULL, len == 249);
  }
  HAS(CREATE(URI("kafka://me:pw@a/t")), "a kafka:// URI has no user information");
}


COR_TEST(notifierInfo)
{
#define NI(items)  CREATE(EP("'notifierInfo': " items))
#define KV(k, v)   "{'key': '" k "', 'value': '" v "'}"
#define KVS(kvs)   CREATE(EP("'notifierInfo': [" kvs "]"))
  COR_CHECK_STR(NI("5"), "'notification.endpoint.notifierInfo' must be an array");
  COR_CHECK_STR(NI("[5]"), "'notification.endpoint.notifierInfo' items must be objects");
  static const char* badV[] = { "{'key': 'a'}", "{'value': 'a'}", "{'key': 5, 'value': 'a'}", "{'key': 'a', 'value': 5}" };
  for (int ix = 0; ix < 4; ix++)
  {
    char json[256];

    snprintf(json, sizeof(json), EP("'notifierInfo': [%s]"), badV[ix]);
    COR_CHECK_STR(CREATE(json), "'notification.endpoint.notifierInfo' items must be {key:string, value:string}");
    snprintf(json, sizeof(json), EP("'receiverInfo': [%s]"), badV[ix]);
    COR_CHECK_STR(CREATE(json), "'notification.endpoint.receiverInfo' items must be {key:string, value:string}");
  }
  COR_CHECK_STR(KVS(KV("MQTT-QoS", "0") "," KV("mqtt-qos", "1") "," KV("MQTT-QoS", "2") "," KV("MQTT-Version", "mqtt3.1.1") "," KV("MQTT-Version", "mqtt5.0") ","
                    KV("MQTT-Retain", "true") "," KV("MQTT-Retain", "false") "," KV("Kafka-Key", "x") "," KV("other", "")), NULL);
  COR_CHECK_STR(KVS(KV("MQTT-QoS", "3")), "'MQTT-QoS' must be '0', '1', or '2'");
  COR_CHECK_STR(KVS(KV("MQTT-Retain", "yes")), "'MQTT-Retain' must be 'true' or 'false'");
  COR_CHECK_STR(KVS(KV("MQTT-Version", "5")), "'MQTT-Version' must be 'mqtt3.1.1' or 'mqtt5.0'");
  COR_CHECK_STR(KVS(KV("Kafka-SASL-Mechanism", "GSSAPI")), "'Kafka-SASL-Mechanism' must be 'PLAIN', 'SCRAM-SHA-256' or 'SCRAM-SHA-512'");
  COR_CHECK_STR(KVS(KV("Kafka-Security-Protocol", "TLS")), "'Kafka-Security-Protocol' must be 'PLAINTEXT', 'SSL', 'SASL_PLAINTEXT' or 'SASL_SSL'");

#define UPM KV("Kafka-User", "u") "," KV("Kafka-Password", "p") "," KV("Kafka-SASL-Mechanism", "PLAIN")
  COR_CHECK_STR(KVS(UPM), NULL);
  COR_CHECK_STR(KVS(UPM "," KV("Kafka-Security-Protocol", "SASL_SSL")), NULL);
  COR_CHECK_STR(KVS(KV("Kafka-User", "u") "," KV("Kafka-Password", "p") "," KV("Kafka-SASL-Mechanism", "SCRAM-SHA-256") "," KV("Kafka-Security-Protocol", "SASL_PLAINTEXT")), NULL);
  COR_CHECK_STR(KVS(KV("Kafka-Security-Protocol", "SSL")), NULL);
  COR_CHECK_STR(KVS(KV("Kafka-Security-Protocol", "PLAINTEXT")), NULL);
  HAS(KVS(KV("Kafka-User", "u")), "go together");
  HAS(KVS(KV("Kafka-Password", "p")), "go together");
  HAS(KVS(KV("Kafka-SASL-Mechanism", "SCRAM-SHA-512")), "go together");
  HAS(KVS(KV("Kafka-User", "u") "," KV("Kafka-Password", "p")), "go together");
  HAS(KVS(KV("Kafka-Security-Protocol", "SASL_SSL")), "go together");
  HAS(KVS(UPM "," KV("Kafka-Security-Protocol", "SSL")), "go together");
}


COR_TEST(receiverInfo)
{
#define RI(more, kvs)  CREATE(EP(more "'receiverInfo': [" kvs "]"))
  COR_CHECK_STR(CREATE(EP("'receiverInfo': 5")), "'notification.endpoint.receiverInfo' must be an array");
  COR_CHECK_STR(CREATE(EP("'receiverInfo': [5]")), "'notification.endpoint.receiverInfo' items must be objects");
  COR_CHECK_STR(RI("", KV("Authorization", "Bearer x") "," KV("X-Mine", "urn:ngsi-ld:request") "," KV("Link", "<http://a.b/c>; rel=\\'a\\'")), NULL);

  static const char* ownV[] = { "Content-Length", "host", "Connection", "Transfer-Encoding", "Date" };
  for (int ix = 0; ix < 5; ix++)
  {
    char json[256];
    char want[128];

    snprintf(json, sizeof(json), EP("'receiverInfo': [{'key': '%s', 'value': 'urn:ngsi-ld:request'}]"), ownV[ix]);
    snprintf(want, sizeof(want), "'notification.endpoint.receiverInfo' must not set the broker-managed header '%s'", ownV[ix]);
    COR_CHECK_STR(CREATE(json), want);
  }

  COR_CHECK_STR(RI("", KV("Content-Type", "application/ld+json")), NULL);
  COR_CHECK_STR(RI("'accept': 'application/ld+json', ", KV("Content-Type", "application/ld+json")), NULL);
  COR_CHECK_STR(RI("", KV("Content-Type", "urn:ngsi-ld:request")), "'notification.endpoint.receiverInfo' Content-Type cannot use 'urn:ngsi-ld:request'");
  HAS(RI("", KV("Content-Type", "text/html")), "Content-Type must be application/json, application/ld+json or application/geo+json");
  HAS(RI("'accept': 'application/json', ", KV("Content-Type", "application/ld+json")), "Content-Type conflicts with 'notification.endpoint.accept'");
  COR_CHECK_STR(RI("", KV("Link", "urn:ngsi-ld:request")), "'notification.endpoint.receiverInfo' Link cannot use 'urn:ngsi-ld:request'");

  COR_CHECK_STR(RI("'accept': 'application/geo+json', ", KV("Prefer", "body=json")), NULL);
  COR_CHECK_STR(RI("", KV("Prefer", "body=json") "," KV("Content-Type", "application/geo+json")), NULL);
  HAS(RI("", KV("Prefer", "body=json")), "Prefer is only valid with application/geo+json");
  HAS(RI("", "5," KV("Prefer", "body=json")), "items must be objects");
  HAS(RI("", "{'key': 'a'}," KV("Prefer", "body=json")), "items must be {key:string, value:string}");
  HAS(RI("'accept': 'application/ld+json', ", KV("Prefer", "body=json")), "Prefer is only valid with application/geo+json");
}


COR_TEST(temporalQ)
{
#define TQ(members)  CSR(SUB("'temporalQ': " members))
  COR_CHECK_STR(CREATE(SUB("'temporalQ': {'timerel': 'before', 'timeAt': '2026-01-01T00:00:00Z'}")), "'temporalQ' is for a Context Source Registration Subscription only (§ 5.2.6.5.2)");
  COR_CHECK_STR(TQ("{'timerel': 'before', 'timeAt': '2026-01-01T00:00:00Z'}"), NULL);
  COR_CHECK_STR(TQ("{'timerel': 'after', 'timeAt': '2026-01-01T00:00:00Z', 'timeproperty': 'createdAt'}"), NULL);
  COR_CHECK_STR(TQ("{'timerel': 'between', 'timeAt': '2026-01-01T00:00:00Z', 'endTimeAt': '2026-01-01T00:00:00.000001Z', 'timeproperty': 'observedAt'}"), NULL);
  COR_CHECK_STR(check(LdOpUpdateCsourceSubscription, false, "{'temporalQ': {'timerel': 'before', 'timeAt': '2026-01-01T00:00:00Z', 'timeproperty': 'deletedAt'}}"), NULL);
  COR_CHECK_STR(TQ("5"), "'temporalQ' must be a JSON object");
  HAS(TQ("{'lastN': 5}"), "'temporalQ.lastN'");
  COR_CHECK_STR(TQ("{'timeAt': '2026-01-01T00:00:00Z'}"), "'temporalQ.timerel' must be before, after or between");
  COR_CHECK_STR(TQ("{'timerel': 5}"), "'temporalQ.timerel' must be before, after or between");
  COR_CHECK_STR(TQ("{'timerel': 'during'}"), "'temporalQ.timerel' must be before, after or between");
  COR_CHECK_STR(TQ("{'timerel': 'before'}"), "'temporalQ.timeAt' must be a DateTime");
  COR_CHECK_STR(TQ("{'timerel': 'before', 'timeAt': 5}"), "'temporalQ.timeAt' must be a DateTime");
  COR_CHECK_STR(TQ("{'timerel': 'before', 'timeAt': 'x'}"), "'temporalQ.timeAt' must be a DateTime");
  static const char* endV[] = { "", ", 'endTimeAt': 5", ", 'endTimeAt': 'x'", ", 'endTimeAt': '2026-01-01T00:00:00Z'", ", 'endTimeAt': '2025-01-01T00:00:00Z'" };
  for (int ix = 0; ix < 5; ix++)
  {
    char json[512];

    snprintf(json, sizeof(json), SUB("'temporalQ': {'timerel': 'between', 'timeAt': '2026-01-01T00:00:00Z'%s}"), endV[ix]);
    COR_CHECK_STR(CSR(json), "'temporalQ.endTimeAt' must be a DateTime after timeAt, with timerel between");
  }
  COR_CHECK_STR(TQ("{'timerel': 'after', 'timeAt': '2026-01-01T00:00:00Z', 'endTimeAt': '2027-01-01T00:00:00Z'}"), "'temporalQ.endTimeAt' goes with timerel between only");
  COR_CHECK_STR(TQ("{'timerel': 'after', 'timeAt': '2026-01-01T00:00:00Z', 'timeproperty': 'x'}"), "'temporalQ.timeproperty' must be observedAt, createdAt, modifiedAt or deletedAt");
  COR_CHECK_STR(TQ("{'timerel': 'after', 'timeAt': '2026-01-01T00:00:00Z', 'timeproperty': 5}"), "'temporalQ.timeproperty' must be observedAt, createdAt, modifiedAt or deletedAt");
}


// "not applicable and shall be ignored" on a Context Source Registration Subscription
COR_TEST(noTriggersForRegistrations)
{
  COR_CHECK_STR(CSR(SUB("'notificationTrigger': 5")), NULL);
  COR_CHECK(corTreeLookup(subP, "notificationTrigger") == NULL);
  COR_CHECK_STR(CSR("{" ENT ", " NOTIF "}"), NULL);
}


static int v2Bodies(LdSubCacheItem* itemP, CorNode* dataP, const char* tenant, LdNotifyBody** bodyVP, CorAlloc* allocP)
{
  return 0;
}


static const char* v2Custom(CorNode* customP)
{
  return (customP->type == CorObject) ? NULL : "not an object";
}


static bool v2Jexl(LdSubCacheItem* itemP, CorNode* entityP, const char* tenant)
{
  return true;
}


COR_TEST(ngsiV2Members)
{
  // Without the plugin
  HAS(CREATE(NP("'format': 'x-ngsiv2-keyValues'")), "needs the NGSIv2 API plugin");
  HAS(CREATE(EP("'x-ngsiv2-httpCustom': {}")), "'notification.endpoint.x-ngsiv2-httpCustom' needs the NGSIv2 API plugin");
  HAS(CREATE(SUB("'x-ngsiv2-jexlExpression': 'a'")), "needs the NGSIv2 API plugin");

  ldNotifyV2Hook        = v2Bodies;
  ldNotifyV2CustomCheck = v2Custom;
  ldSubV2JexlMatch      = v2Jexl;
  ldNotifyTransportSet(transportHas, transportSend);

  COR_CHECK_STR(CREATE(SUB("'x-ngsiv2-notifyOn': 'change', 'x-ngsiv2-jexlExpression': 'a', 'x-ngsiv2-maxFailsLimit': 2147483647")), NULL);
  COR_CHECK_STR(CREATE(SUB("'x-ngsiv2-notifyOn': 'valueChange'")), NULL);
  COR_CHECK_STR(CREATE(SUB("'x-ngsiv2-notifyOn': 'update'")), "'x-ngsiv2-notifyOn' must be \"change\" or \"valueChange\"");
  COR_CHECK_STR(CREATE(SUB("'x-ngsiv2-notifyOn': 5")), "'x-ngsiv2-notifyOn' must be \"change\" or \"valueChange\"");
  COR_CHECK_STR(CREATE(SUB("'x-ngsiv2-jexlExpression': ''")), "'x-ngsiv2-jexlExpression' must be a non-empty string, on an entity subscription");
  COR_CHECK_STR(CSR(SUB("'x-ngsiv2-jexlExpression': 'a'")), "'x-ngsiv2-jexlExpression' must be a non-empty string, on an entity subscription");
  static const char* limitV[] = { "0", "2147483648", "1.5", "'1'" };
  for (int ix = 0; ix < 4; ix++)
  {
    char json[256];

    snprintf(json, sizeof(json), SUB("'x-ngsiv2-maxFailsLimit': %s"), limitV[ix]);
    COR_CHECK_STR(CREATE(json), "'x-ngsiv2-maxFailsLimit' must be an integer greater than 0, on an entity subscription");
  }
  COR_CHECK_STR(CSR(SUB("'x-ngsiv2-maxFailsLimit': 1")), "'x-ngsiv2-maxFailsLimit' must be an integer greater than 0, on an entity subscription");

  COR_CHECK_STR(CREATE(NP("'format': 'x-ngsiv2-keyValues', 'attributes': ['a'], 'x-ngsiv2-covered': true, 'x-ngsiv2-metadata': ['m'], 'x-ngsiv2-onlyChangedAttrs': false")), NULL);
  HAS(CREATE(NP("'format': 'short'")), "x-ngsiv2-simplifiedKeyValues, x-ngsiv2-values");
  HAS(CREATE(NP("'format': 'x-ngsiv2-keyValues', 'showChanges': true")), "'notification.showChanges' cannot be true with an NGSIv2 format");
  HAS(CREATE("{" ENT ", 'notification': {'format': 'x-ngsiv2-keyValues', 'endpoint': {'uri': 'http://a.b', 'accept': 'application/ld+json'}}}"),
      "'notification.endpoint.accept' must be application/json with an NGSIv2 format");
  COR_CHECK_STR(CREATE(NP("'x-ngsiv2-onlyChangedAttrs': 1")), "'notification.x-ngsiv2-onlyChangedAttrs' must be a boolean");
  COR_CHECK_STR(CREATE(NP("'x-ngsiv2-covered': 1")), "'notification.x-ngsiv2-covered' must be a boolean");
  HAS(CREATE(NP("'x-ngsiv2-metadata': 1")), "must be an array of metadata names");
  HAS(CREATE(NP("'x-ngsiv2-metadata': ['a', '']")), "non-empty strings");
  COR_CHECK_STR(CREATE(NP("'x-ngsiv2-covered': true")), "'notification.x-ngsiv2-covered' needs an NGSIv2 format (x-ngsiv2-*)");
  COR_CHECK_STR(CREATE(NP("'x-ngsiv2-covered': true, 'format': 'x-ngsiv2-values'")), "'notification.x-ngsiv2-covered' needs 'notification.attributes'");
  HAS(CREATE(NP("'x-ngsiv2-covered': true, 'format': 'x-ngsiv2-values', 'attributes': ['a'], 'x-ngsiv2-onlyChangedAttrs': true")), "cannot be true with 'notification.x-ngsiv2-onlyChangedAttrs'");
  COR_CHECK_STR(CREATE(NP("'x-ngsiv2-metadata': ['a']")), "'notification.x-ngsiv2-metadata' needs an NGSIv2 format (x-ngsiv2-*)");
  COR_CHECK_STR(UPDATE("{'notification': {'x-ngsiv2-covered': true, 'x-ngsiv2-metadata': ['a']}}"), NULL);

#define CUSTOM(uri, custom)  CREATE("{" ENT ", 'notification': {'format': 'x-ngsiv2-normalized', 'endpoint': {'uri': '" uri "', " custom "}}}")
  COR_CHECK_STR(CUSTOM("http://a.b",   "'x-ngsiv2-httpCustom': {}"), NULL);
  COR_CHECK_STR(CUSTOM("mqtt://a.b/t", "'x-ngsiv2-mqttCustom': {}"), NULL);
  COR_CHECK_STR(CUSTOM("kafka://a/t",  "'x-ngsiv2-kafkaCustom': {}"), NULL);
  COR_CHECK_STR(CUSTOM("http://a.b",   "'x-ngsiv2-httpCustom': 5"), "'notification.endpoint.x-ngsiv2-httpCustom': not an object");
  HAS(CUSTOM("http://a.b", "'x-ngsiv2-httpCustom': {}, 'x-ngsiv2-mqttCustom': {}"), "one of them");
  COR_CHECK_STR(CUSTOM("mqtt://a.b/t", "'x-ngsiv2-httpCustom': {}"),  "'notification.endpoint.x-ngsiv2-httpCustom' goes with an http[s]:// endpoint uri");
  COR_CHECK_STR(CUSTOM("http://a.b",   "'x-ngsiv2-mqttCustom': {}"),  "'notification.endpoint.x-ngsiv2-mqttCustom' goes with an mqtt[s]:// endpoint uri");
  COR_CHECK_STR(CUSTOM("http://a.b",   "'x-ngsiv2-kafkaCustom': {}"), "'notification.endpoint.x-ngsiv2-kafkaCustom' goes with an kafka:// endpoint uri");
  HAS(CREATE(EP("'x-ngsiv2-httpCustom': {}")), "needs an NGSIv2 'notification.format'");
}
