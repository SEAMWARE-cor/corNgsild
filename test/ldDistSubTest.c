//
// FILE            ldDistSubTest.c
//
// AUTHOR          Ken Zangelin
//
// Copyright 2026 Seamware
// SPDX-License-Identifier: Apache-2.0
//
// ldDistSub.c - TS 104-175 § 10.5.2.4: the subordinate subscriptions at the registered Context Sources
//
#include "corNgsild/CorNgsild.h"                         // ldBrokerHttpEndpoint
#include "corNgsild/ldDistSub.h"                         // ldDistSubFanout
#include "corNgsild/ldRegCache.h"                        // ldRegCacheCreate
#include "corNgsild/ldSubCache.h"                        // ldSubCacheCreate

#include "testNgsild.C.h"                                // testInit, J, X, S, TestPeer
#include "mocks.h"                                       // callocMock



#define ANSWER(status) "HTTP/1.1 " status "\r\nConnection: close\r\nContent-Length: 0\r\n\r\n"
#define B              "'type':'Building'"
#define TOWER          "{'type':'Tower'}"
#define VALL           "{'entities':[{" B "}]}"
#define ACTIVE         ",'entities':[{" B "}]"

static LdSubCache* subCacheP;
static LdRegCache* regCacheP;
static TestPeer    peerV[4];
static int         peers    = 0;
static int         persists = 0;

static void persist(LdSubCacheItem* itemP, void* userData) { (void) itemP; COR_CHECK(userData == &persists); ++persists; }

static void init(void)
{
  testInit();
  testContext();
  testForwarding();
  ldDistributed        = true;
  ldBrokerHttpEndpoint = (char*) "http://broker.example";
  subCacheP            = ldSubCacheCreate();
  regCacheP            = ldRegCacheCreate();
}

static void done(void)
{
  for (int i = 0; i < peers; i++)
    testPeerStop(&peerV[i]);
  ldSubCacheRelease(subCacheP);
  ldRegCacheRelease(regCacheP);
  testRequestEnd();
}

static TestPeer* source(const char* answer)
{
  const char** answerV = (const char**) corAlloc(&corRest.kalloc, sizeof(char*));

  answerV[0] = answer;
  testPeerStart(&peerV[peers], answerV, 1);
  return &peerV[peers++];
}

static LdRegCacheItem* reg(const char* id, const char* endpoint, const char* information, const char* members)
{
  char json[2048];

  snprintf(json, sizeof(json), "{'id':'%s','type':'ContextSourceRegistration','endpoint':'%s','information':[%s]%s}", id, endpoint, information, members);
  return ldRegCacheItemAdd(regCacheP, X(json), &corRest.kalloc);
}

static LdSubCacheItem* sub(const char* id, const char* members, const char* notification)
{
  char json[4096];

  snprintf(json, sizeof(json), "{'id':'%s','type':'Subscription','jsonldContext':'" TEST_CONTEXT "'%s,'notification':{'endpoint':{'uri':'http://me.example/n','receiverInfo':[{'key':'Authorization','value':'x'}]"
           ",'notifierInfo':[{'key':'a','value':'b'}]}%s}}", id, members, notification);
  return ldSubCacheItemAdd(subCacheP, X(json), NULL, LdFormatUnset);
}

static int fanout(LdSubCacheItem* itemP) { return ldDistSubFanout(itemP, regCacheP, "me", persist, &persists); }

static bool asked(TestPeer* peerP, int ix, const char* line)
{
  if ((testPeerCount(peerP) > ix) && (strncmp(testPeerRequest(peerP, ix), line, strlen(line)) == 0))
    return true;

  printf("  not '%s' but '%.150s'\n", line, (testPeerCount(peerP) > ix) ? testPeerRequest(peerP, ix) : "nothing");
  return false;
}



