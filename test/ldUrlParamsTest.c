//
// FILE            ldUrlParamsTest.c
//
// AUTHOR          Ken Zangelin
//
// Copyright 2026 Seamware
// SPDX-License-Identifier: Apache-2.0
//
// The URL parameters: each parsed and checked as it comes, by ldParamHook
//
#include "testNgsild.A.h"               // test*

#include "corNgsild/LdProj.h"           // LdProjItem
#include "corNgsild/ldTypes.h"          // LdFormat*
#include "corRest/CorRestState.h"       // corRest



// -----------------------------------------------------------------------------
//
// refused - a request with this query string is a 400 whose detail has the text
//
static void refusedAt(const char* params, const char* type, const char* text, int line)
{
  char url[1024];

  snprintf(url, sizeof(url), "/ngsi-ld/v1/entities?%s", params);
  testParams(url);
  if (testRejectedAt(400, type, text, __FILE__, line) == false)
    printf("  %s\n", params);
}
#define refused(params, text)       refusedAt(params, LD_ERROR_BAD_REQUEST_DATA, text, __LINE__)
#define invalid(params, text)       refusedAt(params, LD_ERROR_INVALID_REQUEST, text, __LINE__)

static void params(const char* p)
{
  char url[1024];

  snprintf(url, sizeof(url), "/ngsi-ld/v1/entities?%s", p);
  testParams(url);
  testAccepted();
}


COR_TEST(selectors)
{
  params("id=urn:a:1,urn:a:2&idPattern=^urn:a&type=Building,Room&q=a==5&scopeQ=/x&attrs=a,b&csf=b==1");
  COR_CHECK_STR(corNgsild.id, "urn:a:1,urn:a:2");
  COR_CHECK_STR(corNgsild.idV[0], "urn:a:1");
  COR_CHECK_STR(corNgsild.idV[1], "urn:a:2");
  COR_CHECK(corNgsild.idV[2] == NULL);
  COR_CHECK_STR(corNgsild.idPattern, "^urn:a");
  COR_CHECK_STR(corNgsild.type, "Building,Room");
  COR_CHECK_STR(corNgsild.typeV[1], VOCAB "Room");
  COR_CHECK(corNgsild.typeV[2] == NULL);
  COR_CHECK(corNgsild.qExpr != NULL);
  COR_CHECK(corNgsild.csfExpr != NULL);
  COR_CHECK(corNgsild.scopeExpr != NULL);
  COR_CHECK_STR(corNgsild.attrsV[1], "b");

  params("type=(A;B),C");
  COR_CHECK(corNgsild.typeExpr != NULL);
  COR_CHECK(corNgsild.typeV == NULL);

  params("mq=a==1&coords=1,2");                        // NGSIv2's
  COR_CHECK_STR(corNgsild.mq, "a==1");
  COR_CHECK_STR(corNgsild.coords, "1,2");

  refused("id=abc",           "'abc' is not a valid URI");
  refused("id=urn:a:1,",      "'' is not a valid URI");
  refused("id=:a",            "':a' is not a valid URI");
  refused("id=urn:",          "'urn:' is not a valid URI");
  refused("id=urn:a%20b",     "'urn:a b' is not a valid URI");
  refused("idPattern=[",      "'idPattern' is not a valid regex");
  refused("type=(A",          "");
  refused("q=a=5",            "");
  refused("csf=a=5",          "");
  refused("scopeQ=/a//b",     "");

  testParams("/ngsi-ld/v1/entities?csf=a=5");
  COR_CHECK_STR(corRest.out.problemTitle, "Invalid csf parameter");
  testProblemClear();
}


