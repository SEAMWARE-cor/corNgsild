//
// FILE            ldSourceTest.c
//
// AUTHOR          Ken Zangelin
//
// Copyright 2026 Seamware
// SPDX-License-Identifier: Apache-2.0
//
// Context sources and ids: ldCsourceAlias.c, ldProbeSourceIdentity.c, ldIdGenerate.c, ldNameList.c, ldContextHost.c
//
#include <unistd.h>                     // usleep

#include "testNgsild.B.h"               // bInit, bTree, bText, bError

#include "corJsonld/corLdCache.h"       // corLdCacheLookup
#include "corJsonld/corLdExpand.h"      // corLdExpand
#include "corNgsild/LdForwarding.h"     // LdForwardingPlugin
#include "corNgsild/ldContextHost.h"    // ldContextHostVolatile, ldContextHostReaperStart
#include "corNgsild/ldCsourceAlias.h"   // ldCsourceAliasForTenant, ldViaHasAlias
#include "corNgsild/ldForwarding.h"     // ldForwardingRegister
#include "corNgsild/ldIdGenerate.h"     // ldIdGenerate
#include "corNgsild/ldNameList.h"       // ldNameListCheck, ldNameListCsv
#include "corNgsild/ldPeriodicLoop.h"   // ldPeriodicLoopStart, ldPeriodicLoopStop
#include "corNgsild/ldProbeSourceIdentity.h"  // ldProbeSourceIdentity



#if defined(__linux__)    // mocks
COR_TEST(alias)
{
  bInit();
  ldCsourceAliasBase = NULL;
  COR_CHECK_STR(ldCsourceAliasForTenant("t1", &corRest.kalloc), NULL);
  ldCsourceAliasBase = "broker:1026";
  COR_CHECK_STR(ldCsourceAliasForTenant(NULL, &corRest.kalloc), "broker:1026");
  COR_CHECK_STR(ldCsourceAliasForTenant("",   &corRest.kalloc), "broker:1026");
  COR_CHECK_STR(ldCsourceAliasForTenant("t1", &corRest.kalloc), "broker:1026:t1");
  COR_CHECK_STR(ldCsourceAliasForTenant("t1", bOomMock(0)), NULL);
  COR_CHECK(bOomDoneMock());
}
#endif  // mocks


static bool via(const char* key, const char* value, const char* aliasName)
{
  CorRestKeyValue headerV[3] = { { NULL, (char*) "x" }, { (char*) "Accept", (char*) "1.1 broker" }, { (char*) key, (char*) value } };
  return ldViaHasAlias(headerV, 3, aliasName);
}

COR_TEST(viaHeader)                                     // RFC 9110 § 7.6.3: received-protocol RWS received-by [ RWS comment ]
{
  COR_CHECK(via("Via", "1.1 broker", "broker"));
  COR_CHECK(via("via", "HTTP/1.1 broker (a comment)", "broker"));
  COR_CHECK(via("Via", "1.1 broker(a comment)", "broker"));
  COR_CHECK(via("Via", "1.0 a, 1.1\tb ,  1.1   broker  ", "broker"));
  COR_CHECK(via("Via", "1.1 broker:1026:t1", "broker:1026:t1"));
  COR_CHECK(via("Via", "1.1 broker2", "broker")    == false);
  COR_CHECK(via("Via", "1.1 Broker", "broker")     == false);
  COR_CHECK(via("Via", "1.1 brokes", "broker")     == false);
  COR_CHECK(via("Via", "broker", "broker")         == false);
  COR_CHECK(via("Via", "", "broker")               == false);
  COR_CHECK(via("Via", ",,", "broker")             == false);
  COR_CHECK(via("Via", NULL, "broker")             == false);
  COR_CHECK(via("X-Via", "1.1 broker", "broker")   == false);
  COR_CHECK(via("Via", "1.1 broker", NULL)         == false);
  COR_CHECK(ldViaHasAlias(NULL, 1, "broker")       == false);
  CorRestKeyValue header = { (char*) "Via", (char*) "1.1 broker" };
  COR_CHECK(ldViaHasAlias(&header, 0, "broker")    == false);
}



// -----------------------------------------------------------------------------
//
// ldProbeSourceIdentity - with a transport that answers what the test says
//
static int         sendResult;
static int         sendStatus;
static const char* sendBody;
static char        sentUrl[1100];
static char        sentTenant[64];
static int         sentTimeout;

