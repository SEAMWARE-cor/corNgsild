//
// FILE            ldCsrSubNotifyTest.c
//
// AUTHOR          Ken Zangelin
//
// Copyright 2026 Seamware
// SPDX-License-Identifier: Apache-2.0
//
// ldCsrSubNotify.c - TS 104-175 § 9.4, § 12.4.2.4, § 12.4.7: who is told about which Context Source Registration
//
#include <pthread.h>                                     // pthread_create

#include "corNgsild/ldCsrSubNotify.h"                    // ldCsrSubInitialNotify
#include "corNgsild/ldNotifyStream.h"                    // ldNotifyStreamHook
#include "corNgsild/ldNotifyTransport.h"                 // ldNotifyTransportSet
#include "corNgsild/ldRegCache.h"                        // ldRegCacheCreate
#include "corNgsild/ldSubCache.h"                        // ldSubCacheCreate

#include "testNgsild.C.h"                                // testInit, J, X, S, TestPeer
#include "mocks.h"                                       // reallocMock



#define T       EX "temperature"
#define H       EX "humidity"
#define NOW     1700000000000000000ULL
#define SECOND  1000000000ULL

static LdSubCache*      subCacheP;
static LdRegCache*      regCacheP;
static TestPeer         peer;

#if defined(__linux__)    // mocks
static LdPeriodicTickFn tick;

static void capture(LdPeriodicTickFn fn, void* ctx) { (void) ctx; tick = fn; }

static void visitAll(LdTenantCachesVisitFn visit, void* arg)
{
  LdTenantCaches noneV[] = { { .regSubCacheP = NULL, .regCacheP = regCacheP }, { .regSubCacheP = subCacheP, .regCacheP = NULL } };
  LdTenantCaches caches  = { .regSubCacheP = subCacheP, .regCacheP = regCacheP };

  visit(&noneV[0], arg);
  visit(&noneV[1], arg);
  visit(&caches, arg);
}
#endif  // mocks


static void init(void)
{
  static const char* answerV[] = { ANSWER_200 };

  testInit();
  testContext();
  testPeerStart(&peer, answerV, 1);
  subCacheP = ldSubCacheCreate();
  regCacheP = ldRegCacheCreate();
}

static void done(void)
{
  ldCsrSubPendingDiscard();
  ldSubCacheRelease(subCacheP);
  ldRegCacheRelease(regCacheP);
  testPeerStop(&peer);
  testRequestEnd();
}

// members: of the subscription, notification: of its notification, endpoint: of that one's endpoint
static LdSubCacheItem* sub(const char* id, const char* members, const char* notification, const char* endpoint)
{
  char json[2048];

  snprintf(json, sizeof(json), "{'id':'%s','type':'Subscription','jsonldContext':'" TEST_CONTEXT "'%s,'notification':{'endpoint':{'uri':'%s/%s'%s}%s}}",
           id, members, peer.url, &id[4], endpoint, notification);
  return ldSubCacheItemAdd(subCacheP, X(json), NULL, LdFormatUnset);
}

static LdRegCacheItem* reg(const char* id, const char* information, const char* members)
{
  char json[2048];

  snprintf(json, sizeof(json), "{'id':'%s','type':'ContextSourceRegistration','endpoint':'http://cs.example','createdAt':7,'information':[%s]%s}", id, information, members);
  return ldRegCacheItemAdd(regCacheP, X(json), &corRest.kalloc);
}

// The registrations of the last initial notification
static const char* initially(LdSubCacheItem* itemP)
{
  static char ids[256];
  int         before = testPeerCount(&peer);

  ldCsrSubInitialNotify(regCacheP, itemP);
  COR_CHECK_INT(testPeerCount(&peer), before);           // after the response only
  ldCsrSubDispatchPending();
  if (testPeerCount(&peer) == before)
    return "nothing sent";

  ids[0] = 0;
  for (CorNode* regP = corTreeLookup(testPeerBody(&peer, before), "data")->value.head; regP != NULL; regP = regP->next)
  {
    if (ids[0] != 0) strcat(ids, " ");
    strcat(ids, &corTreeLookup(regP, "id")->value.s[4]);
  }
  return ids;
}

