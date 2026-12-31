//
// FILE            ldDistOpTest.c
//
// AUTHOR          Ken Zangelin
//
// Copyright 2026 Seamware
// SPDX-License-Identifier: Apache-2.0
//
// ldDistOp.c
//
#include "corNgsild/ldDistOp.h"                          // ldDistOpSendMulti
#include "corNgsild/ldRegCache.h"                        // ldRegCacheCreate

#include "testNgsild.C.h"                                // testInit, J, TestPeer
#include "mocks.h"                                       // corRestProcessInProcessMock



#define ANSWER(status, headers, body, len)  "HTTP/1.1 " status "\r\nConnection: close\r\nContent-Length: " len "\r\n" headers "\r\n" body
#define CONTEXT_LINK                        "<http://c.d/ctx>; rel=\"http://www.w3.org/ns/json-ld#context\"; type=\"application/ld+json\""

static LdRegCache* cacheP;

static void init(void)
{
  testInit();
  testForwarding();
  ldDistributed = true;
  cacheP        = ldRegCacheCreate();
}

static void done(void)
{
  ldRegCacheRelease(cacheP);
  testRequestEnd();
}

static LdRegCacheItem* reg(const char* id, const char* endpoint, const char* members)
{
  char json[2048];

  snprintf(json, sizeof(json), "{'id':'%s','contextSourceAlias':'other','endpoint':'%s','information':[{'entities':[{'type':'T'}]}]%s%s}", id, endpoint, (members[0] != 0) ? "," : "", members);
  return ldRegCacheItemAdd(cacheP, J(json), &corRest.kalloc);
}

static void requestHeader(const char* key, const char* value)
{
  corRest.in.httpHeaderV[corRest.in.httpHeaderCount].key   = (char*) key;
  corRest.in.httpHeaderV[corRest.in.httpHeaderCount].value = (char*) value;
  corRest.in.httpHeaderCount++;
}

static LdDistOpBatchItem* items(int n)
{
  LdDistOpBatchItem* itemV = (LdDistOpBatchItem*) corAlloc(&corRest.kalloc, n * sizeof(LdDistOpBatchItem));

  memset(itemV, 0, n * sizeof(LdDistOpBatchItem));
  return itemV;
}



// TS 104-175 § 9.7: a source met before is not asked again
COR_TEST(loops)
{
  init();

  LdRegCacheItem* csr     = reg("urn:R1", "http://a", "");
  LdRegCacheItem* rewrite = reg("urn:R2", "http://a", "'tenant':'t9'");

  COR_CHECK(ldDistOpLoopDetected(NULL)       == false);
  COR_CHECK(ldDistOpLoopDetected("me")       == false);
  COR_CHECK(ldDistOpCsrWouldLoop(NULL, "me") == false);
  COR_CHECK(ldDistOpCsrWouldLoop(csr, NULL)  == false);
  COR_CHECK(ldDistOpCsrWouldLoop(csr, "me")  == false);
  COR_CHECK(ldDistOpCsrWouldLoop(csr, "other") == true);

  requestHeader("X-First", "1");
  requestHeader("Via", "1.1 me, 1.1 other");
  COR_CHECK(ldDistOpLoopDetected("me")      == true);
  COR_CHECK(ldDistOpCsrWouldLoop(csr, "x")  == true);

  // On a tenant, the alias of the source is its tenant's (§ 5.2.6.5.6)
  requestHeader("NGSILD-Tenant", "t1");
  COR_CHECK(ldDistOpCsrWouldLoop(csr, "x")           == false);
  COR_CHECK(ldDistOpCsrWouldLoop(csr, "other:t1")    == true);
  COR_CHECK(ldDistOpCsrWouldLoop(rewrite, "other")   == true);   // asked with that tenant, its answer is that tenant's

  csr->csourceAlias = NULL;                                      // not known (yet)
  COR_CHECK(ldDistOpCsrWouldLoop(csr, "other") == false);
  done();
}



COR_TEST(whoseEndpoint)
{
  COR_CHECK(ldDistOpEndpointIsSelf("http://h:1") == false);      // this broker's own is not known
  ldBrokerHttpEndpoint = "http://Host:1026";
  COR_CHECK(ldDistOpEndpointIsSelf(NULL)                     == false);
  COR_CHECK(ldDistOpEndpointIsSelf("http://host:1026")       == true);
  COR_CHECK(ldDistOpEndpointIsSelf("http://host:1026/x/y")   == true);
  COR_CHECK(ldDistOpEndpointIsSelf("http://host:10260")      == false);
  COR_CHECK(ldDistOpEndpointIsSelf("https://host:1026")      == false);
  COR_CHECK(ldDistOpEndpointIsSelf("host")                   == false);
}



// § 5.2.6.6.6, § 8.6: a source registered localOnly is asked for its own data only
COR_TEST(theLocalScope)
{
  init();

  LdRegCacheItem* any   = reg("urn:R1", "http://a", "");
  LdRegCacheItem* local = reg("urn:R2", "http://a", "'management':{'localOnly':true}");
  struct { const char* url; const char* sent; } v[] =
  {
    { "http://a/ngsi-ld/v1/entities",                      "http://a/ngsi-ld/v1/entities?local=true"                       },
    { "http://a/ngsi-ld/v1/entities/urn:E1?type=T",        "http://a/ngsi-ld/v1/entities/urn:E1?type=T&local=true"         },
    { "http://a/ngsi-ld/v1/temporal/entities",             "http://a/ngsi-ld/v1/temporal/entities?local=true"              },
    { "http://a/x/ngsi-ld/v1/entities?local=true",         "http://a/x/ngsi-ld/v1/entities?local=true"                     },
    { "http://a/ngsi-ld/v1/entities?type=T&local=true&a=b", "http://a/ngsi-ld/v1/entities?type=T&local=true&a=b"           },
    { "http://a/ngsi-ld/v1/entities?q=x&local=trueish",    "http://a/ngsi-ld/v1/entities?q=x&local=trueish&local=true"     },
    { "http://a/ngsi-ld/v1/entitiesX",                     "http://a/ngsi-ld/v1/entitiesX"                                 },
    { "http://a/ngsi-ld/v1/subscriptions",                 "http://a/ngsi-ld/v1/subscriptions"                             },
    { "http://a/other",                                    "http://a/other"                                                },
    { "http://a",                                          "http://a"                                                      },
    { "/ngsi-ld/v1/types",                                 "/ngsi-ld/v1/types?local=true"                                  }
  };

  for (int i = 0; i < (int) (sizeof(v) / sizeof(v[0])); i++)
  {
    COR_CHECK_STR(ldDistOpLocalScopeUrl(local, v[i].url), v[i].sent);
    COR_CHECK_STR(ldDistOpLocalScopeUrl(any, v[i].url), v[i].url);
  }
  COR_CHECK(ldDistOpLocalScopeUrl(local, NULL) == NULL);
  COR_CHECK_STR(ldDistOpLocalScopeUrl(NULL, "u"), "u");
  done();
}



