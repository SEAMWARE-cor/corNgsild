//
// FILE            ldPernotTest.c
//
// AUTHOR          Ken Zangelin
//
// Copyright 2026 Seamware
// SPDX-License-Identifier: Apache-2.0
//
// ldPernotCache.c, ldPernotLoop.c
//
#include <limits.h>                                      // INT_MAX

#include "corNgsild/ldLinkedEntitiesHook.h"              // ldLinkedEntitiesHookSet
#include "corNgsild/ldNotifyStream.h"                    // ldNotifyStreamSet
#include "corNgsild/ldNotifyTransport.h"                 // ldNotifyTransportSet
#include "corNgsild/ldPernotCache.h"                     // ldPernotCacheCreate
#include "corNgsild/ldPernotLoop.h"                      // ldPernotLoopStart
#include "corNgsild/ldSubscriptionNotify.h"              // ldNotifyFilterHook

#include "testNgsild.C.h"                                // testInit, X, TestPeer
#include "mocks.h"                                       // ldPeriodicLoopRegisterMock



#define SECOND 1000000000ULL
#define NOW    1700000000000000000ULL

static LdPernotCache*    cacheP;

#if defined(__linux__)    // mocks
static LdPeriodicTickFn  tick;
static const char*       entities = NULL;      // what the query finds
static int               queries  = 0;
static TestPeer          peerV[2];             // a peer that is started again is another one
static int               peerIx   = 0;
#define peer             peerV[peerIx]

static void capture(LdPeriodicTickFn fn, void* ctx) { (void) ctx; tick = fn; }

static void visitAll(LdPernotCacheVisitFn visit, void* arg)
{
  visit(NULL, arg);
  visit(cacheP, arg);
}

static CorNode* query(void* tenantP, LdPernotItem* itemP, void* allocP)
{
  (void) itemP;
  (void) allocP;
  COR_CHECK(tenantP == cacheP);
  ++queries;
  return (entities != NULL) ? J(entities) : NULL;
}

static void init(void)
{
  static const char* answerV[] = { ANSWER_200 };

  testInit();
  testContext();
  testPeerStart(&peer, answerV, 1);
  cacheP                     = ldPernotCacheCreate();
  ldPeriodicLoopRegisterMock = capture;
  ldPernotLoopStart(visitAll, query);
  ldPernotLoopStop();                          // the engine's to stop
  entities = "[{'id':'urn:B1','type':'https://example.org/Building','createdAt':1700000000000000000,'modifiedAt':1700000000000000000,"
             "'scope':['/A'],"
             "'https://example.org/temperature':{'@none':{'type':'Property','value':21,'createdAt':1700000000000000000,'modifiedAt':1700000000000000000},"
             "                                   'urn:ds:1':{'type':'Property','value':22,'createdAt':1700000000000000000,'modifiedAt':1700000000000000000}},"
             "'https://example.org/name':{'@none':{'type':'LanguageProperty','value':{'en':'Tower','sv':'Torn'},'createdAt':1700000000000000000,'modifiedAt':1700000000000000000}},"
             "'location':{'@none':{'type':'GeoProperty','value':{'type':'Point','coordinates':[1,2]},'createdAt':1700000000000000000,'modifiedAt':1700000000000000000}}}]";
}


static void done(void)
{
  ldPernotCacheRelease(cacheP);
  testPeerStop(&peer);
  testRequestEnd();
}

static void tickAt(uint64_t now)
{
  char     buf[1024];
  CorAlloc ka;

  corAllocBufferInit(&ka, buf, sizeof(buf), 4096, NULL, "tick");
  corRest.requestStartTime = now;
  tick(NULL, now, &ka);
  corAllocBufferReset(&ka, false);
}

// members: of the subscription, notification: of its notification, endpoint: of that one's endpoint
static LdPernotItem* add(const char* id, const char* members, const char* notification, const char* endpoint)
{
  char json[2048];

  snprintf(json, sizeof(json), "{'id':'%s','type':'Subscription','entities':[{'type':'Building'}],'timeInterval':10,'jsonldContext':'" TEST_CONTEXT "'%s,"
           "'notification':{'endpoint':{'uri':'%s/notify'%s}%s}}", id, members, peer.url, endpoint, notification);
  return ldPernotCacheItemAdd(cacheP, X(json), cacheP, "");
}
#endif  // mocks