COR_TEST(datasetIds)
{
  params("datasetId=urn:d:1,@none");
  COR_CHECK_STR(corNgsild.datasetIdV[0], "urn:d:1");
  COR_CHECK_STR(corNgsild.datasetIdV[1], "@none");
  COR_CHECK(corNgsild.datasetIdV[2] == NULL);
  params("goal=winter");
  COR_CHECK_STR(corNgsild.goal, "winter");
  COR_CHECK_STR(corNgsild.datasetIdV[0], "urn:goal:winter");
  COR_CHECK(corNgsild.datasetIdV[1] == NULL);
  params("datasetId=");
  COR_CHECK(corNgsild.datasetIdV == NULL);

  refused("datasetId=urn:d:1,x",          "x");
  refused("goal=a&datasetId=urn:d:1",     "goal and datasetId name the same thing");
  refused("datasetId=urn:d:1&goal=a",     "goal and datasetId name the same thing");
  refused("goal=",                        "the id of ONE goal");
  refused("goal=a,b",                     "the id of ONE goal");
  refused("goal=a%20b",                   "urn:goal:a b");
}


COR_TEST(projections)
{
  params("pick=id,a{b,c{d}}&omit=e,f{g}");
  COR_CHECK_STR(corNgsild.pick, "id,a{b,c{d}}");
  COR_CHECK_STR(corNgsild.pickV[1], "a");
  COR_CHECK(corNgsild.pickV[2] == NULL);
  COR_CHECK_STR(corNgsild.pickTree->next->child->next->child->name, "d");
  COR_CHECK_STR(corNgsild.omit, "e,f{g}");
  COR_CHECK_STR(corNgsild.omitV[0], "e");
  COR_CHECK(corNgsild.omitV[1] == NULL);                // f is not omitted: only its g
  params("langProperties=a,b&expandValues=c&jsonKeys=d&geometryProperty=e&geoproperty=f&lang=en");
  COR_CHECK_STR(corNgsild.langPropertiesV[1], "b");
  COR_CHECK_STR(corNgsild.expandValuesV[0], "c");
  COR_CHECK_STR(corNgsild.jsonKeysV[0], "d");
  COR_CHECK_STR(corNgsild.geometryProperty, "e");
  COR_CHECK_STR(corNgsild.geoproperty, "f");
  COR_CHECK_STR(corNgsild.lang, "en");
  params("drop=a,b&keep=c");
  COR_CHECK_STR(corNgsild.dropV[1], "b");
  COR_CHECK_STR(corNgsild.keepV[0], "c");

  refused("pick=a{",  "?pick=: ");
  refused("omit=a{",  "?omit=: ");
}


COR_TEST(integers)
{
  params("limit=0&offset=7&lastN=1&firstN=2147483647&offsetN=0&hops=3&joinLevel=2");
  COR_CHECK_INT(corNgsild.limit, 0);
  COR_CHECK_INT(corNgsild.offset, 7);
  COR_CHECK_INT(corNgsild.lastN, 1);
  COR_CHECK_INT(corNgsild.firstN, 2147483647);
  COR_CHECK_INT(corNgsild.hops, 3);
  COR_CHECK_INT(corNgsild.hopsSet, true);
  COR_CHECK_INT(corNgsild.joinLevel, 2);

  static const char* nameV[] = { "limit", "offset", "lastN", "firstN", "offsetN", "hops", "joinLevel" };
  static const char* badV[]  = { "", "x", "-1", "1x", "1.5", "2147483648", "99999999999999999999" };
  for (unsigned int ix = 0; ix < sizeof(nameV) / sizeof(nameV[0]); ix++)
  {
    for (unsigned int bIx = 0; bIx < sizeof(badV) / sizeof(badV[0]); bIx++)
    {
      char p[64], text[64];

      snprintf(p, sizeof(p), "%s=%s", nameV[ix], badV[bIx]);
      snprintf(text, sizeof(text), "'%s' must be a ", nameV[ix]);
      refused(p, text);
    }
  }
  refused("lastN=0",      "'lastN' must be a positive integer (got '0')");
  refused("firstN=0",     "'firstN' must be a positive integer (got '0')");
  refused("joinLevel=0",  "'joinLevel' must be a positive integer (got '0')");
}


