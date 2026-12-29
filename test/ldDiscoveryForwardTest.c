//
// FILE            ldDiscoveryForwardTest.c
//
// AUTHOR          Ken Zangelin
//
// Copyright 2026 Seamware
// SPDX-License-Identifier: Apache-2.0
//
// ldDiscoveryForward.c - TS 104-175 § 10.6: the types and the attributes the registered Context Sources know
//
#include "corNgsild/ldDiscoveryForward.h"                // ldDiscoveryForwardTypes
#include "corNgsild/ldRegCache.h"                        // ldRegCacheCreate

#include "testNgsild.C.h"                                // testInit, J, TestPeer
#include "mocks.h"                                       // reallocMock



#define CONTEXT_LINK "<" TEST_CONTEXT ">; rel=\"http://www.w3.org/ns/json-ld#context\"; type=\"application/ld+json\""

static LdRegCache* cacheP;
static TestPeer    peerV[8];
static int         peers = 0;

static void init(void)
{
  testInit();
  testForwarding();
  ldDistributed = true;
  cacheP        = ldRegCacheCreate();
}

static void done(void)
{
  for (int i = 0; i < peers; i++)
    testPeerStop(&peerV[i]);
  ldRegCacheRelease(cacheP);
  testRequestEnd();
}

static int members(CorNode* nodeP)
{
  int n = 0;

  for (CorNode* p = (nodeP != NULL) ? nodeP->value.head : NULL; p != NULL; p = p->next)
    ++n;
  return n;
}

// A Context Source that answers with 'json'
static TestPeer* source(const char* json, const char* more)
{
  TestPeer*   peerP     = &peerV[peers];
  char*       answer    = (char*) corAlloc(&corRest.kalloc, strlen(json) + 256);
  char        text[2048];

  sprintf(answer, "HTTP/1.1 200 OK\r\nConnection: close\r\nContent-Type: application/json\r\nContent-Length: %d\r\n\r\n", (int) strlen(json));
  char* bodyP = &answer[strlen(answer)];
  strcpy(bodyP, json);
  for (char* p = bodyP; *p != 0; p++) if (*p == '\'') *p = '"';

  const char** answerV = (const char**) corAlloc(&corRest.kalloc, sizeof(char*));
  answerV[0] = answer;
  testPeerStart(peerP, answerV, 1);
  snprintf(text, sizeof(text), "{'id':'urn:R%d','endpoint':'http://127.0.0.1:%d','information':[{'entities':[{'type':'T'}]}]%s}", peers, peerP->port, more);
  COR_CHECK(ldRegCacheItemAdd(cacheP, J(text), &corRest.kalloc) != NULL);
  ++peers;
  return peerP;
}

static bool asked(TestPeer* peerP, const char* line)
{
  char want[1024];

  snprintf(want, sizeof(want), "GET %s HTTP/1.1\r\n", line);
  if ((testPeerCount(peerP) == 1) && (strncmp(testPeerRequest(peerP, 0), want, strlen(want)) == 0))
    return true;

  printf("  not '%s' but '%.200s'\n", line, (testPeerCount(peerP) > 0) ? testPeerRequest(peerP, 0) : "nothing");
  return false;
}



#define TYPES "[{'@context':'x','id':'" EX "Building','type':'EntityType','typeName':'Building','attributeNames':['temperature','" EX "humidity',7]},"  \
              "{'id':'https://uri.etsi.org/ngsi-ld/default-context/Tower','typeName':'Tower','attributeNames':'none'},{'id':7},7]"