COR_TEST(theMembers)
{
  testInit();
  testContext();
  cacheP = ldPernotCacheCreate();

  LdPernotItem* itemP = ldPernotCacheItemAdd(cacheP, X(
    "{'id':'urn:S1','type':'Subscription','entities':[7,{'type':'Building','id':'urn:B1'},{'type':'Tower','idPattern':'^urn:T'},{'type':'Room','idPattern':'('}],"
    " 'timeInterval':10,'q':'temperature>5','scopeQ':'/A/#','geoQ':{'georel':'near;maxDistance==5','geometry':'Point','coordinates':'[1,2]','geoproperty':'position'},"
    " 'datasetId':['urn:ds:1','@none'],'status':'paused','expiresAt':'2023-11-14T22:13:20Z','modifiedAt':1700000000000000000,"
    " 'notification':{'attributes':['temperature'],'format':'concise','join':'flat','joinLevel':3,'timesSent':4,'timesFailed':1,"
    "                 'lastNotification':1700000000000000000,'lastSuccess':1700000000000000001,'lastFailure':1700000000000000002,"
    "   'endpoint':{'uri':'http://a','timeout':250,'cooldown':1.5,'receiverInfo':[{'key':'a','value':'b'}],'notifierInfo':[{'key':'c','value':'d'}]}}}"), cacheP, "t1");

  COR_CHECK_STR(itemP->subId, "urn:S1");
  COR_CHECK_INT(itemP->timeInterval, 10);
  COR_CHECK_STR(itemP->entitySelectors->type, EX "Building");
  COR_CHECK_STR(itemP->entitySelectors->id, "urn:B1");
  COR_CHECK(itemP->entitySelectors->next->idPatternList != NULL);
  COR_CHECK(itemP->entitySelectors->next->next->idPatternList == NULL);
  COR_CHECK(itemP->entitySelectors->next->next->next == NULL);
  COR_CHECK(itemP->qExpr     != NULL);
  COR_CHECK(itemP->scopeExpr != NULL);
  COR_CHECK(itemP->geoRel    != NULL);
  COR_CHECK_STR(itemP->geoGeometry, "Point");
  COR_CHECK_STR(itemP->geoCoordinates, "[1,2]");
  COR_CHECK_STR(itemP->geoProperty, EX "position");
  COR_CHECK_STR(itemP->notifAttrsV[0], EX "temperature");
  COR_CHECK_STR(itemP->datasetIdV[1], "@none");
  COR_CHECK_INT(itemP->state, LdPernotPaused);
  COR_CHECK_INT(itemP->expiresAt, NOW);
  COR_CHECK_INT(itemP->modifiedAt, NOW);
  COR_CHECK_INT(itemP->cooldownNs, 1500000);
  COR_CHECK_INT(itemP->timeoutMs, 250);
  COR_CHECK(itemP->receiverInfo != NULL);
  COR_CHECK(itemP->notifierInfo != NULL);
  COR_CHECK_STR(itemP->notifJoin, "flat");
  COR_CHECK_INT(itemP->notifJoinLevel, 3);
  COR_CHECK_STR(itemP->format, "concise");
  COR_CHECK_STR(itemP->tenantName, "t1");
  COR_CHECK_INT(itemP->timesSent, 4);
  COR_CHECK_INT(itemP->timesFailed, 1);
  COR_CHECK_INT(itemP->lastNotification, NOW);
  COR_CHECK_INT(itemP->lastSuccess, NOW + 1);
  COR_CHECK_INT(itemP->lastFailure, NOW + 2);
  COR_CHECK_INT(itemP->lastFlushedSent, 4);
  COR_CHECK(M(itemP->subTree, "notification|timesSent") == NULL);

  // The other forms
  itemP = ldPernotCacheItemAdd(cacheP, X(
    "{'timeInterval':7,'geoQ':{'georel':'within','geometry':'Polygon','coordinates':[[[0,0],[1,0],[1,1],[0,0]]]},'_jcResolved':'http://c','modifiedAt':'2023-11-14T22:13:20Z',"
    "'notification':{'joinLevel':0,'lastNotification':'2023-11-14T22:13:20Z','lastSuccess':'2023-11-14T22:13:20Z','lastFailure':'2023-11-14T22:13:20Z',"
    "'endpoint':{'uri':'http://a','timeout':1e30,'cooldown':1e30}}}"), cacheP, NULL);
  COR_CHECK(itemP->subId == NULL);
  COR_CHECK_STR(itemP->geoCoordinates, "[[[0,0],[1,0],[1,1],[0,0]]]");
  COR_CHECK_STR(itemP->geoProperty, "location");
  COR_CHECK_STR(itemP->contextUrl, "http://c");
  COR_CHECK_INT(itemP->timeoutMs, INT_MAX);
  COR_CHECK(itemP->cooldownNs == 1000000000000000000ULL);
  COR_CHECK_INT(itemP->modifiedAt, NOW);
  COR_CHECK_INT(itemP->lastFailure, NOW);
  COR_CHECK_INT(itemP->state, LdPernotActive);

  COR_CHECK(ldPernotCacheItemAdd(NULL, J("{}"), NULL, NULL) == NULL);
  COR_CHECK(ldPernotCacheItemAdd(cacheP, NULL, NULL, NULL) == NULL);
  ldPernotCacheRelease(cacheP);
  ldPernotCacheRelease(NULL);
  testRequestEnd();
}