COR_TEST(theCooldown)
{
  init();

  LdRegCacheItem* csr = reg("urn:R1", "http://127.0.0.1:1", "'management':{'cooldown':60000}");
  struct timespec now;

  clock_gettime(CLOCK_REALTIME, &now);
  COR_CHECK(ldDistOpCsrInCooldown(csr) == false);                // has not failed
  csr->lastFailure = (uint64_t) now.tv_sec * 1000000000ULL;
  COR_CHECK(ldDistOpCsrInCooldown(csr) == true);
  csr->modifiedAt = csr->lastFailure + 1;                        // a PATCH since
  COR_CHECK(ldDistOpCsrInCooldown(csr) == false);
  csr->modifiedAt  = 0;
  csr->lastFailure -= 61000000000ULL;
  COR_CHECK(ldDistOpCsrInCooldown(csr) == false);
  csr->cooldownMs = 0;
  csr->lastFailure = (uint64_t) now.tv_sec * 1000000000ULL;
  COR_CHECK(ldDistOpCsrInCooldown(csr) == false);

  // Declined is not an attempt
  const char* detail = NULL;
  csr->cooldownMs = 60000;
  COR_CHECK_INT(ldDistOpSendReceive(csr, CorVerbGet, "http://127.0.0.1:1/ngsi-ld/v1/entities", NULL, 0, "me", &detail, NULL, NULL), 504);
  COR_CHECK(strstr(detail, "cooldown") != NULL);

  LdDistOpBatchItem*  itemV = items(1);
  LdDistOpBatchResult result;
  itemV[0].csr = csr;
  itemV[0].url = "http://127.0.0.1:1/ngsi-ld/v1/entities";
  COR_CHECK_INT(ldDistOpSendMulti(itemV, 1, CorVerbGet, "me", &result), 0);
  COR_CHECK_INT(result.statusCode, 504);
  COR_CHECK_INT(csr->timesSent, 0);
  COR_CHECK(ldDistOpWarnings(itemV, &result, 1) == NULL);
  done();
}



// § 9.5.1, § 9.5.2: what a forwarded request says of itself
COR_TEST(theHeaders)
{
  init();

  const char* answerV[] = { ANSWER("200 OK", "", "[]", "2") };
  TestPeer    peer;

  testPeerStart(&peer, answerV, 1);
  requestHeader("Via", "1.1 first");
  requestHeader("X-Token", "abcd");
  requestHeader("NGSILD-Tenant", "t1");

  LdRegCacheItem* csr = reg("urn:R1", peer.url,
    "'contextSourceInfo':[{'key':'X-Token','value':'urn:ngsi-ld:request'},{'key':'X-None','value':'urn:ngsi-ld:request'},{'key':'X-Mine','value':'v'},"
    "{'key':'Content-Length','value':'999'},{'key':'NGSILD-Tenant','value':'bad'},{'key':'accept','value':'application/ld+json'}]");
  char  url[256];
  char* body    = NULL;
  int   bodyLen = 0;

  snprintf(url, sizeof(url), "%s/ngsi-ld/v1/entities", peer.url);
  COR_CHECK_INT(ldDistOpSendReceive(csr, CorVerbPost, url, "{}", 2, "me", NULL, &body, &bodyLen), 200);
  COR_CHECK_STR(body, "[]");
  COR_CHECK_INT(bodyLen, 2);

  const char* req = testPeerRequest(&peer, 0);
  COR_CHECK(strncmp(req, "POST /ngsi-ld/v1/entities HTTP/1.1\r\n", 36) == 0);
  COR_CHECK(strcasestr(req, "\r\nContent-Type: application/json\r\n")    != NULL);
  COR_CHECK(strcasestr(req, "\r\nAccept: application/ld+json\r\n")       != NULL);
  COR_CHECK(strcasestr(req, "\r\nLink: <https://uri.etsi.org/ngsi-ld/")  != NULL);
  COR_CHECK(strcasestr(req, "\r\nVia: 1.1 first\r\n")                    != NULL);
  COR_CHECK(strcasestr(req, "\r\nVia: 1.1 me\r\n")                       != NULL);
  COR_CHECK(strcasestr(req, "\r\nNGSILD-Tenant: t1\r\n")                 != NULL);
  COR_CHECK(strcasestr(req, "\r\nX-Token: abcd\r\n")                     != NULL);
  COR_CHECK(strcasestr(req, "\r\nX-Mine: v\r\n")                         != NULL);
  COR_CHECK(strcasestr(req, "X-None")                                    == NULL);
  COR_CHECK(strcasestr(req, "\r\nContent-Length: 2\r\n")                  != NULL);
  COR_CHECK(strcasestr(req, ": 999\r\n")                               == NULL);    // not "999" alone: the peer's port, in Host, may have it
  COR_CHECK(strcasestr(req, "bad")                                       == NULL);

  // The source's own tenant and @context; JSON-LD: the @context in the body, no Link
  csr = reg("urn:R2", peer.url, "'tenant':'t2','contextSourceInfo':[{'key':'jsonldContext','value':'http://context.test/building.jsonld'},{'key':'contentType','value':'application/ld+json'}]");
  ldDistOpSendReceive(csr, CorVerbPost, url, "{}", 2, NULL, NULL, NULL, NULL);
  req = testPeerRequest(&peer, 1);
  COR_CHECK(strcasestr(req, "\r\nNGSILD-Tenant: t2\r\n")                        != NULL);
  COR_CHECK(strcasestr(req, "\r\nContent-Type: application/json\r\n")           != NULL);
  COR_CHECK(strcasestr(req, "\r\nLink: <http://context.test/building.jsonld>")  != NULL);
  COR_CHECK(strcasestr(req, "\r\nAccept: application/json\r\n")                 != NULL);
  COR_CHECK(strcasestr(req, "\r\nVia: 1.1 me")                                  == NULL);

  csr = reg("urn:R3", peer.url, "'contextSourceInfo':[{'key':'contentType','value':'application/ld+json'}]");
  ldDistOpSendReceive(csr, CorVerbPost, url, "{}", 2, NULL, NULL, NULL, NULL);
  req = testPeerRequest(&peer, 2);
  COR_CHECK(strcasestr(req, "\r\nContent-Type: application/ld+json\r\n") != NULL);
  COR_CHECK(strcasestr(req, "\r\nLink:")                                 == NULL);

  // A request without a body has no @context in it: the Link says it, whatever the type of the source's bodies
  ldDistOpSendReceive(csr, CorVerbGet, url, NULL, 0, NULL, NULL, NULL, NULL);
  req = testPeerRequest(&peer, 3);
  COR_CHECK(strcasestr(req, "\r\nContent-Type:") == NULL);
  COR_CHECK(strcasestr(req, "\r\nLink:")         != NULL);

  // The caller's own headers on top
  CorRestKeyValue extra = { .key = (char*) "NGSILD-EntityMap", .value = (char*) "urn:M1" };
  ldDistOpSendReceiveEx(csr, CorVerbGet, url, NULL, 0, NULL, &extra, 1, NULL, NULL, NULL);
  COR_CHECK(strcasestr(testPeerRequest(&peer, 4), "\r\nNGSILD-EntityMap: urn:M1\r\n") != NULL);

  COR_CHECK_INT(csr->timesSent, 3);
  COR_CHECK_INT(csr->timesFailed, 0);
  COR_CHECK(csr->lastSuccess > 0);
  testPeerStop(&peer);
  done();
}