COR_TEST(whatIsForwarded)
{
  init();
  TestPeer*       aP    = source(ANSWER("201 Created"));
  LdSubCacheItem* itemP = sub("urn:S1", ACTIVE ",'_jcResolved':'x','_other':1,'status':'active','createdAt':7,'modifiedAt':8,'description':'d'",
                              ",'attributes':['temperature'],'timesSent':7,'lastNotification':9,'status':'ok'");
  reg("urn:R1", aP->url, VALL, "");

  COR_CHECK_INT(fanout(itemP), 1);
  COR_CHECK_INT(persists, 1);
  COR_CHECK(asked(aP, 0, "POST /ngsi-ld/v1/subscriptions HTTP/1.1"));
  COR_CHECK_STR(testPeerHeader(aP, 0, "Content-Type"), "application/json");
  COR_CHECK(strstr(testPeerHeader(aP, 0, "Link"), TEST_CONTEXT) != NULL);
  COR_CHECK_STR(S(testPeerBody(aP, 0)), "{'id':'urn:S1:1','type':'Subscription','description':'d',"
                "'notification':{'endpoint':{'uri':'http://broker.example/ngsi-ld/ex/v1/notifications/urn:S1'},'attributes':['" EX "temperature']},'entities':[{'type':'" EX "Building'}]}");
  COR_CHECK_STR(S(ldDistSubSubordinatesFragment(itemP, &corRest.kalloc)), "{'_subordinates':[{'id':'urn:S1:1','regId':'urn:R1','runNo':1}],'_subordinateRunNo':1}");
  COR_CHECK(ldDistSubSubordinatesFragment(NULL, &corRest.kalloc) == NULL);
  done();
}



// A Context Source reads q with the @context of the request - names as a client writes them
COR_TEST(theQ)
{
  init();
  TestPeer*       aP    = source(ANSWER("201 Created"));
  LdSubCacheItem* itemP = sub("urn:S1", ACTIVE ",'q':'https://example^org/temperature>20;https://other^org/x==3','scopeQ':'/a'", "");
  reg("urn:R1", aP->url, VALL, "");
  COR_CHECK_INT(fanout(itemP), 1);
  COR_CHECK_STR(V(testPeerBody(aP, 0), "q"), "temperature>20;https://other%2Eorg/x==3");
  COR_CHECK_STR(V(testPeerBody(aP, 0), "scopeQ"), "/a");
  done();
}