// TS 104-175 § 5.2.6.5.2: timeInterval is a Number greater than 0
COR_TEST(theInterval)
{
  testInit();
  cacheP = ldPernotCacheCreate();

  struct { const char* interval; int seconds; } v[] = { { "2.0", 2 }, { "1.5", 2 }, { "0.2", 1 }, { "3", 3 }, { "1e30", INT_MAX }, { "99999999999", INT_MAX } };

  for (int i = 0; i < (int) (sizeof(v) / sizeof(v[0])); i++)
  {
    char json[128];

    snprintf(json, sizeof(json), "{'id':'urn:S','timeInterval':%s,'notification':{}}", v[i].interval);
    COR_CHECK_INT(ldPernotCacheItemAdd(cacheP, J(json), NULL, NULL)->timeInterval, v[i].seconds);
  }
  ldPernotCacheRelease(cacheP);
  testRequestEnd();
}



#if defined(__linux__)    // mocks
COR_TEST(whenItIsDue)
{
  init();

  LdPernotItem* itemP = add("urn:S1", "", "", "");

  tickAt(NOW);
  COR_CHECK_INT(testPeerCount(&peer), 1);
  COR_CHECK(strncmp(testPeerRequest(&peer, 0), "POST /notify ", 13) == 0);
  COR_CHECK_INT(itemP->timesSent, 1);
  COR_CHECK_INT(itemP->lastNotification, NOW);
  COR_CHECK_INT(itemP->lastSuccess, NOW);

  tickAt(NOW + 9 * SECOND);
  COR_CHECK_INT(testPeerCount(&peer), 1);
  tickAt(NOW + 10 * SECOND);
  COR_CHECK_INT(testPeerCount(&peer), 2);

  itemP->state = LdPernotPaused;
  tickAt(NOW + 30 * SECOND);
  COR_CHECK_INT(testPeerCount(&peer), 2);

  itemP->state     = LdPernotActive;
  itemP->expiresAt = NOW + 40 * SECOND;
  tickAt(NOW + 40 * SECOND);
  COR_CHECK_INT(testPeerCount(&peer), 2);
  COR_CHECK_INT(itemP->state, LdPernotExpired);
  tickAt(NOW + 50 * SECOND);
  COR_CHECK_INT(testPeerCount(&peer), 2);

  // Forty of them, all due at once
  for (int i = 0; i < 40; i++)
  {
    char id[32];

    snprintf(id, sizeof(id), "urn:M%d", i);
    add(id, "", "", "");
  }
  tickAt(NOW + 60 * SECOND);
  COR_CHECK_INT(testPeerCount(&peer), 42);
  done();
}



// § 10.5.7: "If there are no matching Entities, no Notification is sent"
COR_TEST(nothingMatches)
{
  init();

  LdPernotItem* itemP = add("urn:S1", "", "", "");

  entities = "[]";
  tickAt(NOW);
  entities = NULL;
  tickAt(NOW + 10 * SECOND);
  COR_CHECK_INT(queries, 2);
  COR_CHECK_INT(testPeerCount(&peer), 0);
  COR_CHECK_INT(itemP->noMatch, 2);
  COR_CHECK_INT(itemP->timesSent, 0);
  COR_CHECK_INT(itemP->lastNotification, 0);

  tickAt(NOW + 15 * SECOND);                               // asked once an interval, sent or not
  COR_CHECK_INT(queries, 2);
  done();
}