static bool has(const char* ids, const char* id) { return strstr(ids, id) != NULL; }



#define TOWER "{'type':'Tower'}"
#define B     "'type':'Building'"

// § 9.4.2
COR_TEST(whichRegistrations)
{
  static const struct { const char* sub; const char* notification; const char* info; const char* members; bool matches; } v[] =
  {
    { ",'entities':[{" B "}]",                                "", "{'entities':[{" B "}]}",                                "", true  },
    { ",'entities':[{" B "}]",                                "", "{'entities':[" TOWER "]}",                              "", false },
    { ",'entities':[{" B "}]",                                "", "{'entities':[" TOWER ",{" B "}]}",                      "", true  },
    { ",'entities':[{" B "}]",                                "", "{'entities':[" TOWER "]},{'entities':[{" B "}]}",       "", true  },
    { ",'entities':[{" B "}]",                                "", "{'attributeNames':['temperature']}",                    "", true  },
    { ",'entities':[" TOWER ",{" B "}]",                      "", "{'entities':[{" B "}]}",                                "", true  },
    { "",                                                     "", "{'entities':[{" B "}]}",                                "", true  },
    // The selector of Entity Types is an expression
    { ",'entities':[{'type':'" EX "Building|" EX "Room'}]",               "", "{'entities':[{" B "}]}",                                "", true  },
    { ",'entities':[{'type':'" EX "Building|" EX "Room'}]",               "", "{'entities':[" TOWER "]}",                              "", false },
    { ",'entities':[{'type':'" EX "Tower|(" EX "Building;" EX "Room)'}]",       "", "{'entities':[{'type':'Room'}]}",                        "", true  },
    // Identifiers
    { ",'entities':[{" B ",'id':'urn:B1'}]",                  "", "{'entities':[{" B "}]}",                                "", true  },
    { ",'entities':[{" B ",'id':'urn:B1'}]",                  "", "{'entities':[{" B ",'id':'urn:B1'}]}",                  "", true  },
    { ",'entities':[{" B ",'id':'urn:B1'}]",                  "", "{'entities':[{" B ",'id':'urn:B2'}]}",                  "", false },
    { ",'entities':[{" B ",'id':'urn:B1'}]",                  "", "{'entities':[{" B ",'idPattern':'^urn:B'}]}",           "", true  },
    { ",'entities':[{" B ",'id':'urn:B1'}]",                  "", "{'entities':[{" B ",'idPattern':'^urn:C'}]}",           "", false },
    { ",'entities':[{" B ",'idPattern':'^urn:B'}]",           "", "{'entities':[{" B ",'id':'urn:B2'}]}",                  "", true  },
    { ",'entities':[{" B ",'idPattern':'^urn:B'}]",           "", "{'entities':[{" B ",'id':'urn:C2'}]}",                  "", false },
    { ",'entities':[{" B ",'idPattern':'^urn:B'}]",           "", "{'entities':[{" B ",'idPattern':'^urn:C'}]}",           "", true  },
    { ",'entities':[{" B ",'idPattern':'^urn:B'}]",           "", "{'entities':[{" B "}]}",                                "", true  },
    { ",'entities':[{" B "}]",                                "", "{'entities':[{" B ",'id':'urn:C2'}]}",                  "", true  },
    { ",'entities':[{'type':'*','id':'urn:B1'}]",             "", "{'entities':[{" B "}]}",                                "", true  },
    { ",'entities':[{'type':'*','id':'urn:B1'}]",             "", "{'entities':[{" B ",'id':'urn:B2'}]}",                  "", false },
    { ",'entities':[{'idPattern':'^urn:B'}]",                 "", "{'entities':[{" B ",'id':'urn:B2'}]}",                  "", true  },
    // Attributes: the watched ones and the notified ones together
    { ",'watchedAttributes':['temperature']", ",'attributes':['humidity']", "{'attributeNames':['humidity']}",             "", true  },
    { ",'watchedAttributes':['temperature']", ",'attributes':['humidity']", "{'attributeNames':['temperature']}",           "", true  },
    { ",'watchedAttributes':['temperature']", ",'attributes':['humidity']", "{'attributeNames':['name']}",              "", false },
    { ",'watchedAttributes':['temperature']", ",'attributes':['humidity']", "{'entities':[{" B "}]}",                      "", true  },
    { ",'watchedAttributes':['temperature']", ",'attributes':['*']",        "{'attributeNames':['name']}",                 "", true  },
    { ",'entities':[{" B "}]",                ",'attributes':['humidity']", "{'entities':[{" B "}],'attributeNames':['name']}", "", false },
    // Both in one RegistrationInfo
    { ",'entities':[{" B "}]",                ",'attributes':['humidity']", "{'entities':[{" B "}],'attributeNames':['name']},{'entities':[" TOWER "],'attributeNames':['humidity']}", "", false },
    // The context source filter
    { ",'entities':[{" B "}],'csf':'floor>5'",                "", "{'entities':[{" B "}]}",                                "", false },
    { ",'entities':[{" B "}],'csf':'floor>5'",                "", "{'entities':[{" B "}]}", ",'floor':{'type':'Property','value':5}", false },
    { ",'entities':[{" B "}],'csf':'floor>5'",                "", "{'entities':[{" B "}]}", ",'floor':{'type':'Property','value':6}", true  },
    // The latest information, or that of a time
    { ",'entities':[{" B "}]",                                "", "{'entities':[{" B "}]}", ",'observationInterval':{'startAt':'2020-01-01T00:00:00Z'}", false },
    { ",'entities':[{" B "}]",                                "", "{'entities':[{" B "}]}", ",'managementInterval':{'startAt':'2020-01-01T00:00:00Z'}",  false },
    { ",'entities':[{" B "}],'temporalQ':{'timerel':'after','timeAt':'2021-01-01T00:00:00Z'}", "", "{'entities':[{" B "}]}", ",'observationInterval':{'startAt':'2020-01-01T00:00:00Z'}", true },
    { ",'entities':[{" B "}],'temporalQ':{'timerel':'after','timeAt':'2021-01-01T00:00:00Z'}", "", "{'entities':[{" B "}]}", "",                         false },
    { ",'entities':[{" B "}]",                                "", "",                                                      "", false }
  };

  init();
  for (int i = 0; i < (int) (sizeof(v) / sizeof(v[0])); i++)
  {
    char id[32];
    snprintf(id, sizeof(id), "urn:S%d", i);
    LdSubCacheItem* itemP = sub(id, v[i].sub, v[i].notification, "");
    reg("urn:R1", v[i].info, v[i].members);
    const char* want = (v[i].matches == true) ? "R1" : "";
    const char* got  = initially(itemP);
    if (strcmp(got, want) != 0)
      printf("  subscription %d%s%s and registration %s%s\n", i, v[i].sub, v[i].notification, v[i].info, v[i].members);
    COR_CHECK_STR(got, want);
    ldRegCacheItemRemove(regCacheP, "urn:R1");
  }
  done();
}