COR_TEST(oneRequestThatFails)
{
  init();

  const char* answerV[] = { ANSWER("404 Not Found", "", "{}", "2"), NULL };
  TestPeer    peer;
  const char* detail = NULL;
  char*       body   = NULL;
  int         len    = 0;
  char        url[256];

  testPeerStart(&peer, answerV, 2);
  snprintf(url, sizeof(url), "%s/ngsi-ld/v1/entities/urn:E1?a=b&c=d", peer.url);
  LdRegCacheItem* csr = reg("urn:R1", peer.url, "");

  COR_CHECK_INT(ldDistOpSendReceive(csr, CorVerbGet, url, NULL, 0, "me", &detail, &body, &len), 404);
  COR_CHECK_STR(body, "{}");
  COR_CHECK_INT(csr->timesSent, 1);
  COR_CHECK_INT(csr->timesFailed, 1);
  COR_CHECK(csr->lastFailure > 0);

  COR_CHECK_INT(ldDistOpSendReceive(csr, CorVerbGet, url, NULL, 0, "me", &detail, &body, &len), 502);
  COR_CHECK(detail != NULL);
  COR_CHECK(body == NULL);
  COR_CHECK_INT(csr->timesFailed, 2);

  csr = reg("urn:R2", "noscheme://a", "");
  COR_CHECK_INT(ldDistOpSendReceive(csr, CorVerbGet, "noscheme://a/x", NULL, 0, "me", &detail, NULL, NULL), 502);
  COR_CHECK_STR(detail, "no forwarding plugin available for endpoint");
  COR_CHECK_INT(ldDistOpSendReceive(csr, CorVerbGet, "noscheme://a/x", NULL, 0, "me", NULL, NULL, NULL), 502);

  testPeerStop(&peer);
  done();
}



// -----------------------------------------------------------------------------
//
// A transport of trees, as cor:// is one; "twice" also has start and wait
//
static int treeMode = 0;      // 0: a tree, 1: a text, 2: an error with a detail, 3: an error without, 4: no body

static int treeSend(LdForwardRequest* reqP, LdForwardResponse* respP)
{
  static CorRestKeyValue headerV[4] =
  {
    { .key = (char*) "Link",                 .value = (char*) CONTEXT_LINK },
    { .key = (char*) "NGSILD-Results-Count", .value = (char*) " 17 " },
    { .key = (char*) "NGSILD-EntityMap",     .value = (char*) "urn:M7" },
    { .key = NULL }
  };

  (void) reqP;
  respP->statusCode  = 200;
  respP->headerV     = headerV;
  respP->headerCount = 4;

  if      (treeMode == 0) respP->bodyTree = J("[{'id':'urn:E1'}]");
  else if (treeMode == 1) { respP->body = corAllocStrdup(respP->allocP, "[1,2]"); respP->bodyLen = 5; }
  else if (treeMode == 2) { strcpy(respP->errorDetail, "it broke"); return 1; }
  else if (treeMode == 3) respP->error = 7;
  else                    respP->statusCode = 404;

  return 0;
}

static int started = 0;

static void* treeStart(LdForwardRequest* reqP, CorAlloc* kaP, char* errorDetail, int errorDetailSize)
{
  (void) reqP;
  (void) kaP;
  snprintf(errorDetail, errorDetailSize, "not now");
  return (treeMode == 9) ? NULL : &started;
}

static int treeWait(void* handle, LdForwardResponse* respP)
{
  ++*(int*) handle;
  return treeSend(NULL, respP);
}