COR_TEST(afterAFailure)
{
  static const char* answerV[] = { ANSWER_500, NULL, ANSWER_200 };

  init();
  testPeerStop(&peer);
  ++peerIx;
  testPeerStart(&peer, answerV, 3);

  LdPernotItem* itemP = add("urn:S1", "", "", ",'cooldown':25000");

  tickAt(NOW);
  COR_CHECK_INT(itemP->timesSent, 1);
  COR_CHECK_INT(itemP->timesFailed, 1);
  COR_CHECK_INT(itemP->lastFailure, NOW);
  COR_CHECK_INT(itemP->state, LdPernotErroneous);

  tickAt(NOW + 20 * SECOND);                               // in the cooldown
  COR_CHECK_INT(testPeerCount(&peer), 1);
  tickAt(NOW + 25 * SECOND);
  COR_CHECK_INT(testPeerCount(&peer), 2);
  COR_CHECK_INT(itemP->timesFailed, 2);

  itemP->modifiedAt = NOW + 26 * SECOND;                   // a PATCH ends it
  tickAt(NOW + 36 * SECOND);
  COR_CHECK_INT(testPeerCount(&peer), 3);
  COR_CHECK_INT(itemP->state, LdPernotActive);
  COR_CHECK_INT(itemP->lastSuccess, NOW + 36 * SECOND);

  // No cooldown is too long
  itemP->state       = LdPernotErroneous;
  itemP->modifiedAt  = 0;
  itemP->lastFailure = NOW;
  itemP->cooldownNs  = UINT64_MAX;
  tickAt(NOW + 100 * SECOND);
  COR_CHECK_INT(testPeerCount(&peer), 3);

  // Nowhere to send
  itemP = ldPernotCacheItemAdd(cacheP, J("{'id':'urn:S2','timeInterval':1,'notification':{'endpoint':{}}}"), cacheP, NULL);
  tickAt(NOW + 100 * SECOND);
  COR_CHECK_INT(itemP->timesFailed, 1);
  done();
}



// § 10.5.7: a periodic Notification has the content the subscription asks for, as any other (§ 5.2.6.7.3)
COR_TEST(theContent)
{
  struct { const char* members; const char* notification; const char* data; } v[] =
  {
    { "", "",
      "[{'id':'urn:B1','type':'Building','scope':['/A'],'temperature':[{'type':'Property','value':21},{'type':'Property','value':22,'datasetId':'urn:ds:1'}],"
      "'name':{'type':'LanguageProperty','languageMap':{'en':'Tower','sv':'Torn'}},'location':{'type':'GeoProperty','value':{'type':'Point','coordinates':[1,2]}}}]" },
    { "", ",'attributes':['name']",
      "[{'id':'urn:B1','type':'Building','scope':['/A'],'name':{'type':'LanguageProperty','languageMap':{'en':'Tower','sv':'Torn'}}}]" },
    { "", ",'pick':['id','name']",
      "[{'id':'urn:B1','name':{'type':'LanguageProperty','languageMap':{'en':'Tower','sv':'Torn'}}}]" },
    { "", ",'omit':['name','temperature','scope']",
      "[{'id':'urn:B1','type':'Building','location':{'type':'GeoProperty','value':{'type':'Point','coordinates':[1,2]}}}]" },
    { ",'lang':'sv'", ",'attributes':['name'],'format':'simplified'",
      "[{'id':'urn:B1','type':'Building','scope':['/A'],'name':'Torn'}]" },
    { ",'datasetId':['urn:ds:1']", ",'attributes':['temperature'],'format':'concise'",
      "[{'id':'urn:B1','type':'Building','scope':['/A'],'temperature':{'value':22,'datasetId':'urn:ds:1'}}]" },
    { "", ",'attributes':['location'],'sysAttrs':true",
      "[{'id':'urn:B1','type':'Building','createdAt':'2023-11-14T22:13:20Z','modifiedAt':'2023-11-14T22:13:20Z','scope':['/A'],"
      "'location':{'type':'GeoProperty','value':{'type':'Point','coordinates':[1,2]},'createdAt':'2023-11-14T22:13:20Z','modifiedAt':'2023-11-14T22:13:20Z'}}]" }
  };

  init();
  for (int i = 0; i < (int) (sizeof(v) / sizeof(v[0])); i++)
  {
    add("urn:S1", v[i].members, v[i].notification, "");
    tickAt(NOW);

    CorNode* bodyP = testPeerBody(&peer, i);
    COR_CHECK_STR(V(bodyP, "type"), "Notification");
    COR_CHECK_STR(V(bodyP, "subscriptionId"), "urn:S1");
    COR_CHECK_STR(S(M(bodyP, "data")), v[i].data);
  }

  const char* reqP = testPeerRequest(&peer, 0);
  COR_CHECK(strcasestr(reqP, "\r\nContent-Type: application/json\r\n") != NULL);
  COR_CHECK(strcasestr(reqP, "\r\nLink: <" TEST_CONTEXT ">; rel=\"http://www.w3.org/ns/json-ld#context\"; type=\"application/ld+json\"\r\n") != NULL);
  COR_CHECK(strcasestr(reqP, "Ngsild-Attribute-Format") == NULL);
  COR_CHECK(strcasestr(testPeerRequest(&peer, 4), "\r\nNgsild-Attribute-Format: simplified\r\n") != NULL);
  done();
}