static int fakeSend(LdForwardRequest* req, LdForwardResponse* resp)
{
  snprintf(sentUrl, sizeof(sentUrl), "%s", req->endpoint);
  snprintf(sentTenant, sizeof(sentTenant), "%s", (req->headerCount == 1) ? req->headerV[0].value : "none");
  COR_CHECK(req->verb == CorVerbGet);
  COR_CHECK_INT(req->connectTimeoutMs, req->requestTimeoutMs);
  sentTimeout      = req->requestTimeoutMs;
  resp->statusCode = sendStatus;
  if (sendBody != NULL)
  {
    resp->body    = corAllocStrdup(resp->allocP, sendBody);
    resp->bodyLen = strlen(sendBody);
  }
  return sendResult;
}

static const char* probed(int result, int status, const char* body)
{
  static char buf[64];

  sendResult = result;
  sendStatus = status;
  sendBody   = body;
  char* aliasP = ldProbeSourceIdentity("fake://host:1", NULL, 0);
  snprintf(buf, sizeof(buf), "%s", (aliasP != NULL) ? aliasP : "NULL");
  if (aliasP != NULL)
    free(aliasP);
  return buf;
}

COR_TEST(probe)
{
  static const char* const        schemeV[] = { "fake", NULL };
  static const LdForwardingPlugin plugin    = { "fake", schemeV, fakeSend, NULL, NULL };

  bInit();
  COR_CHECK(ldForwardingRegister(&plugin));

#define IDENTITY "{\"id\":\"urn:x\",\"type\":\"ContextSourceIdentity\",\"contextSourceAlias\":\"b1\"}"
  COR_CHECK_STR(probed(0, 200, IDENTITY), "b1");
  COR_CHECK_STR(sentUrl,    "fake://host:1/ngsi-ld/v1/info/sourceIdentity");
  COR_CHECK_STR(sentTenant, "none");
  COR_CHECK_INT(sentTimeout, 500);
  COR_CHECK_STR(probed(0, 200, "{\"@context\":\"http://a\",\"contextSourceAlias\":\"b2\"}"), "b2");
  COR_CHECK_STR(probed(1, 200, IDENTITY),                         "NULL");
  COR_CHECK_STR(probed(0, 404, IDENTITY),                         "NULL");
  COR_CHECK_STR(probed(0, 100, IDENTITY),                         "NULL");
  COR_CHECK_STR(probed(0, 200, NULL),                             "NULL");
  COR_CHECK_STR(probed(0, 200, ""),                               "NULL");
  COR_CHECK_STR(probed(0, 200, "not JSON"),                       "NULL");
  COR_CHECK_STR(probed(0, 200, "[]"),                             "NULL");
  COR_CHECK_STR(probed(0, 200, "7"),                              "NULL");
  COR_CHECK_STR(probed(0, 200, "{}"),                             "NULL");
  COR_CHECK_STR(probed(0, 200, "{\"contextSourceAlias\":7}"),     "NULL");

  sendBody = IDENTITY;
  char* aliasP = ldProbeSourceIdentity("fake://host:1", "t1", 77);
  COR_CHECK_STR(aliasP, "b1");
  free(aliasP);
  COR_CHECK_STR(sentTenant, "t1");
  COR_CHECK_INT(sentTimeout, 77);

  char longP[1100];
  memset(longP, 'x', sizeof(longP));
  memcpy(longP, "fake://", 7);
  for (int len = 980; len < 1010; len++)                // up to the last one there is room for
  {
    longP[len] = 0;
    aliasP = ldProbeSourceIdentity(longP, NULL, 0);
    COR_CHECK((aliasP != NULL) == (len + strlen("/ngsi-ld/v1/info/sourceIdentity") < 1024));
    if (aliasP != NULL)
      free(aliasP);
    longP[len] = 'x';
  }

  COR_CHECK(ldProbeSourceIdentity(NULL, NULL, 0)             == NULL);
  COR_CHECK(ldProbeSourceIdentity("", NULL, 0)               == NULL);
  COR_CHECK(ldProbeSourceIdentity("other://host", NULL, 0)   == NULL);
}