static void treePlugins(void)
{
  static const char* const        treeV[]  = { "tree", NULL };
  static const char* const        twiceV[] = { "twice", NULL };
  static const LdForwardingPlugin tree     = { .alias = "tree",  .schemes = treeV,  .send = treeSend };
  static const LdForwardingPlugin twice    = { .alias = "twice", .schemes = twiceV, .send = treeSend, .start = treeStart, .wait = treeWait };

  COR_CHECK(ldForwardingRegister(&tree)  == true);
  COR_CHECK(ldForwardingRegister(&twice) == true);
}

COR_TEST(aTransportOfTrees)
{
  init();
  treePlugins();

  LdRegCacheItem*     tree  = reg("urn:R1", "tree://a", "");
  LdRegCacheItem*     twice = reg("urn:R2", "twice://a", "");
  LdRegCacheItem*     none  = reg("urn:R3", "none://u:secret@a", "");
  char*               body  = NULL;
  int                 len   = 0;
  LdDistOpBatchItem*  itemV = items(3);
  LdDistOpBatchResult resultV[3];

  // One request: its caller takes text
  COR_CHECK_INT(ldDistOpSendReceive(tree, CorVerbGet, "tree://a/x", NULL, 0, "me", NULL, &body, &len), 200);
  COR_CHECK_STR(body, "[{\"id\":\"urn:E1\"}]");
  COR_CHECK_INT(len, 17);

  // Many: the tree as it is
  itemV[0].csr = tree;
  itemV[0].url = "tree://a/x";
  itemV[1].csr = twice;
  itemV[1].url = "twice://a/x";
  itemV[2].csr = none;
  itemV[2].url = "none://u:secret@a/x";
  COR_CHECK_INT(ldDistOpSendMulti(itemV, 3, CorVerbGet, "me", resultV), 0);
  COR_CHECK_INT(started, 1);
  for (int i = 0; i < 2; i++)
  {
    COR_CHECK_INT(resultV[i].statusCode, 200);
    COR_CHECK_STR(S(resultV[i].responseTree), "[{'id':'urn:E1'}]");
    COR_CHECK_STR(resultV[i].responseContextUrl, "http://c.d/ctx");
    COR_CHECK(resultV[i].resultsCountGiven == true);
    COR_CHECK_INT(resultV[i].resultsCount, 17);
    COR_CHECK_STR(resultV[i].entityMap, "urn:M7");
    COR_CHECK(resultV[i].requestContextP == corLdCoreContext());
  }
  COR_CHECK_INT(resultV[2].statusCode, 0);
  COR_CHECK_INT(none->timesFailed, 1);
  COR_CHECK_STR(ldDistOpWarnings(itemV, resultV, 3), "299 a \"The registration endpoint's scheme is not supported by this broker\"");

  // Text, cut off when it is longer than the request can take; and a tree
  treeMode = 1;
  COR_CHECK_INT(ldDistOpSendMultiMax(itemV, 2, CorVerbGet, "me", resultV, 5), 0);
  COR_CHECK_STR(S(resultV[0].responseTree), "[1,2]");
  COR_CHECK(resultV[1].tooLarge == false);
  COR_CHECK_INT(ldDistOpSendMultiMax(itemV, 2, CorVerbGet, "me", resultV, 4), 0);
  COR_CHECK(resultV[0].tooLarge == true);
  COR_CHECK(resultV[1].tooLarge == true);
  COR_CHECK(resultV[0].responseTree == NULL);
  COR_CHECK_INT(resultV[0].statusCode, 0);
  COR_CHECK_INT(tree->timesFailed, 0);
  treeMode = 0;
  COR_CHECK_INT(ldDistOpSendMultiMax(itemV, 1, CorVerbGet, "me", resultV, 4), 0);
  COR_CHECK(resultV[0].tooLarge == true);

  // The failures
  treeMode = 2;
  ldDistOpSendMulti(itemV, 2, CorVerbGet, "me", resultV);
  COR_CHECK_STR(resultV[0].errorDetail, "it broke");
  COR_CHECK_STR(resultV[1].errorDetail, "it broke");
  COR_CHECK_INT(tree->timesFailed, 1);
  treeMode = 3;
  ldDistOpSendMulti(itemV, 1, CorVerbGet, "me", resultV);
  COR_CHECK_STR(resultV[0].errorDetail, "transport failure");
  treeMode = 4;
  ldDistOpSendMulti(itemV, 1, CorVerbGet, "me", resultV);
  COR_CHECK_INT(resultV[0].statusCode, 404);
  COR_CHECK(ldDistOpWarnings(itemV, resultV, 1) == NULL);         // no data there: no failure (TS 104-176 § 6.3.5)

  // It cannot be started now: sent, and waited for, as the transports without a start
  treeMode = 9;
  started  = 0;
  ldDistOpSendMulti(&itemV[1], 1, CorVerbGet, "me", resultV);
  COR_CHECK_INT(started, 0);
  COR_CHECK_INT(resultV[0].statusCode, 404);
  done();
}