// § 5.2.6.6.1 accept: the media type of the notification, and where its @context is
COR_TEST(theMediaType)
{
  init();

  add("urn:S1", "", ",'attributes':['temperature']", ",'accept':'application/ld+json','receiverInfo':[{'key':'X-Token','value':'abc'}]");
  tickAt(NOW);
  const char* reqP = testPeerRequest(&peer, 0);
  COR_CHECK(strcasestr(reqP, "\r\nContent-Type: application/ld+json\r\n") != NULL);
  COR_CHECK(strcasestr(reqP, "\r\nX-Token: abc\r\n") != NULL);
  COR_CHECK(strcasestr(reqP, "\r\nLink:") == NULL);
  COR_CHECK_STR(V(testPeerBody(&peer, 0), "data|0|@context"), TEST_CONTEXT);

  add("urn:S1", "", ",'attributes':['temperature']", ",'accept':'application/geo+json'");
  tickAt(NOW);
  CorNode* bodyP = testPeerBody(&peer, 1);
  COR_CHECK(strcasestr(testPeerRequest(&peer, 1), "\r\nContent-Type: application/geo+json\r\n") != NULL);
  COR_CHECK_STR(V(bodyP, "data|type"), "FeatureCollection");
  COR_CHECK_STR(S(M(bodyP, "data|features|0|geometry")), "{'type':'Point','coordinates':[1,2]}");
  done();
}



// A long @context URL is whole in the Link header
COR_TEST(aLongContext)
{
  char url[700] = "http://c.d/";
  char json[2048];

  memset(&url[11], 'x', 600);
  init();
  snprintf(json, sizeof(json), "{'id':'urn:S1','timeInterval':1,'entities':[{'type':'T'}],'_jcResolved':'%s','notification':{'endpoint':{'uri':'%s'}}}", url, peer.url);
  ldPernotCacheItemAdd(cacheP, J(json), cacheP, "t1");
  tickAt(NOW);
  char* linkP = strcasestr(testPeerRequest(&peer, 0), "\r\nLink: <");
  COR_CHECK(linkP != NULL);
  COR_CHECK((linkP != NULL) && (strncmp(&linkP[9], url, strlen(url)) == 0) && (strncmp(&linkP[9 + strlen(url)], ">; rel=", 7) == 0));
  COR_CHECK(strcasestr(testPeerRequest(&peer, 0), "\r\nNGSILD-Tenant: t1\r\n") != NULL);
  done();
}



static int         joinLevel = 0;
static const char* filterTo  = NULL;

static void join(CorNode* dataP, const char* mode, int level, bool sysAttrs, void* tenantP)
{
  COR_CHECK(tenantP == cacheP);
  COR_CHECK(sysAttrs == false);
  COR_CHECK_STR(mode, "flat");
  joinLevel = level;
  corTreeChildAdd(dataP, J("{'id':'urn:Linked','type':'https://example.org/Room'}"));
}