#if defined(__linux__)    // mocks
COR_TEST(ids)
{
  bInit();
  const char* id = ldIdGenerate(&corRest.kalloc, "Subscription");
  unsigned long seconds;
  unsigned int  n;
  char          rest;

  COR_CHECK_INT(sscanf(id, "urn:ngsi-ld:Subscription:%lx:%4x%c", &seconds, &n, &rest), 2);
  COR_CHECK(ldIdGenerate(bOomMock(0), "Subscription") == NULL);
  bOomDoneMock();
}
#endif  // mocks


static int stringCompare(const void* a, const void* b)
{
  return strcmp(*(const char* const*) a, *(const char* const*) b);
}

COR_TEST(idsAreUnique)                                  // however many there are in one second
{
  bInit();
  int          count = 70000;
  const char** idV   = (const char**) malloc(count * sizeof(char*));

  for (int i = 0; i < count; i++)
    idV[i] = ldIdGenerate(&corRest.kalloc, "S");
  qsort(idV, count, sizeof(char*), stringCompare);

  int same = 0;
  for (int i = 1; i < count; i++)
    same += (strcmp(idV[i - 1], idV[i]) == 0);
  COR_CHECK_INT(same, 0);
  free(idV);
}



static const char* nameList(const char* text)
{
  if (ldNameListCheck(bTree(text), "Invalid List", "jsonKeys"))
    return "OK";
  COR_CHECK(strstr(corRest.out.problemDetail, "'jsonKeys'") != NULL);
  return bError();
}

COR_TEST(nameLists)
{
  COR_CHECK_STR(nameList("'P'"),       "OK");
  COR_CHECK_STR(nameList("['P']"),     "OK");
  COR_CHECK_STR(nameList("['P','Q']"), "OK");
  COR_CHECK_STR(nameList("7"),         "400 Invalid List");
  COR_CHECK_STR(nameList("{}"),        "400 Invalid List");
  COR_CHECK_STR(nameList("[]"),        "400 Invalid List");
  COR_CHECK_STR(nameList("['P',7]"),   "400 Invalid List");
  COR_CHECK_STR(nameList("['']"),      "400 Invalid List");
  COR_CHECK_STR(nameList("['P,Q']"),   "400 Invalid List");
}

#if defined(__linux__)    // mocks
COR_TEST(nameListsAsText)
{
  COR_CHECK_STR(ldNameListCsv(bTree("'P,Q'"),         &corRest.kalloc), "P,Q");
  COR_CHECK_STR(ldNameListCsv(bTree("['P']"),         &corRest.kalloc), "P");
  COR_CHECK_STR(ldNameListCsv(bTree("['P',7,'Qq']"),  &corRest.kalloc), "P,Qq");
  COR_CHECK_STR(ldNameListCsv(bTree("[7,'P']"),       &corRest.kalloc), "P");
  COR_CHECK_STR(ldNameListCsv(bTree("[7]"),           &corRest.kalloc), NULL);
  COR_CHECK_STR(ldNameListCsv(bTree("[]"),            &corRest.kalloc), NULL);
  COR_CHECK_STR(ldNameListCsv(bTree("7"),             &corRest.kalloc), NULL);
  COR_CHECK_STR(ldNameListCsv(NULL,                   &corRest.kalloc), NULL);
  CorNode* listP = bTree("['P','Q']");
  COR_CHECK_STR(ldNameListCsv(listP, bOomMock(0)), NULL);
  COR_CHECK(bOomDoneMock());
}
#endif  // mocks