// § 5.2.6.9.4, and of a registration only its matching RegistrationInfo elements
COR_TEST(theContent)
{
  init();
  sub("urn:S1", ",'entities':[{" B "}],'watchedAttributes':['temperature']", ",'attributes':['temperature']", "");
  LdRegCacheItem* regP = reg("urn:R1", "{'entities':[" TOWER "]},{'entities':[{" B "}],'attributeNames':['temperature']},{'entities':[{" B "}],'attributeNames':['name']},{'attributeNames':['temperature']}", "");
  corRest.requestStartTime = NOW;
  corNgsild.tenantName     = "t1";
  ldCsrSubOnRegCreate(subCacheP, regP);
  ldCsrSubDispatchPending();

  CorNode* bodyP = testPeerBody(&peer, 0);
  COR_CHECK_STR(S(M(bodyP, "data")), "[{'id':'urn:R1','type':'ContextSourceRegistration','endpoint':'http://cs.example','information':["
                "{'entities':[{'type':'Building'}],'attributeNames':['temperature']},{'attributeNames':['temperature']}]}]");
  COR_CHECK_STR(V(bodyP, "type"),           "ContextSourceNotification");
  COR_CHECK_STR(V(bodyP, "subscriptionId"), "urn:S1");
  COR_CHECK_STR(V(bodyP, "triggerReason"),  "newlyMatching");
  COR_CHECK(strncmp(V(bodyP, "id"), "urn:ngsi-ld:Notification:", 25) == 0);
  COR_CHECK_INT(strlen(V(bodyP, "notifiedAt")), sizeof("2023-11-14T22:13:20.000Z") - 1);
  COR_CHECK_STR(testPeerHeader(&peer, 0, "Content-Type"),  "application/json");
  COR_CHECK_STR(testPeerHeader(&peer, 0, "NGSILD-Tenant"), "t1");
  COR_CHECK_STR(testPeerHeader(&peer, 0, "Link"), "<" TEST_CONTEXT ">; rel=\"http://www.w3.org/ns/json-ld#context\"; type=\"application/ld+json\"");
  done();
}