static void filter(void* tenantP, const char* subId, CorNode* dataP, CorAlloc* kaP)
{
  (void) kaP;
  COR_CHECK(tenantP == cacheP);
  COR_CHECK_STR(subId, "urn:S1");
  for (CorNode* eP = dataP->value.head; eP != NULL; )
  {
    CorNode* nextP = eP->next;

    if ((filterTo == NULL) || (strcmp(corTreeLookup(eP, "id")->value.s, filterTo) != 0))
      corTreeChildRemove(dataP, eP);
    eP = nextP;
  }
}

COR_TEST(theHooks)
{
  init();
  ldLinkedEntitiesHookSet(join);

  add("urn:S1", "", ",'join':'flat','attributes':['x']", "");
  tickAt(NOW);
  COR_CHECK_INT(joinLevel, 1);
  COR_CHECK_STR(V(testPeerBody(&peer, 0), "data|1|id"), "urn:Linked");

  add("urn:S1", "", ",'join':'@none'", "");
  joinLevel = 0;
  tickAt(NOW);
  COR_CHECK_INT(joinLevel, 0);

  // What the subscriber may not read is not in it
  ldNotifyFilterHook = filter;
  filterTo           = "urn:Linked";
  add("urn:S1", "", ",'join':'flat','joinLevel':2", "");
  tickAt(NOW);
  COR_CHECK_INT(joinLevel, 2);
  COR_CHECK_STR(V(testPeerBody(&peer, 2), "data|0|id"), "urn:Linked");

  // Nothing left: no notification, and no failure of the receiver's
  filterTo = NULL;
  LdPernotItem* itemP = add("urn:S1", "", "", "");
  tickAt(NOW);
  COR_CHECK_INT(testPeerCount(&peer), 3);
  COR_CHECK_INT(itemP->timesFailed, 0);
  COR_CHECK_INT(itemP->timesSent, 0);
  COR_CHECK_INT(itemP->state, LdPernotActive);
  done();
}



static char sentUri[128];
static char sentPayload[4096];

static bool has(const char* uri) { return strncmp(uri, "mqtt:", 5) == 0; }

static bool sendIt(const char* uri, const char* payload, const char* infoJson)
{
  (void) infoJson;
  snprintf(sentUri, sizeof(sentUri), "%s", uri);
  snprintf(sentPayload, sizeof(sentPayload), "%s", payload);
  return true;
}

COR_TEST(anotherTransport)
{
  init();
  ldNotifyTransportSet(has, sendIt);

  LdPernotItem* itemP = ldPernotCacheItemAdd(cacheP, X("{'id':'urn:S1','timeInterval':1,'entities':[{'type':'Building'}],'jsonldContext':'" TEST_CONTEXT "',"
                                                       "'notification':{'attributes':['x'],'endpoint':{'uri':'mqtt://a/b'}}}"), cacheP, "t1");
  tickAt(NOW);
  COR_CHECK_STR(sentUri, "mqtt://a/b");
  CorNode* sentP = J(sentPayload);
  COR_CHECK_STR(V(sentP, "metadata|Content-Type"), "application/json");
  COR_CHECK_STR(V(sentP, "metadata|Link"), "<" TEST_CONTEXT ">; rel=\"http://www.w3.org/ns/json-ld#context\"; type=\"application/ld+json\"");
  COR_CHECK_STR(V(sentP, "body|data|0|type"), "Building");
  COR_CHECK_INT(itemP->timesFailed, 0);
  done();
}



static char streamed[4096];

static bool stream(void* tenantP, const char* subId, bool csrSub, const char* body)
{
  COR_CHECK(tenantP == cacheP);
  COR_CHECK_STR(subId, "urn:S1");
  COR_CHECK(csrSub == false);
  snprintf(streamed, sizeof(streamed), "%s", body);
  return true;
}