COR_TEST(booleans)
{
  params("count=true&sysAttrs=true&local=true&noForward=true&deleteAll=true&splitEntities=true&details=true");
  COR_CHECK(corNgsild.count && corNgsild.sysAttrs && corNgsild.local && corNgsild.noForward && corNgsild.deleteAll);
  COR_CHECK(corNgsild.splitEntitiesVal && corNgsild.splitEntitiesSet && corNgsild.details && corNgsild.detailsSet);
  params("count=false&sysAttrs=false&local=false&noForward=false&deleteAll=false&splitEntities=false&details=false");
  COR_CHECK(!corNgsild.count && !corNgsild.sysAttrs && !corNgsild.local && !corNgsild.noForward && !corNgsild.deleteAll);
  COR_CHECK(!corNgsild.splitEntitiesVal && corNgsild.splitEntitiesSet && !corNgsild.details && corNgsild.detailsSet);

  static const char* nameV[] = { "count", "sysAttrs", "local", "noForward", "deleteAll", "splitEntities", "details" };
  for (unsigned int ix = 0; ix < sizeof(nameV) / sizeof(nameV[0]); ix++)
  {
    char p[64], text[64];

    snprintf(text, sizeof(text), "'%s' must be 'true' or 'false'", nameV[ix]);
    snprintf(p, sizeof(p), "%s=True", nameV[ix]);
    refused(p, text);
    refused(nameV[ix], text);
  }
}


COR_TEST(formats)
{
  params("format=concise");
  COR_CHECK_INT(corNgsild.format, LdFormatConcise);
  params("format=");
  COR_CHECK_INT(corNgsild.format, LdFormatNone);
  invalid("format=xml", "unknown 'format' value 'xml'");

  static const struct { const char* p; LdFormat format; } oV[] =
  {
    { "options=keyValues",                 LdFormatSimplified },
    { "options=simplified",                LdFormatSimplified },
    { "options=concise",                   LdFormatConcise },
    { "options=sysAttrs,normalized",       LdFormatNormalized },
    { "options=temporalValues",            LdFormatTemporalValues },
    { "options=aggregatedValues",          LdFormatAggregatedValues },
    { "format=concise&options=keyValues",  LdFormatConcise },
    { "options=keyValues&format=concise",  LdFormatConcise },
    { "options=",                          LdFormatNone }
  };
  for (unsigned int ix = 0; ix < sizeof(oV) / sizeof(oV[0]); ix++)
  {
    params(oV[ix].p);
    COR_CHECK_INT(corNgsild.format, oV[ix].format);
  }

  params("options=sysAttrs,noOverwrite,update");
  COR_CHECK(corNgsild.sysAttrs && corNgsild.noOverwrite && corNgsild.upsertUpdate);
  invalid("options=keyValue",       "unknown 'options' token 'keyValue'");
  invalid("options=sysAttrs,,x",    "unknown 'options' token ''");
}


COR_TEST(entityMaps)
{
  params("entityMap=true&entityMapLifetime=PT1M");
  COR_CHECK_INT(corNgsild.entityMapCreate, true);
  COR_CHECK_INT(corNgsild.entityMapLifetimeNs, 60000000000LL);
  params("entityMap=false");
  COR_CHECK_INT(corNgsild.entityMapCreate, false);
  COR_CHECK(corNgsild.entityMapId == NULL);
  params("entityMap=urn:ngsi-ld:EntityMap:1");
  COR_CHECK_STR(corNgsild.entityMapId, "urn:ngsi-ld:EntityMap:1");
  refused("entityMap=1",            "'entityMap' must be");
  refused("entityMapLifetime=1M",   "must be an ISO 8601 duration; got '1M'");
}