// § 6.5.3: the @context in the body or in a header, whatever its length
COR_TEST(theMediaType)
{
  init();
  static char longUrl[1024];
  strcpy(longUrl, "http://context.test/");
  memset(&longUrl[strlen(longUrl)], 'c', 900);

  LdSubCacheItem* itemP = sub("urn:S1", ",'entities':[{" B "}]", "", ",'accept':'application/ld+json','receiverInfo':[{'key':'X-Key','value':'k'}]");
  reg("urn:R1", "{'entities':[{" B "}]}", "");
  COR_CHECK_STR(initially(itemP), "R1");
  COR_CHECK_STR(testPeerHeader(&peer, 0, "Content-Type"), "application/ld+json");
  COR_CHECK(testPeerHeader(&peer, 0, "Link") == NULL);
  COR_CHECK_STR(testPeerHeader(&peer, 0, "X-Key"), "k");
  COR_CHECK_STR(V(testPeerBody(&peer, 0), "data|0|@context"), TEST_CONTEXT);

  itemP = sub("urn:S2", ",'entities':[{" B "}]", "", "");
  itemP->contextUrl = longUrl;
  COR_CHECK_STR(initially(itemP), "R1");
  const char* linkP = testPeerHeader(&peer, 1, "Link");
  COR_CHECK((linkP != NULL) && (strstr(linkP, "; type=\"application/ld+json\"") != NULL));

  itemP->contextUrl = NULL;
  COR_CHECK_STR(initially(itemP), "R1");
  linkP = testPeerHeader(&peer, 2, "Link");
  COR_CHECK((linkP != NULL) && (strstr(linkP, "ngsi-ld-core-context") != NULL));
  done();
}