COR_TEST(manyAtOnce)
{
  init();

  const char* okV[]    = { ANSWER("200 OK", "Link: <http://next/page>; rel=\"next\", " CONTEXT_LINK "\r\nNGSILD-Results-Count: 3\r\nNGSILD-EntityMap: urn:M1\r\n", "[{\"id\":\"urn:E1\"}]", "17") };
  const char* wrongV[] = { ANSWER("200 OK", "Link: no link; json-ld#context\r\nNGSILD-Results-Count: many\r\n", "[{\"id\"", "6") };
  const char* badV[]   = { ANSWER("403 Forbidden", "Link: <http://x\r\nLink: <http://x>; rel=\"next\"\r\nNGSILD-Results-Count: 3x\r\n", "", "0") };
  const char* cutV[]   = { NULL };
  const char* slowV[]  = { "-3000" };
  TestPeer    peerV[5];
  char        urlV[7][128];
  LdDistOpBatchItem*  itemV = items(7);
  LdDistOpBatchResult resultV[7];

  testPeerStart(&peerV[0], okV, 1);
  testPeerStart(&peerV[1], wrongV, 1);
  testPeerStart(&peerV[2], badV, 1);
  testPeerStart(&peerV[3], cutV, 1);
  testPeerStart(&peerV[4], slowV, 1);

  for (int i = 0; i < 5; i++)
  {
    char id[32];

    snprintf(id, sizeof(id), "urn:R%d", i);
    snprintf(urlV[i], sizeof(urlV[i]), "%s/ngsi-ld/v1/entities?type=T", peerV[i].url);
    itemV[i].csr = reg(id, peerV[i].url, (i == 4) ? "'management':{'timeout':200}" : "'management':{'timeout':2000}");
    itemV[i].url = urlV[i];
  }
  itemV[0].hasVerb   = true;
  itemV[0].verb      = CorVerbPost;
  itemV[0].body      = "{}";
  itemV[0].bodyLen   = 2;
  itemV[0].entityMap = "urn:M9";
  itemV[5].csr = reg("urn:R5", "http://u:secret@", "");          // no host
  itemV[5].url = "http://";
  itemV[6].csr = itemV[2].csr;
  itemV[6].url = urlV[2];

  COR_CHECK_INT(ldDistOpSendMulti(itemV, 7, CorVerbGet, "me", resultV), 0);

  COR_CHECK_INT(resultV[0].statusCode, 200);
  COR_CHECK_STR(S(resultV[0].responseTree), "[{'id':'urn:E1'}]");
  COR_CHECK_STR(resultV[0].responseContextUrl, "http://c.d/ctx");
  COR_CHECK_INT(resultV[0].resultsCount, 3);
  COR_CHECK_STR(resultV[0].entityMap, "urn:M1");
  COR_CHECK(strncmp(testPeerRequest(&peerV[0], 0), "POST ", 5) == 0);
  COR_CHECK(strcasestr(testPeerRequest(&peerV[0], 0), "\r\nNGSILD-EntityMap: urn:M9\r\n") != NULL);
  COR_CHECK(itemV[0].csr->lastSuccess > 0);

  COR_CHECK_INT(resultV[1].statusCode, 502);                      // no JSON
  COR_CHECK(resultV[1].responseTree == NULL);
  COR_CHECK(resultV[1].responseContextUrl == NULL);
  COR_CHECK(resultV[1].resultsCountGiven == false);
  COR_CHECK(strncmp(testPeerRequest(&peerV[1], 0), "GET ", 4) == 0);

  COR_CHECK_INT(resultV[2].statusCode, 403);
  COR_CHECK(resultV[2].responseContextUrl == NULL);
  COR_CHECK(resultV[2].resultsCountGiven == false);
  COR_CHECK_INT(itemV[2].csr->timesFailed, 2);

  COR_CHECK_INT(resultV[3].statusCode, 0);
  COR_CHECK(resultV[3].errorDetail != NULL);
  COR_CHECK(resultV[3].timedOut == false);

  COR_CHECK_INT(resultV[4].statusCode, 0);
  COR_CHECK(resultV[4].timedOut == true);
  COR_CHECK_INT(itemV[4].csr->timesFailed, 1);

  COR_CHECK_INT(resultV[5].statusCode, 0);
  COR_CHECK(resultV[5].errorDetail != NULL);

  // TS 104-176 § 6.3.5: a warning for each source that was not as it should be
  char expected[1024];
  int  p1 = peerV[1].port;
  int  p2 = peerV[2].port;
  snprintf(expected, sizeof(expected),
           "111 127.0.0.1:%d \"An invalid response payload was received from the registration endpoint\", "
           "299 127.0.0.1:%d \"An error response was received from the registration endpoint\", "
           "199 127.0.0.1:%d \"No response was received from the registration endpoint within the timeout period\", "
           "199 127.0.0.1:%d \"No response was received from the registration endpoint within the timeout period\"", p1, p2, peerV[3].port, peerV[4].port);
  COR_CHECK_STR(ldDistOpWarnings(itemV, resultV, 5), expected);

  // Longer than the request can take: not read further, and no failure of the source's
  int failed = itemV[0].csr->timesFailed;
  COR_CHECK_INT(ldDistOpSendMultiMax(itemV, 1, CorVerbGet, "me", resultV, 5), 0);
  COR_CHECK(resultV[0].tooLarge == true);
  COR_CHECK_INT(itemV[0].csr->timesFailed, failed);

  COR_CHECK_INT(ldDistOpSendMulti(itemV, 0, CorVerbGet, "me", resultV), 0);

  for (int i = 0; i < 5; i++)
    testPeerStop(&peerV[i]);
  done();
}



// A warning goes to the client: the agent is a host, never the user and password of the endpoint
COR_TEST(theWarningsAgent)
{
  init();

  struct { const char* endpoint; const char* agent; } v[] =
  {
    { "http://user:secret@host:1026/x", "host:1026" },
    { "http://user@host",               "host"      },
    { "http://host/a@b",                "host"      },
    { "host:7",                         "host:7"    },
    { "http:///x",                      "-"         }
  };

  LdDistOpBatchItem*  itemV  = items(1);
  LdDistOpBatchResult result = { .statusCode = 500 };
  char                expected[256];

  for (int i = 0; i < (int) (sizeof(v) / sizeof(v[0])); i++)
  {
    itemV[0].csr = reg("urn:R1", v[i].endpoint, "");
    snprintf(expected, sizeof(expected), "299 %s \"An error response was received from the registration endpoint\"", v[i].agent);
    COR_CHECK_STR(ldDistOpWarnings(itemV, &result, 1), expected);
  }

  itemV[0].csr->endpoint = NULL;
  COR_CHECK(strncmp(ldDistOpWarnings(itemV, &result, 1), "299 - ", 6) == 0);

  char longEndpoint[400] = "http://";
  memset(&longEndpoint[7], 'h', 300);
  itemV[0].csr = reg("urn:R1", longEndpoint, "");
  COR_CHECK_INT(strlen(ldDistOpWarnings(itemV, &result, 1)), strlen("299 ") + 127 + strlen(" \"An error response was received from the registration endpoint\""));

  result.statusCode = 201;
  COR_CHECK(ldDistOpWarnings(itemV, &result, 1) == NULL);
  done();
}