// The Subscription reduced to what is matched by the registration, § 9.4.2
COR_TEST(whatOfIt)
{
  static const struct { const char* sub; const char* notification; const char* info; const char* members; const char* entities; } v[] =
  {
    { ACTIVE,                                      "", VALL,                                             "", "[{'type':'EXBuilding'}]" },
    { ACTIVE,                                      "", "{'entities':[" TOWER "]}",                       "", NULL },
    // The types of an expression
    { ",'entities':[{'type':'EXBuilding|EXRoom'}]", "", VALL,                                            "", "[{'type':'EXBuilding'}]" },
    { ",'entities':[{'type':'EXBuilding|EXRoom'}]", "", "{'entities':[{" B "},{'type':'Room'}," TOWER "]}", "", "[{'type':'EXBuilding'},{'type':'EXRoom'}]" },
    { ",'entities':[{'type':'EXTower|(EXBuilding;EXRoom)|(EXRoom;EXTower)'}]", "", "{'entities':[{'type':'Room'}]}", "", "[{'type':'(EXBuilding;EXRoom)|(EXRoom;EXTower)'}]" },
    { ",'entities':[{'type':'EXTower|(EXBuilding;EXRoom)|(EXRoom;EXTower)'}]", "", "{'entities':[" TOWER "]}",       "", "[{'type':'EXTower'}]" },
    { ",'entities':[{'type':'*'}]",                "", VALL,                                             "", NULL },     // local Entities only
    // Identifiers
    { ",'entities':[{" B ",'id':'urn:B1'}]",        "", "{'entities':[{" B ",'id':'urn:B1'}]}",           "", "[{'type':'EXBuilding','id':'urn:B1'}]" },
    { ",'entities':[{" B ",'id':'urn:B1'}]",        "", "{'entities':[{" B ",'id':'urn:B2'}]}",           "", NULL },
    { ",'entities':[{" B ",'id':'urn:B1'}]",        "", VALL,                                             "", "[{'type':'EXBuilding','id':'urn:B1'}]" },
    { ",'entities':[{" B ",'id':'urn:B1'}]",        "", "{'entities':[{" B ",'idPattern':'^urn:B'}]}",    "", "[{'type':'EXBuilding','id':'urn:B1'}]" },
    { ",'entities':[{" B ",'id':'urn:B1'}]",        "", "{'entities':[{" B ",'idPattern':'^urn:C'}]}",    "", NULL },
    { ",'entities':[{" B ",'idPattern':'^urn:B'}]", "", "{'entities':[{" B ",'id':'urn:B2'}]}",           "", "[{'type':'EXBuilding','id':'urn:B2'}]" },
    { ",'entities':[{" B ",'idPattern':'^urn:B'}]", "", "{'entities':[{" B ",'id':'urn:C2'}]}",           "", NULL },
    { ",'entities':[{" B ",'idPattern':'^urn:B'}]", "", VALL,                                             "", "[{'type':'EXBuilding','idPattern':'^urn:B'}]" },
    { ",'entities':[{" B ",'idPattern':'^urn:B'}]", "", "{'entities':[{" B ",'idPattern':'^urn:C'}]}",    "", "[{'type':'EXBuilding','idPattern':'^urn:B'}]" },
    { ACTIVE,                                      "", "{'entities':[{" B ",'id':'urn:C2'},{" B ",'idPattern':'^urn:C'}]}", "", "[{'type':'EXBuilding','id':'urn:C2'},{'type':'EXBuilding','idPattern':'^urn:C'}]" },
    // Attributes
    { ACTIVE ",'watchedAttributes':['temperature']", "", "{'entities':[{" B "}],'attributeNames':['temperature','name']}", "", "[{'type':'EXBuilding'}]" },
    { ACTIVE ",'watchedAttributes':['temperature']", "", "{'entities':[{" B "}],'attributeNames':['humidity','name']}",    "", NULL },
    { ACTIVE, ",'attributes':['temperature']",         "{'entities':[{" B "}],'attributeNames':['humidity']}",           "", NULL },
    { ACTIVE, ",'attributes':['temperature']",         "{'entities':[{" B "}],'attributeNames':['temperature']}",        "", "[{'type':'EXBuilding'}]" },
    { ACTIVE,                                      "", "{'attributeNames':['temperature']}",             "", "[{'type':'EXBuilding'}]" },
    { ",'entities':[{" B ",'id':'urn:B1'},{" B ",'idPattern':'^urn:C'}]", "", "{'attributeNames':['temperature']}", "", "[{'type':'EXBuilding','id':'urn:B1'},{'type':'EXBuilding','idPattern':'^urn:C'}]" },
    { ACTIVE, "", "{'entities':[{" B "}],'attributeNames':['humidity']},{'entities':[{" B "}],'attributeNames':['name']}", "", "[{'type':'EXBuilding'}]" },
    // The registration's mode, operations and alias
    { ACTIVE,                                      "", VALL, ",'mode':'auxiliary'",                 NULL },
    { ACTIVE,                                      "", VALL, ",'mode':'redirect'",                  "[{'type':'EXBuilding'}]" },
    { ACTIVE,                                      "", VALL, ",'operations':['retrieveEntity']",    NULL },
    { ACTIVE,                                      "", VALL, ",'contextSourceAlias':'me'",          NULL },
    // The subscription's scope
    { ACTIVE ",'localOnly':true",                  "", VALL,                                             "", NULL },
    { ",'watchedAttributes':['temperature']",      "", VALL,                                             "", NULL }      // no entities[]
  };

  init();
  TestPeer* aP = source(ANSWER("201 Created"));
  for (int i = 0; i < (int) (sizeof(v) / sizeof(v[0])); i++)
  {
    char  subText[512];
    char  want[256] = "nothing";
    char* outV[]    = { subText, want };
    const char* inV[] = { v[i].sub, v[i].entities };

    for (int j = 0; j < 2; j++)                                          // EX: the names in full
    {
      char* o = outV[j];
      if (inV[j] == NULL) continue;
      for (const char* p = inV[j]; *p != 0; )
      {
        if ((p[0] == 'E') && (p[1] == 'X')) { strcpy(o, EX); o += sizeof(EX) - 1; p += 2; }
        else *o++ = *p++;
      }
      *o = 0;
    }

    char id[32];
    snprintf(id, sizeof(id), "urn:S%d", i);
    reg("urn:R1", aP->url, v[i].info, v[i].members);
    int n = testPeerCount(aP);
    int r = fanout(sub(id, subText, v[i].notification));
    COR_CHECK_INT(r, testPeerCount(aP) - n);
    const char* got = (r == 1) ? S(M(testPeerBody(aP, n), "entities")) : "nothing";
    if (strcmp(got, want) != 0)
      printf("  %d: subscription %s%s, registration %s%s\n", i, v[i].sub, v[i].notification, v[i].info, v[i].members);
    COR_CHECK_STR(got, want);
    ldRegCacheItemRemove(regCacheP, "urn:R1");
  }
  done();
}