COR_TEST(whoIsNotTold)
{
  init();
  LdRegCacheItem* regP = reg("urn:R1", "{'entities':[{" B "}]}", "");
  corRest.requestStartTime = NOW;

  LdSubCacheItem* pausedP  = sub("urn:S1", ",'entities':[{" B "}]", "", "");
  LdSubCacheItem* expiredP = sub("urn:S2", ",'entities':[{" B "}]", "", "");
  LdSubCacheItem* overP    = sub("urn:S3", ",'entities':[{" B "}]", "", "");
  LdSubCacheItem* coolP    = sub("urn:S4", ",'entities':[{" B "}]", "", ",'cooldown':5000");
  LdSubCacheItem* nowhereP = sub("urn:S5", ",'entities':[{" B "}]", "", "");
  pausedP->status       = LdSubStatusPaused;
  expiredP->status      = LdSubStatusExpired;
  overP->expiresAt      = NOW - 1;
  coolP->lastFailure    = NOW - SECOND;
  coolP->modifiedAt     = 1;
  nowhereP->endpointUri = NULL;

  COR_CHECK_STR(initially(pausedP),  "nothing sent");
  COR_CHECK_STR(initially(expiredP), "nothing sent");
  COR_CHECK_STR(initially(overP),    "nothing sent");
  COR_CHECK_STR(initially(coolP),    "nothing sent");
  COR_CHECK_STR(initially(nowhereP), "nothing sent");
  ldCsrSubInitialNotify(NULL, coolP);
  ldCsrSubInitialNotify(regCacheP, NULL);

  char** idV = ldCsrSubMatchingSubIds(subCacheP, regP, &corRest.kalloc);
  COR_CHECK((idV != NULL) && (idV[0] != NULL) && (idV[1] != NULL) && (idV[2] == NULL));      // S4 and S5
  ldCsrSubOnRegCreate(subCacheP, regP);
  ldCsrSubOnRegUpdate(subCacheP, regP, idV);
  ldCsrSubOnRegDelete(subCacheP, regP);
  COR_CHECK_INT(corNgsild.csrPendingN, 0);

  ldCsrSubOnRegCreate(NULL, regP);
  ldCsrSubOnRegDelete(subCacheP, NULL);
  ldCsrSubOnRegUpdate(NULL, regP, idV);
  COR_CHECK(ldCsrSubMatchingSubIds(NULL, regP, &corRest.kalloc) == NULL);
  done();
}



static const char* reason(void)
{
  int before = testPeerCount(&peer);

  ldCsrSubDispatchPending();
  if (testPeerCount(&peer) == before)
    return "none";
  COR_CHECK_INT(testPeerCount(&peer), before + 1);
  return V(testPeerBody(&peer, before), "triggerReason");
}

// § 12.4.7: matching before, after, or both; created and deleted
COR_TEST(theReasons)
{
  init();
  sub("urn:S1", ",'entities':[{" B "}]", "", "");
  sub("urn:S2", ",'entities':[{" B "}],'timeInterval':60", "", "")->timeInterval = 60;        // periodically only
  LdRegCacheItem* yesP = reg("urn:R1", "{'entities':[{" B "}]}", "");
  LdRegCacheItem* noP  = reg("urn:R2", "{'entities':[" TOWER "]}", "");

  char** yesV = ldCsrSubMatchingSubIds(subCacheP, yesP, &corRest.kalloc);
  char** noV  = ldCsrSubMatchingSubIds(subCacheP, noP,  &corRest.kalloc);
  COR_CHECK((yesV != NULL) && (strcmp(yesV[0], "urn:S1") == 0));
  COR_CHECK(noV == NULL);

  ldCsrSubOnRegCreate(subCacheP, yesP);        COR_CHECK_STR(reason(), "newlyMatching");
  ldCsrSubOnRegCreate(subCacheP, noP);         COR_CHECK_STR(reason(), "none");
  ldCsrSubOnRegUpdate(subCacheP, yesP, yesV);  COR_CHECK_STR(reason(), "updated");
  ldCsrSubOnRegUpdate(subCacheP, yesP, noV);   COR_CHECK_STR(reason(), "newlyMatching");
  ldCsrSubOnRegUpdate(subCacheP, noP,  yesV);  COR_CHECK_STR(reason(), "noLongerMatching");
  ldCsrSubOnRegUpdate(subCacheP, noP,  noV);   COR_CHECK_STR(reason(), "none");
  ldCsrSubOnRegDelete(subCacheP, yesP);        COR_CHECK_STR(reason(), "noLongerMatching");
  ldCsrSubOnRegDelete(subCacheP, noP);         COR_CHECK_STR(reason(), "none");
  char* otherV[] = { "urn:S9", NULL };
  ldCsrSubOnRegUpdate(subCacheP, yesP, otherV); COR_CHECK_STR(reason(), "newlyMatching");
  done();
}