// An event has no headers: the @context is in the body. The NGSIv2 formats are of change-driven notifications
COR_TEST(anEventStream)
{
  init();
  ldNotifyStreamSet(stream);

  LdPernotItem* itemP = ldPernotCacheItemAdd(cacheP, X("{'id':'urn:S1','timeInterval':1,'entities':[{'type':'Building'}],'notification':{'format':'x-ngsiv2-normalized',"
                                                       "'attributes':['x'],'x-ngsiv2-metadata':['actionType'],'endpoint':{'uri':'urn:ngsi-ld:self'}}}"), cacheP, NULL);
  tickAt(NOW);
  COR_CHECK_INT(itemP->timesFailed, 0);
  COR_CHECK_INT(itemP->timesSent, 1);
  CorNode* bodyP = J(streamed);
  COR_CHECK_STR(V(bodyP, "data|0|id"), "urn:B1");
  COR_CHECK_STR(V(bodyP, "data|0|@context"), corLdCoreContext()->url);
  COR_CHECK_INT(itemP->subP->format, LdFormatNone);
  done();
}
#endif  // mocks


COR_TEST(theCache)
{
  testInit();
  cacheP = ldPernotCacheCreate();

  LdPernotItem* aP = ldPernotCacheItemAdd(cacheP, J("{'id':'urn:A','timeInterval':1,'notification':{}}"), cacheP, NULL);
  LdPernotItem* bP = ldPernotCacheItemAdd(cacheP, J("{'id':'urn:B','timeInterval':1,'notification':{}}"), cacheP, NULL);
  LdPernotItem* cP = ldPernotCacheItemAdd(cacheP, J("{'id':'urn:C','timeInterval':1,'notification':{}}"), cacheP, NULL);

  COR_CHECK(ldPernotCacheItemLookup(cacheP, "urn:B") == bP);
  COR_CHECK(ldPernotCacheItemLookup(cacheP, "urn:X") == NULL);
  COR_CHECK(ldPernotCacheItemLookup(cacheP, NULL)    == NULL);
  COR_CHECK(ldPernotCacheItemLookup(NULL, "urn:B")   == NULL);
  COR_CHECK(ldPernotCacheItemLookupPinned(NULL, "urn:B")   == NULL);
  COR_CHECK(ldPernotCacheItemLookupPinned(cacheP, "urn:X") == NULL);

  // Replaced: in its place, with its history
  bP->timesSent = 5;
  bP->lastNotification = 17;
  COR_CHECK(ldPernotCacheItemLookupPinned(cacheP, "urn:B") == bP);
  COR_CHECK(ldPernotCacheItemReplace(cacheP, J("{'id':'urn:B','timeInterval':2,'notification':{}}"), cacheP, NULL) == true);
  LdPernotItem* b2P = ldPernotCacheItemLookup(cacheP, "urn:B");
  COR_CHECK(b2P != bP);
  COR_CHECK_INT(b2P->timesSent, 5);
  COR_CHECK_INT(b2P->lastNotification, 17);
  COR_CHECK_INT(b2P->timeInterval, 2);
  COR_CHECK(aP->next == b2P);
  COR_CHECK(b2P->next == cP);
  COR_CHECK(bP->retired == true);
  COR_CHECK_STR(bP->subId, "urn:B");                       // still pinned

  COR_CHECK(ldPernotCacheItemReplace(cacheP, J("{'id':'urn:A','timeInterval':2,'notification':{}}"), cacheP, NULL) == true);
  COR_CHECK(ldPernotCacheItemReplace(cacheP, J("{'id':'urn:C','timeInterval':2,'notification':{}}"), cacheP, NULL) == true);
  COR_CHECK(cacheP->tail == ldPernotCacheItemLookup(cacheP, "urn:C"));
  COR_CHECK(ldPernotCacheItemReplace(cacheP, J("{'id':'urn:X','timeInterval':2,'notification':{}}"), cacheP, NULL) == false);
  COR_CHECK(ldPernotCacheItemReplace(cacheP, J("{'timeInterval':2}"), cacheP, NULL) == false);
  COR_CHECK(ldPernotCacheItemReplace(NULL, J("{}"), NULL, NULL) == false);
  COR_CHECK(ldPernotCacheItemReplace(cacheP, NULL, NULL, NULL)  == false);

  // Removed while pinned, and out of the retired ones' middle
  LdPernotItem* a2P = ldPernotCacheItemLookupPinned(cacheP, "urn:A");
  LdPernotItem* c2P = ldPernotCacheItemLookupPinned(cacheP, "urn:C");
  COR_CHECK(ldPernotCacheItemRemove(cacheP, "urn:A") == true);
  COR_CHECK(ldPernotCacheItemRemove(cacheP, "urn:C") == true);
  COR_CHECK(cacheP->tail == b2P);
  COR_CHECK(ldPernotCacheItemRemove(cacheP, "urn:C") == false);
  COR_CHECK(ldPernotCacheItemRemove(cacheP, NULL)    == false);
  COR_CHECK(ldPernotCacheItemRemove(NULL, "urn:C")   == false);
  ldPernotCacheItemUnpin(a2P);
  COR_CHECK(ldPernotCacheItemRemove(cacheP, "urn:X") == false);
  COR_CHECK(cacheP->retiredList == c2P);
  COR_CHECK(c2P->next == bP);
  ldPernotCacheItemUnpin(c2P);
  COR_CHECK(ldPernotCacheItemRemove(cacheP, "urn:B") == true);
  COR_CHECK(cacheP->head == NULL);
  COR_CHECK(cacheP->tail == NULL);

  ldPernotCacheItemPin(NULL);
  ldPernotCacheItemUnpin(NULL);
  ldPernotCacheRdLock(NULL);
  ldPernotCacheUnlock(NULL);
  ldPernotCacheRelease(cacheP);                            // bP still pinned: freed at the end
  testRequestEnd();
}