// Ids with characters that a URL's path cannot carry
COR_TEST(oddIds)
{
  init();
  TestPeer*       aP    = source(ANSWER("201 Created"));
  LdSubCacheItem* itemP = sub("http://a.example/s?x#1", ACTIVE, "");
  reg("urn:R1", aP->url, VALL, "");
  COR_CHECK_INT(fanout(itemP), 1);
  COR_CHECK_STR(V(testPeerBody(aP, 0), "notification|endpoint|uri"), "http://broker.example/ngsi-ld/ex/v1/notifications/http:%2F%2Fa.example%2Fs%3Fx%231");
  ldDistSubCascadeDelete(itemP, regCacheP, "me");
  COR_CHECK(asked(aP, 1, "DELETE /ngsi-ld/v1/subscriptions/http:%2F%2Fa.example%2Fs%3Fx%231:1 HTTP/1.1"));
  done();
}



// Split entities (§ 10.5.2.4): no q, geoQ, scopeQ, attributes, pick, omit
COR_TEST(splitEntities)
{
  init();
  TestPeer*       aP    = source(ANSWER("201 Created"));
  LdSubCacheItem* itemP = sub("urn:S1", ACTIVE ",'splitEntities':true,'q':'https://example^org/temperature>20','geoQ':{'georel':'within','geometry':'Point','coordinates':[1,2]},'scopeQ':'/a'",
                              ",'attributes':['temperature'],'format':'simplified','sysAttrs':false,'showChanges':true");
  corTreeChildAdd(corTreeLookup(corTreeLookup(itemP->subTree, "notification"), "endpoint"), corTreeString(NULL, "accept", "application/geo+json"));
  reg("urn:R1", aP->url, VALL, ",'management':{'localOnly':true}");
  COR_CHECK_INT(fanout(itemP), 1);
  COR_CHECK_STR(S(testPeerBody(aP, 0)), "{'id':'urn:S1:1','type':'Subscription','splitEntities':true,'notification':{'endpoint':{'uri':'http://broker.example/ngsi-ld/ex/v1/notifications/urn:S1'},"
                "'format':'normalized','sysAttrs':true},'localOnly':true,'entities':[{'type':'" EX "Building'}]}");

  // A PATCH of what they do not carry: nothing sent
  COR_CHECK_INT(ldDistSubReconcile(itemP, X("{'q':'x>1','notification':{'attributes':['humidity'],'endpoint':{'uri':'http://x','accept':'application/json'}}}"), regCacheP, "me", persist, &persists), 0);
  COR_CHECK_INT(testPeerCount(aP), 1);
  ldDistSubReconcile(itemP, X("{'isActive':false,'notification':{'format':'keyValues','sysAttrs':false}}"), regCacheP, "me", persist, &persists);
  COR_CHECK_STR(S(testPeerBody(aP, 1)), "{'isActive':false,'notification':{'format':'normalized','sysAttrs':true}}");
  ldDistSubReconcile(itemP, X("{'throttling':5,'notification':7}"), regCacheP, "me", persist, &persists);
  COR_CHECK_STR(S(testPeerBody(aP, 2)), "{'throttling':5,'notification':7}");

  // Split no more: another subscription there
  int before = testPeerCount(aP);
  COR_CHECK_INT(ldDistSubReconcile(itemP, X("{'splitEntities':false}"), regCacheP, "me", persist, &persists), 2);
  COR_CHECK(asked(aP, before,     "DELETE /ngsi-ld/v1/subscriptions/urn:S1:1 "));
  COR_CHECK(asked(aP, before + 1, "POST /ngsi-ld/v1/subscriptions "));
  COR_CHECK_STR(itemP->subordinateP->remoteSubId, "urn:S1:2");
  done();
}