// -----------------------------------------------------------------------------
//
// ldContextHostVolatile - an @context of a request, served by the broker for a while
//
COR_TEST(hostedContext)
{
  CorNode*      bodyP = bTree("{'temp':'http://a.b/temperature'}");
  ldBrokerHttpEndpoint = "http://me:1026";
  CorLdContext* ctxP  = ldContextHostVolatile(bodyP);

  COR_CHECK(ctxP != NULL);
  COR_CHECK(strncmp(ctxP->id, "urn:ngsi-ld:Context:v", 21) == 0);
  COR_CHECK_INT(strlen(ctxP->id), 21 + 16);
  COR_CHECK(strncmp(ctxP->url, "http://me:1026/ngsi-ld/v1/jsonldContexts/", 41) == 0);
  COR_CHECK_STR(&ctxP->url[41], ctxP->id);
  COR_CHECK_STR(ctxP->body, "{\"@context\":{\"temp\":\"http://a.b/temperature\"}}");
  COR_CHECK(ctxP->volatileCtx);
  COR_CHECK(corLdCacheLookup(ctxP->id)  == ctxP);
  COR_CHECK(corLdCacheLookup(ctxP->url) == ctxP);

  double expiresAt = ctxP->expiresAt;
  COR_CHECK((expiresAt >= time(NULL) + LD_VOLATILE_CTX_TTL_SEC - 2) && (expiresAt <= time(NULL) + LD_VOLATILE_CTX_TTL_SEC));
  ctxP->expiresAt = 1;
  COR_CHECK(ldContextHostVolatile(bTree("{'temp':'http://a.b/temperature'}")) == ctxP);           // the same one, for longer
  COR_CHECK(ctxP->expiresAt >= expiresAt);
  COR_CHECK(ldContextHostVolatile(bTree("{'temp':'http://a.b/other'}"))       != ctxP);

  strcpy(bodyP->value.head->name, "XXXX");                                                        // the request's memory is used again
  strcpy(bodyP->value.head->value.s, "XXXXXX");
  COR_CHECK_STR(corLdExpand(ctxP, "temp", &corRest.kalloc, NULL, NULL), "http://a.b/temperature");

  ldBrokerHttpEndpoint = NULL;
  bDownloadBody        = (char*) "{\"@context\":{\"hum\":\"http://a.b/humidity\"}}";
  ctxP = ldContextHostVolatile(bTree("['http://c.d/ctx',{'x':'http://a.b/x'}]"));
  COR_CHECK(strncmp(ctxP->url, "/ngsi-ld/v1/jsonldContexts/", 27) == 0);
  COR_CHECK_STR(corLdExpand(ctxP, "hum", &corRest.kalloc, NULL, NULL), "http://a.b/humidity");
  COR_CHECK_STR(corLdExpand(ctxP, "x", &corRest.kalloc, NULL, NULL), "http://a.b/x");

  bDownloadBody = NULL;
  COR_CHECK(ldContextHostVolatile(bTree("['http://c.d/none']")) == NULL);
  COR_CHECK(ldContextHostVolatile(bTree("'http://c.d/ctx'"))    == NULL);
  COR_CHECK(ldContextHostVolatile(NULL)                         == NULL);
}

COR_TEST(hostedContextReaped)
{
  bInit();
  CorLdContext* oldP = ldContextHostVolatile(bTree("{'a':'http://a.b/a'}"));
  CorLdContext* newP = ldContextHostVolatile(bTree("{'b':'http://a.b/b'}"));

  oldP->expiresAt = time(NULL) - 1;
  ldContextHostReaperStart();
  COR_CHECK_INT(ldPeriodicLoopStart(), 0);
  for (int i = 0; (i < 500) && (corLdCacheLookup(oldP->id) != NULL); i++)
    usleep(10000);
  ldPeriodicLoopStop();
  COR_CHECK(corLdCacheLookup(oldP->id) == NULL);
  COR_CHECK(corLdCacheLookup(newP->id) == newP);
}

#if defined(__linux__)    // mocks
COR_TEST(hostedContextOutOfMemory)
{
  bInit();
  CorNode* bodyP = bTree("{'a':'http://a.b/a'}");
  int      n     = 0;
  bool     failed;
  do
  {
    CorAlloc saved = bContextArena;
    bContextArena = *bOomMock(n++);
    CorLdContext* ctxP = ldContextHostVolatile(bodyP);
    failed = (bOomLeft < 0);
    callocMock = NULL;
    if (failed)
      corAllocBufferReset(&bContextArena, false);
    bContextArena = saved;
    COR_CHECK((ctxP == NULL) == failed);
  } while (failed && (n < 100));
  COR_CHECK(n > 4);
}
#endif  // mocks


COR_TEST(noContextCache)
{
  CorNode body;
  memset(&body, 0, sizeof(body));
  body.type = CorObject;
  COR_CHECK(ldContextHostVolatile(&body) == NULL);                                        // before corLdInit
}

#if defined(__linux__)    // mocks
COR_TEST(hostedContextOutOfRequestMemory)
{
  bInit();
  CorNode* bodyP = bTree("{'a':'http://a.b/a'}");
  CorAlloc saved = corRest.kalloc;

  corRest.kalloc = *bOomMock(0);
  COR_CHECK(ldContextHostVolatile(bodyP) == NULL);
  COR_CHECK(bOomDoneMock());
  corRest.kalloc = saved;
}
#endif  // mocks