#if defined(__linux__)    // mocks
// -----------------------------------------------------------------------------
//
// The broker as its own context source: no request to itself over the network
//
static int  selfStatus = 200;
static char selfSeen[256];

static int self(CorRestVerb verb, const char* path, CorRestKeyValue* hV, int hN, const char* body, int bodyLen, CorAlloc* kaP, char** bP, int* bLenP, CorRestKeyValue** rhP, int* rhN)
{
  (void) hV;
  (void) hN;
  (void) body;
  (void) bodyLen;
  snprintf(selfSeen, sizeof(selfSeen), "%s %s", corRestVerbToString(verb), path);
  if (selfStatus < 0)
    return -1;
  *bP    = corAllocStrdup(kaP, "{\"a\":1}");
  *bLenP = 7;
  *rhP   = NULL;
  *rhN   = 0;
  return selfStatus;
}

COR_TEST(toItself)
{
  init();

  ldBrokerHttpEndpoint        = "http://self:1026";
  corRestProcessInProcessMock = self;

  LdRegCacheItem*     csr    = reg("urn:R1", "http://self:1026", "");
  LdDistOpBatchItem*  itemV  = items(1);
  char*               body   = NULL;
  const char*         detail = NULL;
  LdDistOpBatchResult result;

  COR_CHECK_INT(ldDistOpSendReceive(csr, CorVerbGet, "http://self:1026", NULL, 0, "me", &detail, &body, NULL), 200);
  COR_CHECK_STR(selfSeen, "GET /");
  COR_CHECK_STR(body, "{\"a\":1}");

  itemV[0].csr = csr;
  itemV[0].url = "http://self:1026/ngsi-ld/v1/entities?a=b";
  ldDistOpSendMulti(itemV, 1, CorVerbDelete, "me", &result);
  COR_CHECK_STR(selfSeen, "DELETE /ngsi-ld/v1/entities?a=b");
  COR_CHECK_INT(result.statusCode, 200);
  COR_CHECK_STR(S(result.responseTree), "{'a':1}");
  COR_CHECK_INT(csr->timesSent, 2);
  COR_CHECK_INT(csr->timesFailed, 0);

  ldDistOpSendMultiMax(itemV, 1, CorVerbGet, "me", &result, 3);
  COR_CHECK(result.tooLarge == true);

  selfStatus = 500;
  ldDistOpSendMultiMax(itemV, 1, CorVerbGet, "me", &result, 3);
  COR_CHECK_INT(result.statusCode, 500);
  COR_CHECK_INT(csr->timesFailed, 1);

  selfStatus = -1;
  ldDistOpSendMulti(itemV, 1, CorVerbGet, "me", &result);
  COR_CHECK_INT(result.statusCode, 0);
  COR_CHECK_STR(result.errorDetail, "in-process self-forward setup failed");
  COR_CHECK_INT(ldDistOpSendReceive(csr, CorVerbGet, "http://self:1026/x", NULL, 0, "me", &detail, &body, NULL), 502);
  COR_CHECK_STR(detail, "in-process self-forward setup failed");
  done();
}



static CorRestClientMulti* noMulti(int capacity) { (void) capacity; return NULL; }

static int noAdd(CorRestClientMulti* multiP, CorRestVerb verb, const char* url, CorRestKeyValue* hV, int hN, const char* body, int bodyLen, CorAlloc* kaP, void* userP)
{
  (void) multiP; (void) verb; (void) url; (void) hV; (void) hN; (void) body; (void) bodyLen; (void) kaP; (void) userP;
  return -1;
}

COR_TEST(noMemoryForTheFanOut)
{
  init();

  LdDistOpBatchItem*  itemV = items(2);
  LdDistOpBatchResult resultV[2];

  memset(resultV, 0xA5, sizeof(resultV));
  itemV[0].csr = itemV[1].csr = reg("urn:R1", "http://127.0.0.1:1", "");
  itemV[0].url = itemV[1].url = "http://127.0.0.1:1/x";

  corRestClientMultiCreateMock = noMulti;
  COR_CHECK_INT(ldDistOpSendMulti(itemV, 2, CorVerbGet, "me", resultV), -1);
  corRestClientMultiCreateMock = NULL;
  COR_CHECK_INT(itemV[0].csr->timesSent, 0);

  COR_CHECK_INT(resultV[1].statusCode, 0);
  COR_CHECK(resultV[1].errorDetail != NULL);
  COR_CHECK(resultV[1].responseTree == NULL);
  COR_CHECK(resultV[1].tooLarge == false);

  // A request that is not taken is one that failed. This source gets its @context in the body: no Link
  itemV[0].csr = reg("urn:R2", "http://127.0.0.1:1", "'contextSourceInfo':[{'key':'contentType','value':'application/ld+json'}]");
  corRestClientMultiAddMock = noAdd;
  COR_CHECK_INT(ldDistOpSendMulti(itemV, 1, CorVerbPost, "me", resultV), 0);
  corRestClientMultiAddMock = NULL;
  COR_CHECK_INT(resultV[0].statusCode, 0);
  COR_CHECK_STR(resultV[0].errorDetail, "corRestClientMultiAdd failed");
  COR_CHECK(resultV[0].requestContextP == NULL);
  COR_CHECK_INT(itemV[0].csr->timesFailed, 1);
  done();
}
#endif  // mocks