// The outcome in the subscription, § 12.4.7; a subscription deleted before its notification left
COR_TEST(theOutcome)
{
  init();
  static const char* badV[] = { ANSWER_500 };
  static TestPeer    badPeer;
  testPeerStart(&badPeer, badV, 1);
  LdRegCacheItem*    regP   = reg("urn:R1", "{'entities':[{" B "}]}", "");
  LdSubCacheItem*    itemP  = sub("urn:S1", ",'entities':[{" B "}]", "", ",'timeout':3000");

  corRest.requestStartTime = NOW;
  ldCsrSubOnRegCreate(subCacheP, regP);
  ldCsrSubDispatchPending();
  COR_CHECK_INT(itemP->timesSent, 1);
  COR_CHECK_INT(itemP->lastNotification, NOW);
  COR_CHECK_INT(itemP->lastSuccess, NOW);
  COR_CHECK_INT(itemP->timesFailed, 0);

  char* uri = itemP->endpointUri;
  itemP->endpointUri       = badPeer.url;
  corRest.requestStartTime = NOW + SECOND;
  ldCsrSubOnRegCreate(subCacheP, regP);
  ldCsrSubDispatchPending();
  COR_CHECK_INT(itemP->timesSent, 2);
  COR_CHECK_INT(itemP->timesFailed, 1);
  COR_CHECK_INT(itemP->lastSuccess, NOW);
  COR_CHECK_INT(itemP->lastFailure, NOW + SECOND);
  itemP->endpointUri = uri;

  int before = testPeerCount(&peer);
  ldCsrSubOnRegCreate(subCacheP, regP);
  ldSubCacheItemRemove(subCacheP, "urn:S1");
  ldCsrSubDispatchPending();
  COR_CHECK_INT(testPeerCount(&peer), before + 1);

  sub("urn:S2", ",'entities':[{" B "}]", "", "");
  ldCsrSubOnRegCreate(subCacheP, regP);
  ldCsrSubPendingDiscard();
  ldCsrSubDispatchPending();
  COR_CHECK_INT(testPeerCount(&peer), before + 1);
  testPeerStop(&badPeer);
  done();
}



static char sentUri[128];
static char sentPayload[64 * 1024];

static bool isMqtt(const char* uri) { return strncmp(uri, "mqtt:", 5) == 0; }

static bool mqttSend(const char* uri, const char* payload, const char* infoJson)
{
  (void) infoJson;
  strcpy(sentUri, uri);
  snprintf(sentPayload, sizeof(sentPayload), "%s", payload);
  return strcmp(uri, "mqtt://a/t") == 0;
}

COR_TEST(anotherTransport)
{
  init();
  ldNotifyTransportSet(isMqtt, mqttSend);
  LdSubCacheItem* itemP = sub("urn:S1", ",'entities':[{" B "}]", "", "");
  reg("urn:R1", "{'entities':[{" B "}]}", "");
  corRest.requestStartTime = NOW;
  itemP->endpointUri       = "mqtt://a/t";
  COR_CHECK_STR(initially(itemP), "nothing sent");                       // to the peer
  COR_CHECK_STR(sentUri, "mqtt://a/t");
  COR_CHECK_STR(V(J(sentPayload), "metadata|Content-Type"), "application/json");
  COR_CHECK_INT(itemP->timesSent, 1);
  COR_CHECK_INT(itemP->lastSuccess, NOW);
  itemP->endpointUri = "mqtt://b/t";
  initially(itemP);
  COR_CHECK_INT(itemP->timesSent, 2);
  COR_CHECK_INT(itemP->timesFailed, 1);
  COR_CHECK_INT(itemP->lastFailure, NOW);
  done();
}



#if defined(__linux__)    // mocks
static int streamN = 0;
static bool stream(void* tenantP, const char* subId, bool csrSub, const char* body)
{
  (void) tenantP;
  COR_CHECK_STR(subId, "urn:S1");
  COR_CHECK(csrSub == true);
  snprintf(sentPayload, sizeof(sentPayload), "%s", body);
  ++streamN;
  return true;
}