// The short names are read with the @context the source was asked in
COR_TEST(theTypes)
{
  init();
  testContext();
  TestPeer* aP = source(TYPES, "");
  TestPeer* bP = source("[{'id':'" EX "Building','attributeNames':['partOf','temperature']}]", "");

  CorNode* aggP = J("[{'typeIri':'" EX "Building','attrs':['" EX "name']}]");
  ldDiscoveryForwardTypes(aggP, cacheP, false, "me");
  COR_CHECK_STR(testPeerHeader(aP, 0, "Link"), CONTEXT_LINK);
  COR_CHECK(asked(aP, "/ngsi-ld/v1/types?details=true&hops=7"));
  COR_CHECK_INT(testPeerCount(bP), 1);
  COR_CHECK_INT(members(aggP), 2);
  CorNode* attrsP = M(aggP, "0|attrs");
  COR_CHECK_INT(members(attrsP), 4);                                     // each once
  static const char* attrV[] = { "name", "temperature", "humidity", "partOf" };
  for (int i = 0; i < 4; i++)
  {
    char iri[64];
    bool found = false;
    snprintf(iri, sizeof(iri), EX "%s", attrV[i]);
    for (CorNode* aP2 = attrsP->value.head; aP2 != NULL; aP2 = aP2->next)
      found = found || (strcmp(aP2->value.s, iri) == 0);
    COR_CHECK_STR((found == true) ? attrV[i] : S(attrsP), attrV[i]);
  }
  COR_CHECK_STR(S(M(aggP, "1")), "{'typeIri':'https://uri.etsi.org/ngsi-ld/default-context/Tower','attrs':[]}");

  aggP = J("[]");
  ldDiscoveryForwardTypes(aggP, cacheP, true, "me");
  COR_CHECK_INT(M(aggP, "0|entityCount")->value.i, 0);
  COR_CHECK(M(aggP, "0|attrTypes") != NULL);
  done();
}



COR_TEST(oneType)
{
  init();
  testContext();
  corNgsild.hopsSet = true;
  corNgsild.hops    = 3;
  TestPeer* aP = source("{'id':'" EX "Building','type':'EntityTypeInfo','typeName':'Building','entityCount':3,'attributeDetails':["
                        "{'id':'" EX "temperature','type':'Attribute','attributeName':'temperature','attributeTypes':['Property',7]},{'id':'" EX "humidity'},{'id':7},7]}", "");
  source("{'id':'" EX "Building','entityCount':2,'attributeDetails':[{'id':'" EX "temperature','attributeTypes':['Property','GeoProperty']}]}", "");
  source("{'id':'" EX "Building','entityCount':'x','attributeDetails':{}}", "");
  source("{'id':7}", "");
  source("[]", "");
  source("no json", "");

  CorNode* aggP = J("[{'typeIri':'" EX "Building','attrs':['" EX "temperature'],'attrTypes':{},'entityCount':1}]");
  ldDiscoveryForwardType(aggP, cacheP, EX "Building", "Building", NULL);
  COR_CHECK(asked(aP, "/ngsi-ld/v1/types/Building?hops=2"));
  COR_CHECK_INT(M(aggP, "0|entityCount")->value.i, 6);
  COR_CHECK_INT(members(M(aggP, "0|attrs")), 2);
  CorNode* tP = corTreeLookup(M(aggP, "0|attrTypes"), EX "temperature");
  COR_CHECK((tP != NULL) && (members(tP) == 2));

  // Not there: nothing to add
  static const char* notFoundV[] = { "HTTP/1.1 404 Not Found\r\nConnection: close\r\nContent-Length: 2\r\n\r\n{}" };
  testPeerStop(&peerV[5]);
  testPeerStart(&peerV[6], notFoundV, 1);
  char text[256];
  snprintf(text, sizeof(text), "{'id':'urn:R6','endpoint':'http://127.0.0.1:%d','information':[{'entities':[{'type':'T'}]}]}", peerV[6].port);
  ldRegCacheItemAdd(cacheP, J(text), &corRest.kalloc);

  // Not where there is no such counter
  aggP = J("[{'typeIri':'" EX "Building','attrs':[]}]");
  ldDiscoveryForwardType(aggP, cacheP, EX "Building", "Building", NULL);
  COR_CHECK_INT(members(M(aggP, "0|attrs")), 2);
  COR_CHECK_INT(testPeerCount(&peerV[6]), 1);
  testPeerStop(&peerV[6]);
  --peers;
  done();
}