COR_TEST(theContextOfAForward)
{
  init();

  LdRegCacheItem* csr = reg("urn:R1", "http://a", "");
  LdRegCacheItem* own = reg("urn:R2", "http://a", "'contextSourceInfo':[{'key':'jsonldContext','value':'http://context.test/building.jsonld'}]");

  // The source's own, else the request's, else the core one
  COR_CHECK_STR(ldDistOpForwardContext(own)->url, TEST_CONTEXT);
  COR_CHECK(ldDistOpForwardContext(csr) == corLdCoreContext());
  testContext();
  CorLdContext* userP = corNgsild.contextP;
  COR_CHECK(ldDistOpForwardContext(csr) == userP);

  // An array: what is not the core @context of it
  CorLdContext  core  = { .url = corLdCoreContext()->url };
  CorLdContext  other = { .url = (char*) "http://o/c" };
  CorLdContext* oneV[]  = { NULL, userP, &core };
  CorLdContext* coreV[] = { &core };
  CorLdContext* twoV[]  = { userP, &other };
  CorLdContext  arrayP  = { .isArray = true, .contextV = oneV, .contexts = 3 };

  corNgsild.contextP = &arrayP;
  COR_CHECK(ldDistOpForwardContext(csr) == userP);
  arrayP.contextV = coreV;
  arrayP.contexts = 1;
  COR_CHECK(ldDistOpForwardContext(csr) == corLdCoreContext());

  // Two: no URL names them both - one that this broker serves does
  arrayP.contextV = twoV;
  arrayP.contexts = 2;
  COR_CHECK(ldDistOpForwardContext(csr) == corLdCoreContext());   // no body to serve
  corNgsild.userContextBody = J("7");
  COR_CHECK(ldDistOpForwardContext(csr) == corLdCoreContext());
  ldBrokerHttpEndpoint      = "http://me:1";
  corNgsild.userContextBody = J("{'a':'http://a/b'}");
  CorLdContext* hostedP = ldDistOpForwardContext(csr);
  COR_CHECK(strncmp(hostedP->url, "http://me:1/ngsi-ld/v1/jsonldContexts/urn:ngsi-ld:Context:v", 59) == 0);
  COR_CHECK(hostedP->volatileCtx == true);

  // The Link of the request names the array itself
  arrayP.url = (char*) "http://l/array";
  COR_CHECK(ldDistOpForwardContext(csr) == &arrayP);

  // Served once: the receiver is told not to keep it
  arrayP.url = NULL;
  const char* answerV[] = { ANSWER_200 };
  TestPeer    peer;
  char        url[128];
  testPeerStart(&peer, answerV, 1);
  snprintf(url, sizeof(url), "%s/x", peer.url);
  ldDistOpSendReceive(reg("urn:R3", peer.url, ""), CorVerbGet, url, NULL, 0, NULL, NULL, NULL, NULL);
  COR_CHECK(strcasestr(testPeerRequest(&peer, 0), "\r\nNGSILD-Volatile-Context: true\r\n") != NULL);
  testPeerStop(&peer);
  done();
}



#define E_404  "https://uri.etsi.org/ngsi-ld/errors/ResourceNotFound"
#define E_409  "https://uri.etsi.org/ngsi-ld/errors/Conflict"

COR_TEST(theErrorsOfABatch)
{
  init();

  CorNode* errorsP = J("[]");

  ldDistOpBatchErrorAdd(NULL, "urn:E1", 404, E_404, "t", "d", NULL);
  COR_CHECK_INT(ldBatchErrorsSingleStatus(NULL), -1);
  COR_CHECK_INT(ldBatchErrorsSingleStatus(errorsP), -1);
  COR_CHECK(ldBatchErrorAsProblemDetails(NULL)    == NULL);
  COR_CHECK(ldBatchErrorAsProblemDetails(errorsP) == NULL);

  ldDistOpBatchErrorAdd(errorsP, "urn:E1", 404, E_404, "No such entity", "d", "urn:R1");
  COR_CHECK_STR(S(errorsP), "[{'entityId':'urn:E1','error':{'type':'" E_404 "','title':'No such entity','status':404,'detail':'d'},'registrationId':'urn:R1'}]");
  COR_CHECK_INT(ldBatchErrorsSingleStatus(errorsP), 404);
  COR_CHECK_STR(S(ldBatchErrorAsProblemDetails(errorsP)), "{'type':'" E_404 "','title':'No such entity','entityId':'urn:E1'}");

  ldDistOpBatchErrorAdd(errorsP, "urn:E2", 404, E_404, "No such entity", "d", NULL);
  COR_CHECK_INT(ldBatchErrorsSingleStatus(errorsP), 404);
  COR_CHECK_STR(S(ldBatchErrorAsProblemDetails(errorsP)), "{'type':'" E_404 "','title':'No such entity','entityIds':['urn:E1','urn:E2']}");

  ldDistOpBatchErrorAdd(errorsP, "urn:E3", 409, E_409, "t", "d", NULL);
  COR_CHECK_INT(ldBatchErrorsSingleStatus(errorsP), -1);

  COR_CHECK_INT(ldBatchErrorsSingleStatus(J("[{'error':{'type':'" E_409 "'}}]")), 409);
  COR_CHECK_INT(ldBatchErrorsSingleStatus(J("[{'error':{'type':'other'}}]")), -1);
  COR_CHECK_INT(ldBatchErrorsSingleStatus(J("[{'error':{}}]")), -1);
  COR_CHECK_INT(ldBatchErrorsSingleStatus(J("[{}]")), -1);
  COR_CHECK(ldBatchErrorAsProblemDetails(J("[{}]")) == NULL);
  COR_CHECK_STR(S(ldBatchErrorAsProblemDetails(J("[{'error':{}}]"))), "{}");

  COR_CHECK_STR(ldDistOpForwardFailureReason(500, NULL), "forward returned status 500");
  COR_CHECK_STR(ldDistOpForwardFailureReason(500, ""),   "forward returned status 500");
  COR_CHECK_STR(ldDistOpForwardFailureReason(0, "cut"),  "forward failed: cut");
  done();
}