COR_TEST(oneOfAList)
{
  params("kind=Cached&join=flat&timerel=between&timeproperty=modifiedAt&core=1.10");
  COR_CHECK_STR(corNgsild.kind, "Cached");
  COR_CHECK_STR(corNgsild.join, "flat");
  COR_CHECK_STR(corNgsild.timerel, "between");
  COR_CHECK_STR(corNgsild.timeproperty, "modifiedAt");
  COR_CHECK_STR(corNgsild.core, "1.10");
  params("kind=Hosted&join=inline&timerel=before&timeproperty=observedAt");
  params("kind=ImplicitlyCreated&join=@none&timerel=after&timeproperty=createdAt");
  params("timeproperty=deletedAt");

  refused("kind=hosted",            "'kind' must be");
  refused("join=nested",            "'join' must be");
  refused("timerel=during",         "timerel must be");
  refused("timeproperty=foundedAt", "timeproperty must be");
  refused("core=1",                 "major.minor");
  refused("core=1.",                "major.minor");
  refused("core=.9",                "major.minor");
  refused("core=1.9.0",             "major.minor");
  refused("core=v1.9",              "major.minor");
}


COR_TEST(times)
{
  params("timeAt=2021-01-01T00:00:00Z&endTimeAt=2021-01-02T00:00:00Z&observedAt=1970-01-01T00:00:01Z&aggrMethods=min,max&aggrPeriodDuration=P1D");
  COR_CHECK_INT(corNgsild.timeAtNs, 1609459200000000000LL);
  COR_CHECK_INT(corNgsild.endTimeAtNs, 1609545600000000000LL);
  COR_CHECK_INT(corNgsild.observedAtNs, 1000000000LL);
  COR_CHECK_STR(corNgsild.aggrMethodsV[1], "max");
  COR_CHECK_STR(corNgsild.aggrPeriodDuration, "P1D");

  refused("timeAt=2021",            "timeAt is not a valid ISO 8601 DateTime: '2021'");
  refused("endTimeAt=x",            "endTimeAt is not a valid ISO 8601 DateTime: 'x'");
  refused("observedAt=",            "observedAt query parameter is not a valid");
  refused("aggrPeriodDuration=1D",  "aggrPeriodDuration is not a valid ISO 8601 duration: '1D'");
}


COR_TEST(geoQueries)
{
  static const char* geometryV[] = { "Point", "MultiPoint", "LineString", "MultiLineString", "Polygon", "MultiPolygon" };

  for (unsigned int ix = 0; ix < sizeof(geometryV) / sizeof(geometryV[0]); ix++)
  {
    char p[128];

    snprintf(p, sizeof(p), "georel=within&geometry=%s&coordinates=[1,2]&orderGeometry=%s&orderFrom=[3,4]", geometryV[ix], geometryV[ix]);
    params(p);
    COR_CHECK_STR(corNgsild.geometry, geometryV[ix]);
    COR_CHECK_STR(corNgsild.orderGeometry, geometryV[ix]);
    COR_CHECK_STR(corNgsild.coordinates, "[1,2]");
    COR_CHECK_STR(corNgsild.orderFrom, "[3,4]");
    COR_CHECK(corNgsild.geoRel != NULL);
  }

  refused("georel=inside",                    "");
  refused("geometry=",                        "geometry value is empty");
  refused("geometry=point",                   "unsupported geometry type: 'point'");
  refused("coordinates=",                     "coordinates value is empty");
  refused("coordinates=1,2",                  "coordinates must be a JSON array");
  refused("orderFrom=",                       "orderFrom value is empty");
  refused("orderFrom=1,2",                    "orderFrom must be a JSON coordinates array");
  refused("orderGeometry=GeometryCollection", "unsupported orderGeometry type: 'GeometryCollection'");
}


COR_TEST(collation)
{
  params("collation=de-u-co-phonebk");
  COR_CHECK_STR(corNgsild.collation, "de-u-co-phonebk");
  refused("collation=de_DE!", "'collation' must be a BCP 47 language tag");
}