// § 10.5.3.4: the subscription updated
COR_TEST(updated)
{
  init();
  TestPeer*       aP    = source(ANSWER("201 Created"));
  TestPeer*       bP    = source(ANSWER("201 Created"));
  LdSubCacheItem* itemP = sub("urn:S1", ACTIVE, "");
  reg("urn:R1", aP->url, "{'entities':[{" B ",'id':'urn:B1'}]}", ",'management':{'localOnly':true}");
  reg("urn:R2", bP->url, "{'entities':[" TOWER "]}", "");
  COR_CHECK_INT(fanout(itemP), 1);

  // The callback stays where it is; the source stays on its own data; the entities stay within the registration
  itemP = sub("urn:S1", ",'q':'https://example^org/temperature>20'" ACTIVE, "");
  itemP->subordinateP     = subCacheP->itemList->subordinateP;
  itemP->subordinateRunNo = 1;
  subCacheP->itemList->subordinateP = NULL;
  CorNode* fragP = X("{'entities':[{" B "}],'q':'https://example^org/temperature>20','localOnly':false,'modifiedAt':7,'status':'active','@context':'x','jsonldContext':'y',"
                     "'notification':{'timesSent':5,'endpoint':{'uri':'http://new.example/','receiverInfo':[]}}}");
  COR_CHECK_INT(ldDistSubReconcile(itemP, fragP, regCacheP, "me", persist, &persists), 1);
  COR_CHECK(asked(aP, 1, "PATCH /ngsi-ld/v1/subscriptions/urn:S1:1 "));
  COR_CHECK_STR(S(testPeerBody(aP, 1)), "{'q':'temperature>20','entities':[{'type':'" EX "Building','id':'urn:B1'}]}");
  COR_CHECK_INT(testPeerCount(bP), 0);
  COR_CHECK_INT(persists, 1);

  // Other entities: gone from the one, new at the other
  LdSubSubordinate* subordinateP = itemP->subordinateP;
  itemP->subordinateP = NULL;
  itemP = sub("urn:S1", ",'entities':[" TOWER "]", "");
  itemP->subordinateP     = subordinateP;
  itemP->subordinateRunNo = 1;
  COR_CHECK_INT(ldDistSubReconcile(itemP, X("{'entities':[" TOWER "]}"), regCacheP, "me", persist, &persists), 2);
  COR_CHECK(asked(aP, 2, "DELETE /ngsi-ld/v1/subscriptions/urn:S1:1 "));
  COR_CHECK(asked(bP, 0, "POST /ngsi-ld/v1/subscriptions "));
  COR_CHECK_STR(S(ldDistSubSubordinatesFragment(itemP, &corRest.kalloc)), "{'_subordinates':[{'id':'urn:S1:2','regId':'urn:R2','runNo':2}],'_subordinateRunNo':2}");
  COR_CHECK_INT(persists, 2);

  // The registration gone meanwhile
  ldRegCacheItemRemove(regCacheP, "urn:R2");
  COR_CHECK_INT(ldDistSubReconcile(itemP, X("{'isActive':false}"), regCacheP, "me", persist, &persists), 1);
  COR_CHECK(itemP->subordinateP == NULL);

  // Local only from now on
  reg("urn:R2", bP->url, "{'entities':[" TOWER "]}", "");
  COR_CHECK_INT(ldDistSubReconcile(itemP, X("{'isActive':false}"), regCacheP, "me", persist, &persists), 1);
  itemP->localOnly = true;
  int before = testPeerCount(bP);
  COR_CHECK_INT(ldDistSubReconcile(itemP, X("{'localOnly':true}"), regCacheP, "me", persist, &persists), 1);
  COR_CHECK(asked(bP, before, "DELETE "));
  COR_CHECK_INT(testPeerCount(bP), before + 1);
  done();
}