static void tickAt(uint64_t now)
{
  corRest.requestStartTime = now;
  tick(NULL, now, &corRest.kalloc);
}

// § 12.4.7: every timeInterval, a change or not
COR_TEST(periodically)
{
  ldPeriodicLoopRegisterMock = capture;
  init();
  ldCsrSubPeriodicLoopRegister(NULL);
  tickAt(NOW);
  ldCsrSubPeriodicLoopRegister(visitAll);

  LdSubCacheItem* itemP = sub("urn:S1", ",'entities':[{" B "}]", "", ",'cooldown':30000");
  sub("urn:S2", ",'entities':[{" B "}]", "", "");                        // when something changes
  itemP->timeInterval     = 10;
  itemP->lastNotification = NOW;
  tickAt(NOW + 9 * SECOND);
  COR_CHECK_INT(testPeerCount(&peer), 0);
  tickAt(NOW + 10 * SECOND);
  COR_CHECK_INT(testPeerCount(&peer), 1);
  COR_CHECK_STR(S(M(testPeerBody(&peer, 0), "data")), "[]");
  COR_CHECK_INT(itemP->lastNotification, NOW + 10 * SECOND);
  tickAt(NOW + 11 * SECOND);
  COR_CHECK_INT(testPeerCount(&peer), 1);

  // More registrations than the first array holds
  for (int i = 0; i < 40; i++)
  {
    char id[32];
    snprintf(id, sizeof(id), "urn:R%d", i);
    reg(id, ((i % 4) == 3) ? "{'entities':[" TOWER "]}" : "{'entities':[{" B "}]}", "");
  }
  tickAt(NOW + 20 * SECOND);
  COR_CHECK_INT(testPeerCount(&peer), 2);
  int n = 0;
  for (CorNode* p = M(testPeerBody(&peer, 1), "data")->value.head; p != NULL; p = p->next)
    ++n;
  COR_CHECK_INT(n, 30);

  // Not one that is paused, over, cooling down or has nowhere to go
  uint64_t t = NOW + 100 * SECOND;
  itemP->status = LdSubStatusPaused;                             tickAt(t);
  itemP->status = LdSubStatusExpired;                            tickAt(t);
  itemP->status = LdSubStatusActive;  itemP->expiresAt = t;      tickAt(t);
  itemP->expiresAt = 0;  itemP->lastFailure = t - SECOND;  itemP->modifiedAt = 1;  tickAt(t);
  char* uri = itemP->endpointUri;
  itemP->lastFailure = 0;  itemP->endpointUri = NULL;            tickAt(t);
  COR_CHECK_INT(testPeerCount(&peer), 2);
  itemP->endpointUri = uri;

  // An event stream: once per interval, though it is counted when it is written
#if COR_WITH_EVENT_STREAM
  ldNotifyStreamSet(stream);
  itemP->endpointUri = "urn:ngsi-ld:self";
  const char* urlP      = itemP->contextUrl;
  itemP->contextUrl     = NULL;
  itemP->endpointAccept = CorMimeLdJson;
  tickAt(t);
  tickAt(t + SECOND);
  COR_CHECK_INT(streamN, 1);
  COR_CHECK(strstr(V(J(sentPayload), "data|0|@context"), "ngsi-ld-core-context") != NULL);
  itemP->contextUrl     = (char*) urlP;
  itemP->endpointUri = uri;
#endif

  // Many subscriptions
  t += 100 * SECOND;
  int before = testPeerCount(&peer);
  for (int i = 0; i < 40; i++)
  {
    char id[32];
    snprintf(id, sizeof(id), "urn:M%d", i);
    sub(id, ",'entities':[{" B "}]", "", "")->timeInterval = 1;
  }
  tickAt(t);
  COR_CHECK_INT(testPeerCount(&peer), before + 41);
  done();
}
#endif  // mocks