// -----------------------------------------------------------------------------
//
// TS 104-175 § 7.6.2.3
//
COR_TEST(orderBy)
{
  params("orderBy=name,age;desc,a.b;asc,address[city.street],location;dist-asc,here;dist-desc");
  COR_CHECK_INT(corNgsild.orderByCount, 6);

  LdOrderTerm* v = corNgsild.orderByV;
  COR_CHECK_STR(v[0].attrName, "name");
  COR_CHECK_INT(v[0].dir, LdOrderAsc);
  COR_CHECK_STR(v[1].attrName, "age");
  COR_CHECK_INT(v[1].dir, LdOrderDesc);
  COR_CHECK_STR(v[2].attrName, "a.b");
  COR_CHECK_INT(v[2].dir, LdOrderAsc);
  COR_CHECK_STR(v[3].attrName, "address");
  COR_CHECK_INT(v[3].valuePathN, 2);
  COR_CHECK_STR(v[3].valuePathV[0], "city");
  COR_CHECK_STR(v[3].valuePathV[1], "street");
  COR_CHECK_INT(v[3].byDistance, false);
  COR_CHECK_INT(v[4].dir, LdOrderAsc);
  COR_CHECK_INT(v[4].byDistance, true);
  COR_CHECK_INT(v[5].dir, LdOrderDesc);
  COR_CHECK_INT(v[5].byDistance, true);

  refused("orderBy=a[b",     "malformed trailing path");
  refused("orderBy=a[]",     "malformed trailing path");
  refused("orderBy=[b]",     "malformed trailing path");
  refused("orderBy=a[b]c",   "malformed trailing path");
}


COR_TEST(orderByOutsideTheGrammar)
{
  refused("orderBy=a;down",     "direction 'down'");
  refused("orderBy=a;",         "direction ''");
  refused("orderBy=a;DESC",     "direction 'DESC'");
  refused("orderBy=a;desc;asc", "direction 'desc;asc'");
  refused("orderBy=a[.]",       "malformed trailing path");
  refused("orderBy=a[b..c]",    "malformed trailing path");
  refused("orderBy=a[b.]",      "malformed trailing path");
  refused("orderBy=",           "empty attribute name");
  refused("orderBy=a,,b",       "empty attribute name");
  refused("orderBy=a,",         "empty attribute name");
  refused("orderBy=;desc",      "empty attribute name");
  refused("orderBy=a..b",       "empty attribute name");
  refused("orderBy=.a",         "empty attribute name");
  refused("orderBy=a.",         "empty attribute name");
}


COR_TEST(unknownNameIsNotTheHooks)
{
  params("foo=bar");
}


// -----------------------------------------------------------------------------
//
// contextFor - the @context a Link header gives
//
static bool contextFor(const char* link)
{
  testRequest("/ngsi-ld/v1/entities");
  corNgsild.contextP = NULL;
  corRest.in.httpHeaderCount = 0;
  corRest.in.httpHeaderV[0].key   = (char*) "Accept";
  corRest.in.httpHeaderV[0].value = (char*) "application/json";
  corRest.in.httpHeaderV[1].key   = (char*) "link";
  corRest.in.httpHeaderV[1].value = corAlloc(&corRest.kalloc, strlen(link) + 1);
  strcpy(corRest.in.httpHeaderV[1].value, link);
  corRest.in.httpHeaderCount = 2;

  bool ok = ldContextResolve();

  COR_CHECK_STR(corRest.in.httpHeaderV[1].value, link);                                // as it came
  COR_CHECK(corNgsild.contextP != NULL);
  COR_CHECK_INT(ldContextResolve(), corNgsild.contextUnavailableUrl == NULL);          // once is enough
  return ok;
}

#define REL ">; rel=\"http://www.w3.org/ns/json-ld#context\"; type=\"application/ld+json\""