// Update and delete only where the source says it can (§ 10.5.2.4)
COR_TEST(theOperations)
{
  init();
  TestPeer*       aP    = source(ANSWER("201 Created"));
  LdSubCacheItem* itemP = sub("urn:S1", ACTIVE, "");
  LdRegCacheItem* regP  = reg("urn:R1", aP->url, VALL, ",'operations':['createSubscription']");
  COR_CHECK_INT(fanout(itemP), 1);
  COR_CHECK_INT(ldDistSubReconcile(itemP, X("{'isActive':false}"), regCacheP, "me", NULL, NULL), 0);
  COR_CHECK_INT(ldDistSubCascadeDelete(itemP, regCacheP, "me"), 0);

  // Its entities change
  LdRegCacheItem* newP = reg("urn:R1", aP->url, "{'entities':[{" B ",'id':'urn:B1'}]}", ",'operations':['createSubscription']");
  COR_CHECK_INT(ldDistSubOnRegUpdate(subCacheP, regP, newP, "me", NULL, NULL), 0);
  COR_CHECK_INT(ldDistSubOnRegDelete(subCacheP, newP, "me", persist, &persists), 1);
  COR_CHECK_INT(testPeerCount(aP), 1);
  COR_CHECK(itemP->subordinateP == NULL);
  done();
}



COR_TEST(theSourceRefuses)
{
  init();
  TestPeer*       aP    = source(ANSWER("400 Bad Request"));
  LdSubCacheItem* itemP = sub("urn:S1", ACTIVE, "");
  LdRegCacheItem* regP  = reg("urn:R1", aP->url, VALL, "");
  COR_CHECK_INT(fanout(itemP), 0);
  COR_CHECK(itemP->subordinateP == NULL);
  COR_CHECK_INT(persists, 0);

  // One it had
  LdSubSubordinate* subordinateP = (LdSubSubordinate*) calloc(1, sizeof(LdSubSubordinate));
  subordinateP->remoteSubId = strdup("urn:S1:7");
  subordinateP->regId       = strdup("urn:R1");
  itemP->subordinateP       = subordinateP;
  COR_CHECK_INT(ldDistSubReconcile(itemP, X("{'isActive':false}"), regCacheP, "me", persist, &persists), 0);
  COR_CHECK(itemP->subordinateP == subordinateP);
  LdRegCacheItem* newP = reg("urn:R1", aP->url, "{'entities':[{" B ",'id':'urn:B1'}]}", "");
  COR_CHECK_INT(ldDistSubOnRegUpdate(subCacheP, regP, newP, "me", persist, &persists), 0);
  COR_CHECK_INT(ldDistSubCascadeDelete(itemP, regCacheP, "me"), 0);
  COR_CHECK_INT(testPeerCount(aP), 4);

  // Its registration is gone, or it never got an id
  ldRegCacheItemRemove(regCacheP, "urn:R1");
  ldRegCacheItemRemove(regCacheP, "urn:R1");
  COR_CHECK_INT(ldDistSubCascadeDelete(itemP, regCacheP, "me"), 0);
  free(subordinateP->remoteSubId);
  subordinateP->remoteSubId = NULL;
  COR_CHECK_INT(ldDistSubCascadeDelete(itemP, regCacheP, "me"), 0);
  reg("urn:R1", aP->url, VALL, "");
  COR_CHECK_INT(ldDistSubReconcile(itemP, X("{'isActive':false}"), regCacheP, "me", persist, &persists), 0);
  COR_CHECK_STR(S(ldDistSubSubordinatesFragment(itemP, &corRest.kalloc)), "{'_subordinates':[{'regId':'urn:R1','runNo':0}],'_subordinateRunNo':1}");
  COR_CHECK_INT(testPeerCount(aP), 4);
  done();
}