#if defined(__linux__)    // mocks
static void* noCalloc(size_t n, size_t size) { (void) n; (void) size; return NULL; }

COR_TEST(noMemory)
{
  testInit();
  cacheP = ldPernotCacheCreate();
  CorNode* subP = J("{'id':'urn:A','timeInterval':1,'notification':{}}");

  callocMock = noCalloc;
  LdPernotCache* noneP    = ldPernotCacheCreate();
  LdPernotItem*  itemP    = ldPernotCacheItemAdd(cacheP, subP, NULL, NULL);
  bool           replaced = ldPernotCacheItemReplace(cacheP, subP, NULL, NULL);
  callocMock = NULL;

  COR_CHECK(noneP == NULL);
  COR_CHECK(itemP == NULL);
  COR_CHECK(replaced == false);
  ldPernotCacheRelease(cacheP);
  testRequestEnd();
}


static bool stop;

static void* patcher(void* vP)
{
  testRequest();
  for (int i = 0; i < 300; i++)
  {
    ldPernotCacheItemReplace(cacheP, J("{'id':'urn:S1','timeInterval':1,'entities':[{'type':'T'}],'notification':{'endpoint':{'uri':'mqtt://a'}}}"), cacheP, NULL);
    ldPernotCacheItemRemove(cacheP, "urn:S2");
    ldPernotCacheItemAdd(cacheP, J("{'id':'urn:S2','timeInterval':1,'entities':[{'type':'T'}],'notification':{'endpoint':{'uri':'mqtt://a'}}}"), cacheP, NULL);
    LdPernotItem* itemP = ldPernotCacheItemLookupPinned(cacheP, "urn:S1");
    if ((itemP == NULL) || (strcmp(itemP->endpointUri, "mqtt://a") != 0))
      __atomic_add_fetch((int*) vP, 1, __ATOMIC_SEQ_CST);
    ldPernotCacheItemUnpin(itemP);
    corAllocBufferReset(&corRest.kalloc, true);
  }
  __atomic_store_n(&stop, true, __ATOMIC_SEQ_CST);
  testRequestEnd();
  return NULL;
}

COR_TEST(patchedWhileItNotifies)
{
  pthread_t tid;
  int       bad = 0;

  init();
  ldNotifyTransportSet(has, sendIt);
  ldPernotCacheItemAdd(cacheP, J("{'id':'urn:S1','timeInterval':1,'entities':[{'type':'T'}],'notification':{'endpoint':{'uri':'mqtt://a'}}}"), cacheP, NULL);
  pthread_create(&tid, NULL, patcher, &bad);

  for (uint64_t i = 1; __atomic_load_n(&stop, __ATOMIC_SEQ_CST) == false; i++)
  {
    tickAt(NOW + 2 * i * SECOND);
    corAllocBufferReset(&corRest.kalloc, true);
    usleep(50);                                            // not holding the cache's lock: back to back, under valgrind (one thread at a time), the ticks kept the patcher out of it
  }
  pthread_join(tid, NULL);
  tickAt(2 * NOW);
  COR_CHECK_INT(bad, 0);
  COR_CHECK(ldPernotCacheItemLookup(cacheP, "urn:S1")->timesSent > 0);
  done();
}
#endif  // mocks