// § 9.4: a part of a registration is asked only for what it covers
COR_TEST(whatIsAsked)
{
  init();

  LdRegCacheItem* two = ldRegCacheItemAdd(cacheP, J(
    "{'id':'urn:two','contextSourceAlias':'a','endpoint':'http://a','information':["
    " {'entities':[{'type':'T','id':'urn:E1'},{'type':'T','idPattern':'2$'}],'attributeNames':['http://a/p']},"
    " {'entities':[{'type':'U'}]},"
    " {'attributeNames':['http://a/q']}]}"), &corRest.kalloc);
  char* tV[] = { "X", "T", NULL };
  char* uV[] = { "U", NULL };

  LdRegInfo* firstP = two->infoV;
  COR_CHECK(ldRegInfoCoversEntity(NULL, "urn:E1", tV)         == true);
  COR_CHECK(ldRegInfoCoversEntity(firstP, "urn:E1", tV)       == true);
  COR_CHECK(ldRegInfoCoversEntity(firstP, "urn:E2", tV)       == true);
  COR_CHECK(ldRegInfoCoversEntity(firstP, "urn:E3", tV)       == false);
  COR_CHECK(ldRegInfoCoversEntity(firstP, "urn:E1", uV)       == false);
  COR_CHECK(ldRegInfoCoversEntity(firstP, "urn:E1", NULL)     == true);
  COR_CHECK(ldRegInfoCoversEntity(firstP, NULL, tV)           == true);
  COR_CHECK(ldRegInfoCoversEntity(firstP->next, "urn:E3", uV) == true);
  COR_CHECK(ldRegInfoCoversEntity(firstP->next->next, "urn:E3", uV) == true);

  LdRegCacheItem* noOp       = reg("urn:noOp", "http://a", "'operations':['retrieveEntity']");
  LdRegCacheItem* noEndpoint = ldRegCacheItemAdd(cacheP, J("{'id':'urn:none'}"), &corRest.kalloc);
  LdRegCacheItem* loop       = reg("urn:loop", "http://a", "'operations':['redirectionOps'],'contextSourceAlias':'x'");
  two->operationsMask = LD_OP_GROUP_REDIRECTION;
  loop->csourceAlias  = (char*) "me";

  LdRegCacheItem* exclV[] = { noOp, noEndpoint, loop };
  LdRegCacheItem* inclV[] = { two, noOp, loop };
  LdDistOpGroup   groupV[] = { { exclV, 3, "exclusive", true }, { inclV, 3, "inclusive", false } };
  LdDistOpEntry*  entryV   = NULL;
  CorNode*        errorsP  = J("[]");

  // One entry per registration
  COR_CHECK_INT(ldDistOpEntriesBuild(groupV, 2, "me", LdOpCreateEntity, "createEntity", "urn:E1", false, NULL, NULL, NULL, errorsP, &entryV), 3);
  COR_CHECK(entryV[0].csr == loop);
  COR_CHECK(entryV[0].wouldLoop == true);
  COR_CHECK(entryV[0].errorMode == true);
  COR_CHECK(entryV[1].csr == two);
  COR_CHECK(entryV[1].riP == NULL);
  COR_CHECK_INT(entryV[1].modeIdx, 1);
  COR_CHECK(entryV[1].wouldLoop == false);
  COR_CHECK_STR(V(errorsP, "0|error|detail"), "exclusive registration does not support createEntity");
  COR_CHECK_STR(V(errorsP, "0|registrationId"), "urn:noOp");
  COR_CHECK(M(errorsP, "1") == NULL);

  // What would come back here again is not sent; that an exclusive source is out of reach is told
  COR_CHECK_INT(ldDistOpLoopReap(&entryV[1], 2), 1);
  COR_CHECK(corNgsild.loopBlocked508 == false);
  COR_CHECK_INT(ldDistOpLoopReap(entryV, 2), 1);
  COR_CHECK(entryV[0].csr == two);
  COR_CHECK(corNgsild.loopBlocked508 == true);

  // One entry per part that covers the entity, and the attribute
  LdRegCacheItem* twoV[] = { two };
  LdDistOpGroup   one    = { twoV, 1, "redirect", true };
  COR_CHECK_INT(ldDistOpEntriesBuild(&one, 1, "me", LdOpCreateEntity, "createEntity", NULL, true, "urn:E1", tV, NULL, NULL, &entryV), 2);
  COR_CHECK(entryV[0].riP == firstP);
  COR_CHECK(entryV[1].riP == firstP->next->next);
  COR_CHECK_INT(ldDistOpEntriesBuild(&one, 1, "me", LdOpCreateEntity, "createEntity", NULL, true, "urn:E1", tV, "http://a/q", NULL, &entryV), 1);
  COR_CHECK(entryV[0].riP == firstP->next->next);
  COR_CHECK_INT(ldDistOpEntriesBuild(&one, 1, "me", LdOpCreateEntity, "createEntity", NULL, true, "urn:E9", uV, "http://a/z", NULL, &entryV), 1);
  COR_CHECK(entryV[0].riP == firstP->next);
  COR_CHECK_INT(ldDistOpEntriesBuild(&one, 0, "me", LdOpCreateEntity, "createEntity", NULL, true, NULL, NULL, NULL, NULL, &entryV), 0);
  COR_CHECK(entryV == NULL);
  done();
}



COR_TEST(theEntriesAreSent)
{
  init();

  const char*    answerV[] = { ANSWER("201 Created", "", "{}", "2") };
  TestPeer       peer;
  LdDistOpEntry  entryV[2];
  char           url[128];

  testPeerStart(&peer, answerV, 1);
  snprintf(url, sizeof(url), "%s/x", peer.url);
  LdRegCacheItem* csr = reg("urn:R1", peer.url, "");

  memset(entryV, 0, sizeof(entryV));
  entryV[0].csr     = csr;
  entryV[0].url     = url;
  entryV[0].body    = "{\"a\":1}";
  entryV[0].bodyLen = 7;
  entryV[1]         = entryV[0];

  ldDistOpEntriesPerform(entryV, 2, CorVerbPost, "me");

  for (int i = 0; i < 2; i++)
  {
    COR_CHECK_INT(entryV[i].statusCode, 201);
    COR_CHECK_INT(entryV[i].responseBodyLen, 2);
    COR_CHECK(entryV[i].errorDetail == NULL);
    COR_CHECK(strncmp(testPeerRequest(&peer, i), "POST /x ", 8) == 0);
    COR_CHECK(strcasestr(testPeerRequest(&peer, i), "NGSILD-EntityMap") == NULL);
  }

  ldDistOpEntriesPerform(entryV, 0, CorVerbPost, "me");
  COR_CHECK_INT(testPeerCount(&peer), 2);
  testPeerStop(&peer);
  done();
}