// Registrations coming, changing and going
COR_TEST(theRegistrations)
{
  init();
  TestPeer*       aP     = source(ANSWER("201 Created"));
  TestPeer*       bP     = source(ANSWER("201 Created"));
  LdSubCacheItem* itemP  = sub("urn:S1", ACTIVE, "");
  LdSubCacheItem* towerP = sub("urn:S2", ",'entities':[" TOWER "]", "");
  LdSubCacheItem* localP = sub("urn:S3", ACTIVE ",'localOnly':true", "");
  sub("urn:S4", ",'watchedAttributes':['temperature']", "");
  LdRegCacheItem* oneP   = reg("urn:R1", aP->url, VALL, "");

  COR_CHECK_INT(ldDistSubOnRegCreate(subCacheP, oneP, "me", persist, &persists), 1);
  COR_CHECK_INT(ldDistSubOnRegCreate(subCacheP, oneP, "me", persist, &persists), 0);      // it has one
  COR_CHECK_INT(persists, 1);
  COR_CHECK_INT(testPeerCount(aP), 1);
  COR_CHECK((itemP->subordinateP != NULL) && (towerP->subordinateP == NULL) && (localP->subordinateP == NULL));

  // Narrower, in the same place
  LdRegCacheItem* twoP = reg("urn:R1", aP->url, "{'entities':[{" B ",'id':'urn:B1'}]}", "");
  COR_CHECK_INT(ldDistSubOnRegUpdate(subCacheP, oneP, twoP, "me", persist, &persists), 1);
  COR_CHECK(asked(aP, 1, "PATCH /ngsi-ld/v1/subscriptions/urn:S1:1 "));
  COR_CHECK_STR(S(testPeerBody(aP, 1)), "{'entities':[{'type':'" EX "Building','id':'urn:B1'}]}");
  COR_CHECK_INT(ldDistSubOnRegUpdate(subCacheP, twoP, twoP, "me", persist, &persists), 0);
  COR_CHECK_INT(persists, 1);

  // Another tenant there, then another place
  LdRegCacheItem* threeP = reg("urn:R1", aP->url, VALL, ",'tenant':'t1'");
  COR_CHECK_INT(ldDistSubOnRegUpdate(subCacheP, twoP, threeP, "me", persist, &persists), 2);
  COR_CHECK(asked(aP, 2, "DELETE /ngsi-ld/v1/subscriptions/urn:S1:1 "));
  COR_CHECK(asked(aP, 3, "POST /ngsi-ld/v1/subscriptions "));
  COR_CHECK(testPeerHeader(aP, 2, "NGSILD-Tenant") == NULL);
  COR_CHECK_STR(testPeerHeader(aP, 3, "NGSILD-Tenant"), "t1");
  LdRegCacheItem* fourP = reg("urn:R1", bP->url, VALL, ",'tenant':'t1'");
  COR_CHECK_INT(ldDistSubOnRegUpdate(subCacheP, threeP, fourP, "me", persist, &persists), 2);
  COR_CHECK(asked(aP, 4, "DELETE /ngsi-ld/v1/subscriptions/urn:S1:2 "));
  COR_CHECK(asked(bP, 0, "POST /ngsi-ld/v1/subscriptions "));

  // Of other entities: S1's goes and S2 gets one; then none
  LdRegCacheItem* fiveP = reg("urn:R1", bP->url, "{'entities':[" TOWER "]}", ",'tenant':'t1'");
  COR_CHECK_INT(ldDistSubOnRegUpdate(subCacheP, fourP, fiveP, "me", persist, &persists), 2);
  COR_CHECK((itemP->subordinateP == NULL) && (towerP->subordinateP != NULL));
  int before = testPeerCount(bP);
  COR_CHECK_INT(ldDistSubOnRegDelete(subCacheP, fiveP, "me", persist, &persists), 1);
  COR_CHECK(asked(bP, before, "DELETE /ngsi-ld/v1/subscriptions/urn:S2:1 "));
  COR_CHECK(towerP->subordinateP == NULL);
  COR_CHECK_INT(ldDistSubOnRegDelete(subCacheP, fiveP, "me", persist, &persists), 0);
  done();
}