// An IRI is one segment of the path, and a name is written in the @context the source is asked in
COR_TEST(theNameInTheUrl)
{
  init();
  static const char* iri = "https://other.org/a/Building#x?y";
  TestPeer* aP = source("{}", "");
  TestPeer* bP = source("{}", ",'contextSourceInfo':[{'key':'jsonldContext','value':'" TEST_CONTEXT "'}]");
  ldDiscoveryForwardType(J("[]"), cacheP, iri, iri, NULL);
  COR_CHECK(asked(aP, "/ngsi-ld/v1/types/https%3A%2F%2Fother%2Eorg%2Fa%2FBuilding%23x%3Fy?hops=7"));
  COR_CHECK_INT(testPeerCount(bP), 1);

  ldDiscoveryForwardAttr(J("[]"), cacheP, EX "temperature", EX "temperature", NULL);
  const char* reqP = testPeerRequest(aP, 1);
  COR_CHECK(strncmp(reqP, "GET /ngsi-ld/v1/attributes/https%3A%2F%2Fexample%2Eorg%2Ftemperature?hops=7 ", sizeof("GET /ngsi-ld/v1/attributes/https%3A%2F%2Fexample%2Eorg%2Ftemperature?hops=7 ") - 1) == 0);
  reqP = testPeerRequest(bP, 1);
  COR_CHECK(strncmp(reqP, "GET /ngsi-ld/v1/attributes/temperature?hops=7 ", sizeof("GET /ngsi-ld/v1/attributes/temperature?hops=7 ") - 1) == 0);
  COR_CHECK_STR(testPeerHeader(bP, 1, "Link"), CONTEXT_LINK);
  done();
}



// Whatever a name holds, it stays one segment of the path
COR_TEST(anOddName)
{
  init();
  testContext();
  TestPeer*   aP  = source("{}", "");
  const char* iri = "https://uri.etsi.org/ngsi-ld/default-context/a/b\r\nX-One: 1";
  ldDiscoveryForwardType(J("[]"), cacheP, iri, iri, NULL);
  COR_CHECK(asked(aP, "/ngsi-ld/v1/types/a%2Fb%0D%0AX-One%3A%201?hops=7"));
  COR_CHECK(testPeerHeader(aP, 0, "X-One") == NULL);
  done();
}



// A long name is asked for as it is
COR_TEST(aLongName)
{
  static char name[1501];
  static char line[1600];

  memset(name, 'n', 1500);
  init();
  TestPeer* aP = source("{}", "");
  ldDiscoveryForwardType(J("[]"), cacheP, name, name, NULL);
  snprintf(line, sizeof(line), "GET /ngsi-ld/v1/types/%s?hops=7 ", name);
  COR_CHECK((testPeerCount(aP) == 1) && (strncmp(testPeerRequest(aP, 0), line, strlen(line)) == 0));
  done();
}



COR_TEST(theAttributes)
{
  init();
  testContext();
  TestPeer* aP = source("[{'id':'" EX "temperature','type':'Attribute','attributeName':'temperature','typeNames':['Building',7,'" EX "Tower']},{'id':'" EX "humidity'},{'id':7}]",
                        ",'operations':['retrieveAttrTypeDetails']");
  source("{}", "");
  source("[]", ",'mode':'auxiliary'");

  CorNode* aggP = J("[{'attrIri':'" EX "temperature'}]");
  ldDiscoveryForwardAttrs(aggP, cacheP, false, NULL);
  COR_CHECK(asked(aP, "/ngsi-ld/v1/attributes?details=true&hops=7"));
  COR_CHECK_STR(S(aggP), "[{'attrIri':'" EX "temperature'},{'attrIri':'" EX "humidity'}]");
  COR_CHECK_INT(testPeerCount(&peerV[2]), 0);                                      // auxiliary: never

  aggP = J("[{'attrIri':'" EX "temperature','typeNames':['" EX "Tower'],'attrTypes':[],'attrCount':1}]");
  ldDiscoveryForwardAttrs(aggP, cacheP, true, NULL);
  COR_CHECK_STR(S(M(aggP, "0|typeNames")), "['" EX "Tower','" EX "Building']");
  COR_CHECK_STR(S(M(aggP, "1")), "{'attrIri':'" EX "humidity','typeNames':[],'attrTypes':[],'attrCount':0}");
  done();
}