COR_TEST(linkHeader)
{
  testContext = "{\"@context\": {\"a\": \"urn:x:a\"}}";
  COR_CHECK_INT(contextFor("<http://a.b/ctx1" REL), true);
  COR_CHECK_STR(corNgsild.contextP->url, "http://a.b/ctx1");

  // no @context in it
  COR_CHECK_INT(contextFor("<http://a.b/next>; rel=\"next\""), true);
  COR_CHECK(corNgsild.contextP == corLdCoreContext());
  testAccepted();

  static const struct { const char* link; const char* text; } badV[] =
  {
    { "http://a.b/ctx; rel=\"http://www.w3.org/ns/json-ld#context\"",  "must be enclosed in angle brackets" },
    { "<http://a.b/ctx; rel=\"http://www.w3.org/ns/json-ld#context\"", "must be enclosed in angle brackets" },
    { "<" REL,                                                         "is empty" },
    { "<http://a.b/c d" REL,                                           "not a valid URI reference" },
    { "<http://a.b/\"c" REL,                                           "not a valid URI reference" },
    { "<http://a.b/<c" REL,                                            "not a valid URI reference" },
    { "<http://a.b/\x7f" REL,                                          "not a valid URI reference" }
  };
  for (unsigned int ix = 0; ix < sizeof(badV) / sizeof(badV[0]); ix++)
  {
    COR_CHECK_INT(contextFor(badV[ix].link), false);
    COR_CHECK_INT(corNgsild.contextError, true);
    COR_CHECK(corNgsild.contextP == corLdCoreContext());
    testRejected(400, LD_ERROR_INVALID_REQUEST, badV[ix].text);
  }

  // not to be had: nothing raised, the caller decides
  testContext = NULL;
  COR_CHECK_INT(contextFor("<http://a.b/nowhere" REL), false);
  COR_CHECK_STR(corNgsild.contextUnavailableUrl, "http://a.b/nowhere");
  COR_CHECK(corNgsild.contextP == corLdCoreContext());
}


// -----------------------------------------------------------------------------
//
// RFC 8288: a Link header may have several links
//
COR_TEST(linkHeaderWithSeveralLinks)
{
  testContext = "{\"@context\": {\"a\": \"urn:x:a\"}}";
  COR_CHECK_INT(contextFor("<http://a.b/next>; rel=\"next\"; title=\"a, <b>\", <http://a.b/ctx2" REL), true);
  COR_CHECK_STR(corNgsild.contextP->url, "http://a.b/ctx2");
  COR_CHECK_INT(contextFor("<http://a.b/ctx3" REL ", <http://a.b/next>; rel=\"next\""), true);
  COR_CHECK_STR(corNgsild.contextP->url, "http://a.b/ctx3");
}


COR_TEST(theDefaultContext)
{
  testRequest("/ngsi-ld/v1/entities");
  corNgsild.contextP = NULL;
  COR_CHECK_INT(ldContextResolve(), true);
  COR_CHECK(corNgsild.contextP == corLdCoreContext());
  COR_CHECK(ldDefaultContext(&corRest.kalloc) == corLdCoreContext());

  ldDefaultContextUrl = (char*) "http://user:secret@a.b/default";
  corNgsild.contextP  = NULL;
  COR_CHECK_INT(ldContextResolve(), false);
  COR_CHECK_STR(corNgsild.contextUnavailableUrl, ldDefaultContextUrl);
  COR_CHECK(corNgsild.contextP == corLdCoreContext());
  COR_CHECK(ldDefaultContext(&corRest.kalloc) == corLdCoreContext());

  testContext = "{\"@context\": {\"a\": \"urn:x:a\"}}";
  ldDefaultContextUrl = (char*) "http://a.b/default2";
  corNgsild.contextP              = NULL;
  corNgsild.contextUnavailableUrl = NULL;
  COR_CHECK_INT(ldContextResolve(), true);
  COR_CHECK_STR(corNgsild.contextP->url, "http://a.b/default2");
  COR_CHECK(ldDefaultContext(&corRest.kalloc) == corNgsild.contextP);
  ldDefaultContextUrl = NULL;
}