// Several subordinates of one subscription
COR_TEST(manySubordinates)
{
  init();
  TestPeer*       aP    = source(ANSWER("201 Created"));
  LdSubCacheItem* itemP = sub("urn:S1", ACTIVE, "");
  LdRegCacheItem* regV[4];
  for (int i = 0; i < 4; i++)
  {
    char id[32];
    snprintf(id, sizeof(id), "urn:R%d", i);
    regV[i] = reg(id, aP->url, VALL, "");
  }
  COR_CHECK_INT(fanout(itemP), 4);
  COR_CHECK_INT(ldDistSubOnRegDelete(subCacheP, regV[2], "me", NULL, NULL), 1);
  COR_CHECK_INT(ldDistSubOnRegUpdate(subCacheP, regV[3], regV[3], "me", NULL, NULL), 0);
  COR_CHECK_STR(S(M(ldDistSubSubordinatesFragment(itemP, &corRest.kalloc), "_subordinates")),
                "[{'id':'urn:S1:1','regId':'urn:R0','runNo':1},{'id':'urn:S1:2','regId':'urn:R1','runNo':2},{'id':'urn:S1:4','regId':'urn:R3','runNo':4}]");
  COR_CHECK_INT(ldDistSubCascadeDelete(itemP, regCacheP, "me"), 3);
  done();
}



// Not asked for, or nobody to call back
COR_TEST(notDistributed)
{
  init();
  TestPeer*       aP    = source(ANSWER("201 Created"));
  LdSubCacheItem* itemP = sub("urn:S1", ACTIVE, "");
  LdRegCacheItem* regP  = reg("urn:R1", aP->url, VALL, "");
  LdRegCacheItem* noEpP = ldRegCacheItemAdd(regCacheP, X("{'id':'urn:R2','information':[" VALL "]}"), &corRest.kalloc);
  CorNode*        fragP = X("{'isActive':false}");

  ldDistributed = false;
  COR_CHECK_INT(fanout(itemP), 0);
  COR_CHECK_INT(ldDistSubReconcile(itemP, fragP, regCacheP, "me", NULL, NULL), 0);
  COR_CHECK_INT(ldDistSubCascadeDelete(itemP, regCacheP, "me"), 0);
  COR_CHECK_INT(ldDistSubOnRegCreate(subCacheP, regP, "me", NULL, NULL), 0);
  COR_CHECK_INT(ldDistSubOnRegUpdate(subCacheP, regP, regP, "me", NULL, NULL), 0);
  ldDistributed        = true;
  ldBrokerHttpEndpoint = NULL;
  COR_CHECK_INT(fanout(itemP), 0);
  COR_CHECK_INT(ldDistSubReconcile(itemP, fragP, regCacheP, "me", NULL, NULL), 0);
  COR_CHECK_INT(ldDistSubOnRegCreate(subCacheP, regP, "me", NULL, NULL), 0);
  ldBrokerHttpEndpoint = (char*) "http://broker.example";
  COR_CHECK_INT(ldDistSubCascadeDelete(itemP, regCacheP, "me"), 0);
  COR_CHECK_INT(ldDistSubOnRegCreate(subCacheP, noEpP, "me", NULL, NULL), 0);
  COR_CHECK_INT(ldDistSubOnRegUpdate(subCacheP, noEpP, noEpP, "me", NULL, NULL), 0);
  COR_CHECK_INT(ldDistSubFanout(NULL, regCacheP, "me", NULL, NULL), 0);
  COR_CHECK_INT(ldDistSubReconcile(NULL, fragP, regCacheP, "me", NULL, NULL), 0);
  COR_CHECK_INT(ldDistSubCascadeDelete(NULL, regCacheP, "me"), 0);
  COR_CHECK_INT(ldDistSubOnRegCreate(NULL, regP, "me", NULL, NULL), 0);
  COR_CHECK_INT(ldDistSubOnRegDelete(NULL, regP, "me", NULL, NULL), 0);
  COR_CHECK_INT(ldDistSubOnRegUpdate(NULL, regP, regP, "me", NULL, NULL), 0);
  COR_CHECK_INT(testPeerCount(aP), 0);
  done();
}



#if defined(__linux__)    // mocks
static void* noCalloc(size_t n, size_t size) { return (size == sizeof(LdSubSubordinate)) ? NULL : __real_calloc(n, size); }

COR_TEST(noMemory)
{
  init();
  TestPeer*       aP    = source(ANSWER("201 Created"));
  LdSubCacheItem* itemP = sub("urn:S1", ACTIVE, "");
  reg("urn:R1", aP->url, VALL, "");
  callocMock = noCalloc;
  fanout(itemP);
  callocMock = NULL;
  COR_CHECK(itemP->subordinateP == NULL);
  done();
}
#endif  // mocks