COR_TEST(oneAttribute)
{
  init();
  testContext();
  TestPeer* aP = source("{'id':'" EX "temperature','type':'Attribute','attributeCount':3,'attributeTypes':['Property',7],'typeNames':['Building',7]}", ",'management':{'localOnly':true}");
  source("{'id':'" EX "temperature','attributeCount':'x','attributeTypes':'Property','typeNames':'Building'}", "");
  source("{'id':7}", "");
  source("[]", "");

  CorNode* aggP = J("[]");
  ldDiscoveryForwardAttr(aggP, cacheP, EX "temperature", "temperature", NULL);
  COR_CHECK(asked(aP, "/ngsi-ld/v1/attributes/temperature?hops=7&local=true"));
  COR_CHECK_STR(S(aggP), "[{'attrIri':'" EX "temperature','typeNames':['" EX "Building'],'attrTypes':['Property'],'attrCount':3}]");

  aggP = J("[{'attrIri':'" EX "temperature'}]");
  ldDiscoveryForwardAttr(aggP, cacheP, EX "temperature", "temperature", NULL);
  COR_CHECK_STR(S(aggP), "[{'attrIri':'" EX "temperature'}]");
  done();
}



// Not asked: no operation for it, no endpoint, itself; no hop left, or not distributed
COR_TEST(whoIsNotAsked)
{
  init();
  source("[]", ",'operations':['createEntity']");
  source("[]", ",'contextSourceAlias':'me'");
  ldRegCacheItemAdd(cacheP, J("{'id':'urn:R9','information':[{'entities':[{'type':'T'}]}]}"), &corRest.kalloc);

  CorNode* aggP = J("[]");
  for (int i = 0; i < 4; i++)
  {
    corNgsild.hopsSet = (i == 1);
    corNgsild.hops    = 0;
    ldDistributed     = (i != 2);
    LdRegCache* cP    = (i != 3) ? cacheP : NULL;
    COR_CHECK_INT(ldDiscoveryShouldForward(), (i == 0) || (i == 3));
    ldDiscoveryForwardTypes(aggP, cP, true, "me");
    ldDiscoveryForwardType(aggP, cP, "T", NULL, "me");
    ldDiscoveryForwardAttrs(aggP, cP, true, "me");
    ldDiscoveryForwardAttr(aggP, cP, "a", NULL, "me");
  }
  COR_CHECK_INT(testPeerCount(&peerV[0]) + testPeerCount(&peerV[1]), 0);
  COR_CHECK_STR(S(aggP), "[]");
  done();
}



#if defined(__linux__)    // mocks
static void* noRealloc(void* p, size_t size) { (void) p; (void) size; return NULL; }

COR_TEST(outOfMemory)
{
  init();
  source("[]", "");
  reallocMock = noRealloc;
  ldDiscoveryForwardTypes(J("[]"), cacheP, true, NULL);
  reallocMock = NULL;
  COR_CHECK_INT(testPeerCount(&peerV[0]), 0);
  done();
}
#endif  // mocks


// More registrations than the array starts with
COR_TEST(manySources)
{
  init();
  TestPeer* aP = source("[]", "");
  for (int i = 0; i < 20; i++)
  {
    char text[256];
    snprintf(text, sizeof(text), "{'id':'urn:M%d','endpoint':'http://127.0.0.1:%d','information':[{'entities':[{'type':'T'}]}]}", i, aP->port);
    ldRegCacheItemAdd(cacheP, J(text), &corRest.kalloc);
  }
  ldDiscoveryForwardTypes(J("[]"), cacheP, true, NULL);
  COR_CHECK_INT(testPeerCount(aP), 21);
  done();
}