COR_TEST(manyRegistrationsAtFirst)
{
  init();
  LdSubCacheItem* itemP = sub("urn:S1", ",'entities':[{" B "}]", "", "");
  for (int i = 0; i < 40; i++)
  {
    char id[32];
    snprintf(id, sizeof(id), "urn:R%02d", i);
    reg(id, "{'entities':[{" B "}]}", "");
  }
  const char* ids = initially(itemP);
  COR_CHECK(has(ids, "R00") && has(ids, "R17") && has(ids, "R39"));
  COR_CHECK_INT(strlen(ids), 40 * 4 - 1);
  done();
}



#if defined(__linux__)    // mocks
static void* noRealloc(void* p, size_t size) { (void) p; (void) size; return NULL; }

COR_TEST(noMemory)
{
  init();
  LdSubCacheItem* itemP = sub("urn:S1", ",'entities':[{" B "}]", "", "");
  reallocMock = noRealloc;
  ldCsrSubInitialNotify(regCacheP, itemP);
  reallocMock = NULL;
  COR_CHECK_INT(corNgsild.csrPendingN, 0);
  COR_CHECK_INT(itemP->refCount, 0);

  for (int i = 0; i < 20; i++)
    ldCsrSubInitialNotify(regCacheP, itemP);
  COR_CHECK_INT(corNgsild.csrPendingN, 20);
  ldCsrSubPendingDiscard();
  COR_CHECK_INT(itemP->refCount, 0);
  done();
}



static int stopped = 0;

static void* registrar(void* arg)
{
  char id[32];

  testRequest();
  for (int i = 0; i < 60; i++)
  {
    char json[256];
    snprintf(id, sizeof(id), "urn:Q%ld", (long) arg);
    snprintf(json, sizeof(json), "{'id':'%s','endpoint':'http://cs.example','information':[{'entities':[{'type':'" EX "Building'}]}]}", id);

    ldRegCacheWrLock(regCacheP);
    LdRegCacheItem* regP = ldRegCacheItemAdd(regCacheP, J(json), &corRest.kalloc);
    ldCsrSubOnRegCreate(subCacheP, regP);
    ldCsrSubOnRegDelete(subCacheP, regP);
    ldRegCacheItemRemove(regCacheP, id);
    ldRegCacheUnlock(regCacheP);
    ldCsrSubDispatchPending();
    testRequestEnd();
    testRequest();
  }
  testRequestEnd();
  __atomic_add_fetch(&stopped, 1, __ATOMIC_ACQ_REL);
  return NULL;
}

// Registrations coming and going, periodic notifications and a subscription replaced
COR_TEST(manyAtOnce)
{
  pthread_t tid[3];

  ldPeriodicLoopRegisterMock = capture;
  init();
  ldCsrSubPeriodicLoopRegister(visitAll);
  LdSubCacheItem* itemP = sub("urn:S1", ",'entities':[{" B "}]", "", "");
  ldSubCacheItemPin(itemP);
  sub("urn:S2", ",'entities':[{" B "}]", "", "")->timeInterval = 1;
  for (long i = 0; i < 3; i++)
    pthread_create(&tid[i], NULL, registrar, (void*) i);

  for (uint64_t now = NOW; __atomic_load_n(&stopped, __ATOMIC_ACQUIRE) < 3; now += SECOND)
  {
    tickAt(now);
    ldSubCacheWrLock(subCacheP);
    ldSubCacheItemRemove(subCacheP, "urn:S3");
    sub("urn:S3", ",'entities':[{" B "}]", "", "");
    ldSubCacheUnlock(subCacheP);
    testRequestEnd();
    testRequest();
    testContext();
  }
  for (int i = 0; i < 3; i++)
    pthread_join(tid[i], NULL);
  COR_CHECK_INT(itemP->timesSent, 360);
  COR_CHECK_INT(itemP->timesFailed, 0);
  ldSubCacheItemUnpin(itemP);
  done();
}
#endif  // mocks
