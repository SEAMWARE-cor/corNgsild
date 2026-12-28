//
// FILE            ldSubscriptionNotifyTest.c
//
// AUTHOR          Ken Zangelin
//
// Copyright 2026 Seamware
// SPDX-License-Identifier: Apache-2.0
//
// ldSubscriptionNotify.c, ldNotifyDefer.c
//
#include "corRest/corRestClientAsync.h"                  // corRestClientAsyncInit

#include "corNgsild/ldCheckDateTime.h"                   // ldIsoToNanoseconds
#include "corNgsild/ldLinkedEntitiesHook.h"              // ldLinkedEntitiesHookSet
#include "corNgsild/ldNotifyDefer.h"                     // ldNotifyDefer
#include "corNgsild/ldNotifyTransport.h"                 // ldNotifyTransportSet
#include "corNgsild/ldNotifyV2.h"                        // ldNotifyV2Hook
#include "corNgsild/ldSubCache.h"                        // ldSubCacheItemAdd
#include "corNgsild/ldSubscriptionNotify.h"              // ldSubscriptionNotifyBatch

#include "testNgsild.C.h"                                // testInit, X, TestPeer
#include "mocks.h"                                       // reallocMock



#define T0     1700000000000000000ULL
#define TIMES  "'createdAt':1700000000000000000,'modifiedAt':1700000001000000000"
#define MOD    "{'type':'Property','value':1," TIMES "}"

static LdSubCache* cacheP;
static TestPeer    peerV[3];                    // a peer that is started again is another one
static int         peerIx = 0;
#define peer       peerV[peerIx]

static void init(void)
{
  static const char* answerV[] = { ANSWER_200 };

  testInit();
  testContext();
  testPeerStart(&peer, answerV, 1);
  cacheP = ldSubCacheCreate();
}

static void done(void)
{
  ldSubCacheRelease(cacheP);
  testPeerStop(&peer);
  testRequestEnd();
}

// members: of the subscription, notification: of its notification, endpoint: of that one's endpoint
static LdSubCacheItem* sub(const char* id, const char* members, const char* notification, const char* endpoint)
{
  char json[4096];

  snprintf(json, sizeof(json), "{'id':'%s','type':'Subscription','jsonldContext':'" TEST_CONTEXT "'%s%s,'notification':{'endpoint':{'uri':'%s/notify'%s}%s}}", id,
           (strstr(members, "'entities'") != NULL) ? "" : ",'entities':[{'type':'Building'}]", members, peer.url, endpoint, notification);
  ldSubCacheItemRemove(cacheP, id);
  return ldSubCacheItemAdd(cacheP, X(json), NULL, LdFormatUnset);
}

// A change of an entity, as stored: names expanded. changes: "'attributeModified','temperature',{preValue}" as a JSON array, or NULL
static void change(LdNotifyOp op, const char* entity, const char* changes)
{
  LdMergeReport report = { .changes = (changes != NULL) ? J(changes) : NULL };

  if (op == LdNotifyEntityDelete)
    ldNotifyDeferDelete(cacheP, J(entity), T0 + 2000000000);
  else
    ldNotifyDefer(cacheP, J(entity), op, (changes != NULL) ? &report : NULL);
  ldNotifyDispatchPending();
}

#define T       "https://example.org/temperature"
#define H       "https://example.org/humidity"
#define ENTITY  "{'id':'urn:B1','type':'https://example.org/Building'," TIMES ",'scope':['/A/1'],'" T "':{'@none':{'type':'Property','value':21," TIMES "}}}"

static int seen = 0;

static bool sent(void)
{
  int  n  = testPeerCount(&peer);
  bool ok = (n == seen + 1);

  COR_CHECK((n == seen) || (n == seen + 1));
  seen = n;
  return ok;
}

static const char* data(void)
{
  return (sent() == true) ? S(M(testPeerBody(&peer, seen - 1), "data")) : "no notification";
}



// TS 104-175 § 5.2.6.5.2 notificationTrigger
COR_TEST(theTriggers)
{
  init();

  struct { const char* triggers; bool create; bool attrCreated; bool attrModified; bool attrDeleted; bool del; } v[] =
  {
    { "",                                                  true,  true,  true,  false, false },   // default: attributeCreated, attributeUpdated
    { ",'notificationTrigger':['entityCreated']",          true,  false, false, false, false },
    { ",'notificationTrigger':['entityUpdated']",          false, true,  true,  true,  false },   // = the three of attributes
    { ",'notificationTrigger':['entityDeleted']",          false, false, false, false, true  },
    { ",'notificationTrigger':['attributeCreated']",       true,  true,  false, false, false },
    { ",'notificationTrigger':['attributeUpdated']",      false, false, true,  false, false },
    { ",'notificationTrigger':['attributeDeleted']",       false, false, false, true,  true  }
  };

  for (int i = 0; i < (int) (sizeof(v) / sizeof(v[0])); i++)
  {
    sub("urn:S1", v[i].triggers, "", "");
    change(LdNotifyEntityCreate, ENTITY, NULL);
    COR_CHECK_INT(sent(), v[i].create);
    change(LdNotifyEntityUpdate, ENTITY, "[{'attr':'" T "','reason':'attributeCreated'}]");
    COR_CHECK_INT(sent(), v[i].attrCreated);
    change(LdNotifyEntityUpdate, ENTITY, "[{'attr':'" T "','reason':'attributeModified'}]");
    COR_CHECK_INT(sent(), v[i].attrModified);
    change(LdNotifyEntityUpdate, ENTITY, "[{'attr':'" H "','reason':'attributeDeleted'}]");
    COR_CHECK_INT(sent(), v[i].attrDeleted);
    change(LdNotifyEntityDelete, ENTITY, NULL);
    COR_CHECK_INT(sent(), v[i].del);
  }
  done();
}



// Which entities, and which of their changes
COR_TEST(whatMatches)
{
  init();

#define MODIFIED "[{'attr':'" T "','reason':'attributeModified','preValue':{'@none':{'type':'Property','value':20}}}]"
#define TWO      "{'id':'urn:B2','type':['https://example.org/Building','https://example.org/Tower'],'" T "':{'@none':{'type':'Property','value':21},'urn:ds:1':{'type':'Property','value':5,'modifiedAt':17}}}"
  struct { const char* members; const char* entity; bool match; } v[] =
  {
    { ",'entities':[{'type':'Building'}]",                              ENTITY, true  },
    { ",'entities':[]",                                                 ENTITY, true  },
    { ",'entities':[{'type':'Tower'}]",                                 ENTITY, false },
    { ",'entities':[{'type':'Tower'}]",                                 TWO,    true  },
    { ",'entities':[{'type':'Tower'},{'type':'Building'}]",             ENTITY, true  },
    { ",'entities':[{'type':'Building','id':'urn:B1'}]",                ENTITY, true  },
    { ",'entities':[{'type':'Building','id':'urn:B2'}]",                ENTITY, false },
    { ",'entities':[{'type':'Building','idPattern':'B1$'}]",            ENTITY, true  },
    { ",'entities':[{'type':'Building','idPattern':'B2$'}]",            ENTITY, false },
    { ",'entities':[{'type':'https://example.org/Building;https://example.org/Tower'}]", TWO,    true  },
    { ",'entities':[{'type':'https://example.org/Building;https://example.org/Tower'}]", ENTITY, false },
    { ",'entities':[{'x-ngsiv2-typePattern':'^Build'}]",                ENTITY, true  },
    { ",'entities':[{'x-ngsiv2-typePattern':'^Tow'}]",                  ENTITY, false },
    { ",'entities':[{'x-ngsiv2-typePattern':'^Tow'}]",                  TWO,    true  },
    { ",'watchedAttributes':['temperature']",                           ENTITY, true  },
    { ",'watchedAttributes':['humidity']",                              ENTITY, false },
    { ",'watchedAttributes':['humidity','temperature']",                ENTITY, true  },
    { ",'watchedAttributes':['temperature@urn:ds:1']",                  TWO,    true  },
    { ",'watchedAttributes':['temperature@urn:ds:2']",                  TWO,    false },
    { ",'q':'https://example%2Eorg/temperature>20'",              ENTITY, true  },
    { ",'q':'https://example%2Eorg/temperature>30'",              ENTITY, false },
    { ",'scopeQ':'/A/#'",                                               ENTITY, true  },
    { ",'scopeQ':'/B'",                                                 ENTITY, false },
    { ",'status':'paused'",                                             ENTITY, false },
    { ",'expiresAt':'2023-11-14T22:13:19Z'",                            ENTITY, false }
  };
  for (int i = 0; i < (int) (sizeof(v) / sizeof(v[0])); i++)
  {
    LdMergeReport   report = { .changes = J(MODIFIED) };
    LdSubCacheItem* itemP  = sub("urn:S1", v[i].members, "", "");

    change(LdNotifyEntityUpdate, v[i].entity, MODIFIED);
    if (sent() != v[i].match)
    {
      COR_CHECK_STR("", v[i].members);
      COR_CHECK_INT(!v[i].match, v[i].match);
    }

    // Asked before the change is made: never "no" for one that notifies
    CorNode* entityP = J(v[i].entity);
    if (v[i].match == true)
      COR_CHECK(ldSubscriptionUpdateMayMatch(cacheP, corTreeLookup(entityP, "id")->value.s, corTreeLookup(entityP, "type"), &report) == true);
    COR_CHECK_INT(itemP->timesSent, v[i].match);
  }

  COR_CHECK(ldSubscriptionUpdateMayMatch(NULL, "urn:B1", NULL, NULL) == false);
  sub("urn:S1", ",'status':'paused'", "", "");
  LdMergeReport report = { .changes = J(MODIFIED) };
  COR_CHECK(ldSubscriptionUpdateMayMatch(cacheP, "urn:B1", J("'https://example.org/Building'"), &report) == false);

  // Expired, and seen so
  LdSubCacheItem* itemP = sub("urn:S1", ",'expiresAt':'2023-11-14T22:13:19Z'", "", "");
  change(LdNotifyEntityCreate, ENTITY, NULL);
  COR_CHECK_INT(itemP->status, LdSubStatusExpired);

  // The entity created or deleted: the watched attributes are those it has
  sub("urn:S1", ",'watchedAttributes':['temperature@urn:ds:1'],'notificationTrigger':['entityCreated','entityDeleted']", "", "");
  change(LdNotifyEntityCreate, ENTITY, NULL);
  COR_CHECK(sent() == false);
  change(LdNotifyEntityCreate, TWO, NULL);
  COR_CHECK(sent() == true);
  sub("urn:S1", ",'watchedAttributes':['humidity'],'notificationTrigger':['entityCreated','entityDeleted']", "", "");
  change(LdNotifyEntityDelete, ENTITY, NULL);
  COR_CHECK(sent() == false);
  done();
}



static bool geoAnswer = false;

static bool geo(CorNode* entityP, LdGeoRel* relP, const char* geometry, const char* coordinates, const char* geoproperty)
{
  (void) entityP;
  (void) relP;
  COR_CHECK_STR(geometry, "Point");
  COR_CHECK_STR(coordinates, "[1,2]");
  COR_CHECK_STR(geoproperty, "location");
  return geoAnswer;
}

COR_TEST(theGeoQuery)
{
  init();
  cacheP->geoMatchFunc = geo;
  LdSubCacheItem* itemP = sub("urn:S1", ",'geoQ':{'georel':'near;maxDistance==5','geometry':'Point','coordinates':'[1,2]'}", "", "");

  change(LdNotifyEntityCreate, ENTITY, NULL);
  COR_CHECK(sent() == false);
  CorNode* entityP = J(ENTITY);
  COR_CHECK_INT(ldSubscriptionNotifyAssembled(cacheP, itemP, &entityP, 1), 0);
  geoAnswer = true;
  change(LdNotifyEntityCreate, ENTITY, NULL);
  COR_CHECK(sent() == true);
  done();
}



// x-ngsiv2-notifyOn: which updates are changes
COR_TEST(theKindOfUpdate)
{
  init();

#define PRE(inst)  "[{'attr':'" T "','reason':'attributeModified','preValue':{" inst "}}]"
  struct { const char* changes; bool change; bool valueChange; } v[] =
  {
    { PRE("'@none':{'type':'Property','value':21," TIMES "}"),                                   false, false },
    { PRE("'@none':{'type':'Property','value':21,'createdAt':1,'modifiedAt':1}"),                false, false },
    { PRE("'@none':{'type':'Property','value':21,'unitCode':'CEL'}"),                            true,  false },
    { PRE("'@none':{'type':'Relationship','value':21}"),                                         true,  false },
    { PRE("'@none':{'type':'Property','value':20}"),                                             true,  true  },
    { PRE("'@none':{'type':'Property','value':21},'urn:ds:1':{'type':'Property','value':21}"),   true,  true  },
    { PRE("'urn:ds:1':{'type':'Property','value':21}"),                                          true,  true  },
    { "[{'attr':'" T "','reason':'attributeCreated'}]",                                          true,  true  },
    { "[{'attr':'" T "','reason':'attributeModified'}]",                                         true,  true  },
    { "[{'reason':'attributeCreated'}]",                                                         true,  true  },
    { "[]",                                                                                      false, false }
  };

  for (int i = 0; i < (int) (sizeof(v) / sizeof(v[0])); i++)
  {
    sub("urn:S1", ",'x-ngsiv2-notifyOn':'change','notificationTrigger':['entityUpdated']", "", "");
    change(LdNotifyEntityUpdate, ENTITY, v[i].changes);
    COR_CHECK_INT(sent(), v[i].change);
    sub("urn:S1", ",'x-ngsiv2-notifyOn':'valueChange','notificationTrigger':['entityUpdated']", "", "");
    change(LdNotifyEntityUpdate, ENTITY, v[i].changes);
    COR_CHECK_INT(sent(), v[i].valueChange);

    // The deployment's own switch: none without a new value
    sub("urn:S1", ",'notificationTrigger':['entityUpdated']", "", "");
    ldNotifyValueChangeOnly = true;
    change(LdNotifyEntityUpdate, ENTITY, v[i].changes);
    ldNotifyValueChangeOnly = false;
    COR_CHECK_INT(sent(), v[i].valueChange);
  }

  // Every type of value
  struct { const char* a; const char* b; bool equal; } w[] =
  {
    { "'a'", "'a'", true }, { "'a'", "'b'", false }, { "1", "2", false }, { "1.5", "1.5", true }, { "1.5", "2.5", false }, { "true", "true", true },
    { "true", "false", false }, { "null", "null", true }, { "1", "'1'", false }, { "[1,2]", "[1,2]", true }, { "[1,2]", "[1]", false }, { "[1,2]", "[2,1]", false },
    { "{'a':1,'b':2}", "{'b':2,'a':1}", true }, { "{'a':1}", "{'a':2}", false }, { "{'a':1}", "{'b':1}", false }, { "{'a':1}", "{'a':1,'b':1}", false }
  };
  for (int i = 0; i < (int) (sizeof(w) / sizeof(w[0])); i++)
  {
    char entity[256];
    char pre[256];

    snprintf(entity, sizeof(entity), "{'p':{'@none':{'type':'Property','value':%s}}}", w[i].a);
    snprintf(pre, sizeof(pre), "{'attr':'p','reason':'attributeModified','preValue':{'@none':{'type':'Property','value':%s}}}", w[i].b);
    COR_CHECK_INT(ldNotifyChangeLevel(J(entity), J(pre)), w[i].equal ? LdNotifyOnUpdate : LdNotifyOnValueChange);
    snprintf(entity, sizeof(entity), "{'p':{'@none':{'type':'Property','value':1,'u':%s}}}", w[i].a);
    snprintf(pre, sizeof(pre), "{'attr':'p','reason':'attributeModified','preValue':{'@none':{'type':'Property','value':1,'u':%s}}}", w[i].b);
    COR_CHECK_INT(ldNotifyChangeLevel(J(entity), J(pre)), w[i].equal ? LdNotifyOnUpdate : LdNotifyOnChange);
  }

  // Only what is watched counts
  sub("urn:S1", ",'x-ngsiv2-notifyOn':'change','watchedAttributes':['humidity','temperature']", "", "");
  change(LdNotifyEntityUpdate, ENTITY, "[{'reason':'attributeCreated'},{'attr':'" T "','reason':'attributeModified','preValue':{'@none':{'type':'Property','value':21}}},{'attr':'x','reason':'attributeCreated'}]");
  COR_CHECK(sent() == false);
  change(LdNotifyEntityUpdate, ENTITY, "[{'attr':'" T "','reason':'attributeCreated'}]");
  COR_CHECK(sent() == true);
  corNgsild.forcedUpdate = true;
  change(LdNotifyEntityUpdate, ENTITY, PRE("'@none':{'type':'Property','value':21," TIMES "}"));
  COR_CHECK(sent() == true);
  corNgsild.forcedUpdate = false;
  done();
}



// § 10.5.7, § 5.2.6.7.3: what is in data[]
#define ALL  "{'id':'urn:B1','type':'https://example.org/Building'," TIMES ","                                                \
             "'" T "':{'@none':{'type':'Property','value':21," TIMES "},'urn:ds:1':{'type':'Property','value':5," TIMES "}}," \
             "'https://example.org/name':{'@none':{'type':'LanguageProperty','value':{'en':'Tower','sv':'Torn'}," TIMES "}}," \
             "'https://example.org/partOf':{'@none':{'type':'Relationship','value':'urn:C1'," TIMES "}},"                     \
             "'location':{'@none':{'type':'GeoProperty','value':{'type':'Point','coordinates':[1,2]}," TIMES "}}}"
#define ISO  "'createdAt':'2023-11-14T22:13:20Z','modifiedAt':'2023-11-14T22:13:21Z'"

COR_TEST(theData)
{
  init();

  struct { const char* members; const char* notification; const char* data; } v[] =
  {
    { "", ",'attributes':['temperature']",
      "[{'id':'urn:B1','type':'Building','temperature':[{'type':'Property','value':21},{'type':'Property','value':5,'datasetId':'urn:ds:1'}]}]" },
    { ",'datasetId':['@none']", ",'attributes':['temperature','partOf']",
      "[{'id':'urn:B1','type':'Building','temperature':{'type':'Property','value':21},'partOf':{'type':'Relationship','object':'urn:C1'}}]" },
    { ",'datasetId':['urn:ds:1']", "",
      "[{'id':'urn:B1','type':'Building','temperature':{'type':'Property','value':5,'datasetId':'urn:ds:1'}}]" },
    { "", ",'attributes':['partOf'],'sysAttrs':true",
      "[{'id':'urn:B1','type':'Building'," ISO ",'partOf':{'type':'Relationship','object':'urn:C1'," ISO "}}]" },
    { "", ",'attributes':['partOf','name'],'format':'concise'",
      "[{'id':'urn:B1','type':'Building','name':{'languageMap':{'en':'Tower','sv':'Torn'}},'partOf':{'object':'urn:C1'}}]" },
    { "", ",'attributes':['partOf','name'],'format':'keyValues'",
      "[{'id':'urn:B1','type':'Building','name':{'languageMap':{'en':'Tower','sv':'Torn'}},'partOf':'urn:C1'}]" },
    { ",'lang':'sv'", ",'attributes':['name']",
      "[{'id':'urn:B1','type':'Building','name':{'type':'Property','value':'Torn','lang':'sv'}}]" },
    { "", ",'pick':['type','partOf']",
      "[{'type':'Building','partOf':{'type':'Relationship','object':'urn:C1'}}]" },
    { "", ",'omit':['temperature','location','name','id']",
      "[{'type':'Building','partOf':{'type':'Relationship','object':'urn:C1'}}]" }
  };
  for (int i = 0; i < (int) (sizeof(v) / sizeof(v[0])); i++)
  {
    sub("urn:S1", v[i].members, v[i].notification, "");
    change(LdNotifyEntityCreate, ALL, NULL);
    COR_CHECK_STR(data(), v[i].data);
  }

  // The Notification around it (§ 5.2.6.9.1)
  CorNode* bodyP = testPeerBody(&peer, 0);
  COR_CHECK(strncmp(V(bodyP, "id"), "urn:ngsi-ld:Notification:", 25) == 0);
  COR_CHECK_STR(V(bodyP, "type"), "Notification");
  COR_CHECK_STR(V(bodyP, "subscriptionId"), "urn:S1");
  COR_CHECK(ldIsoToNanoseconds(V(bodyP, "notifiedAt")) > T0);

  // Many entities of one request: one notification
  sub("urn:S1", "", ",'pick':['id']", "");
  sub("urn:S2", ",'entities':[{'type':'Building','id':'urn:B2'}]", ",'pick':['id']", "");
  ldNotifyDefer(cacheP, J(ENTITY), LdNotifyEntityCreate, NULL);
  ldNotifyDefer(cacheP, J("{'type':'https://example.org/Room'}"), LdNotifyEntityCreate, NULL);
  ldNotifyDefer(cacheP, J(TWO), LdNotifyEntityCreate, NULL);
  ldNotifyDispatchPending();
  COR_CHECK_INT(testPeerCount(&peer), seen + 2);
  COR_CHECK_STR(S(M(testPeerBody(&peer, seen), "data")), "[{'id':'urn:B1'},{'id':'urn:B2'}]");
  COR_CHECK_STR(S(M(testPeerBody(&peer, seen + 1), "data")), "[{'id':'urn:B2'}]");
  done();
}



// § 10.5.7: what was deleted
COR_TEST(theDeletions)
{
  init();

#define DEL "'deletedAt':'2023-11-14T22:13:22Z'"
  struct { const char* members; const char* notification; const char* data; } v[] =
  {
    { ",'notificationTrigger':['entityDeleted']", "",
      "[{'id':'urn:B1','type':'Building'," DEL "}]" },
    { ",'notificationTrigger':['entityDeleted']", ",'sysAttrs':true",
      "[{'id':'urn:B1','type':'Building'," DEL "," ISO "}]" },
    { ",'notificationTrigger':['attributeDeleted'],'watchedAttributes':['name','partOf']", "",
      "[{'id':'urn:B1','type':'Building'," DEL ",'name':{'type':'LanguageProperty','languageMap':{'@none':'urn:ngsi-ld:null'}},'partOf':{'type':'Relationship','object':'urn:ngsi-ld:null'}}]" },
    { ",'notificationTrigger':['entityDeleted'],'watchedAttributes':['temperature','name']", ",'showChanges':true",
      "[{'id':'urn:B1','type':'Building'," DEL ",'temperature':[{'type':'Property','value':'urn:ngsi-ld:null','previousValue':21},"
      "{'type':'Property','value':'urn:ngsi-ld:null','datasetId':'urn:ds:1','previousValue':5}],"
      "'name':{'type':'LanguageProperty','languageMap':{'@none':'urn:ngsi-ld:null'},'previousLanguageMap':{'en':'Tower','sv':'Torn'}}}]" },
    { ",'notificationTrigger':['entityDeleted'],'watchedAttributes':['partOf']", ",'showChanges':true,'sysAttrs':true",
      "[{'id':'urn:B1','type':'Building'," DEL "," ISO ",'partOf':{'type':'Relationship','object':'urn:ngsi-ld:null'," ISO "," DEL ",'previousObject':'urn:C1'}}]" }
  };
  for (int i = 0; i < (int) (sizeof(v) / sizeof(v[0])); i++)
  {
    sub("urn:S1", v[i].members, v[i].notification, "");
    change(LdNotifyEntityDelete, ALL, NULL);
    COR_CHECK_STR(data(), v[i].data);
  }

  // Attributes, or instances of them
  struct { const char* notification; const char* changes; const char* data; } w[] =
  {
    { "", "[{'attr':'" H "','reason':'attributeDeleted'}]",
      "[{'id':'urn:B1','type':'Building','temperature':{'type':'Property','value':21},'humidity':{'type':'Property','value':'urn:ngsi-ld:null'}}]" },
    { ",'sysAttrs':true", "[{'attr':'" H "','reason':'attributeDeleted','preValue':{'@none':" MOD "}}]",
      "[{'id':'urn:B1','type':'Building'," ISO ",'temperature':{'type':'Property','value':21," ISO "},'humidity':{'type':'Property','value':'urn:ngsi-ld:null','deletedAt':'2023-11-14T22:13:21Z'," ISO "}}]" },
    { ",'showChanges':true", "[{'attr':'https://example.org/name','reason':'attributeDeleted','preValue':{'@none':{'type':'LanguageProperty','value':{'en':'x'}}}}]",
      "[{'id':'urn:B1','type':'Building','temperature':{'type':'Property','value':21},'name':{'type':'LanguageProperty','languageMap':{'@none':'urn:ngsi-ld:null'},'previousLanguageMap':{'en':'x'}}}]" },
    { ",'showChanges':true", "[{'attr':'https://example.org/partOf','reason':'attributeDeleted','preValue':{'@none':{'type':'Relationship','value':'urn:C1'}}}]",
      "[{'id':'urn:B1','type':'Building','temperature':{'type':'Property','value':21},'partOf':{'type':'Relationship','object':'urn:ngsi-ld:null','previousObject':'urn:C1'}}]" },
    { ",'showChanges':true", "[{'attr':'" T "','reason':'attributeDeleted','datasetIds':['urn:ds:7'],'preValue':{'@none':" MOD ",'urn:ds:7':" MOD "}}]",
      "[{'id':'urn:B1','type':'Building','temperature':[{'type':'Property','value':21},{'type':'Property','value':'urn:ngsi-ld:null','datasetId':'urn:ds:7','previousValue':1}]}]" },
    { "", "[{'attr':'" T "','reason':'attributeDeleted'}]",                                      // said, and still there
      "[{'id':'urn:B1','type':'Building','temperature':{'type':'Property','value':21}}]" },
    { "", "[{'attr':'" H "','reason':'attributeDeleted','datasetIds':[]}]",
      "[{'id':'urn:B1','type':'Building','temperature':{'type':'Property','value':21},'humidity':{'type':'Property','value':'urn:ngsi-ld:null'}}]" },
    { ",'attributes':['humidity'],'sysAttrs':true", "[{'attr':'" H "','reason':'attributeDeleted','datasetIds':[7,'urn:ds:7'],'preValue':{'@none':" MOD ",'urn:ds:7':" MOD "}}]",
      "[{'id':'urn:B1','type':'Building'," ISO ",'humidity':{'type':'Property','value':'urn:ngsi-ld:null','deletedAt':'2023-11-14T22:13:21Z'," ISO ",'datasetId':'urn:ds:7'}}]" },
    { "", "[{'attr':'" H "','reason':'attributeDeleted','datasetIds':['urn:ds:7','urn:ds:8']}]",
      "[{'id':'urn:B1','type':'Building','temperature':{'type':'Property','value':21},'humidity':[{'type':'Property','value':'urn:ngsi-ld:null','datasetId':'urn:ds:7'},"
      "{'type':'Property','value':'urn:ngsi-ld:null','datasetId':'urn:ds:8'}]}]" }
  };
  for (int i = 0; i < (int) (sizeof(w) / sizeof(w[0])); i++)
  {
    sub("urn:S1", ",'notificationTrigger':['attributeDeleted']", w[i].notification, "");
    change(LdNotifyEntityUpdate, "{'id':'urn:B1','type':'https://example.org/Building'," TIMES ",'" T "':{'@none':{'type':'Property','value':21," TIMES "}}}", w[i].changes);
    COR_CHECK_STR(data(), w[i].data);
  }
  done();
}



// § 5.2.6.7.3 showChanges: the value before the change, by the kind of Attribute
COR_TEST(thePreviousValues)
{
  init();
  ldTemporalProperty = true;

#define GONE(attr)  "[{'id':'urn:B1','type':'Building'," DEL ",'temperature':{" attr "}}]"
  struct { const char* type; const char* now; const char* before; const char* out; const char* deleted; } v[] =
  {
    { "Property",          "2",               "1",               "'type':'Property','value':2,'previousValue':1",
      GONE("'type':'Property','value':'urn:ngsi-ld:null','previousValue':2") },
    { "Relationship",      "'urn:C2'",        "'urn:C1'",        "'type':'Relationship','object':'urn:C2','previousObject':'urn:C1'",
      GONE("'type':'Relationship','object':'urn:ngsi-ld:null','previousObject':'urn:C2'") },
    { "LanguageProperty",  "{'en':'b'}",      "{'en':'a'}",      "'type':'LanguageProperty','languageMap':{'en':'b'},'previousLanguageMap':{'en':'a'}",
      GONE("'type':'LanguageProperty','languageMap':{'@none':'urn:ngsi-ld:null'},'previousLanguageMap':{'en':'b'}") },
    { "VocabProperty",     "'" EX "Room'",    "'" EX "Tower'",   "'type':'VocabProperty','vocab':'Room','previousVocab':'Tower'",
      GONE("'type':'VocabProperty','vocab':'urn:ngsi-ld:null','previousVocab':'Room'") },
    { "JsonProperty",      "{'a':2}",         "{'a':1}",         "'type':'JsonProperty','json':{'a':2},'previousJson':{'a':1}",
      GONE("'type':'JsonProperty','json':'urn:ngsi-ld:null','previousJson':{'a':2}") },
    { "ListProperty",      "[1,2]",           "[1]",             "'type':'ListProperty','valueList':[1,2],'previousValueList':[1]",
      GONE("'type':'ListProperty','valueList':['urn:ngsi-ld:null'],'previousValueList':[1,2]") },
    { "ListRelationship",  "['urn:C1','urn:C2']", "['urn:C1']",
      "'type':'ListRelationship','objectList':[{'object':'urn:C1'},{'object':'urn:C2'}],'previousObjectList':[{'object':'urn:C1'}]",
      GONE("'type':'ListRelationship','objectList':['urn:ngsi-ld:null'],'previousObjectList':[{'object':'urn:C1'},{'object':'urn:C2'}]") },
    { "TemporalProperty",  "1700000000000000000", "1600000000000000000",
      "'type':'TemporalProperty','dateTimeValue':'2023-11-14T22:13:20Z','previousDateTimeValue':'2020-09-13T12:26:40Z'",
      GONE("'type':'TemporalProperty','dateTimeValue':'urn:ngsi-ld:null','previousDateTimeValue':'2023-11-14T22:13:20Z'") },
    { "GeoProperty",       "{'type':'Point','coordinates':[1,2]}", "{'type':'Point','coordinates':[3,4]}",
      "'type':'GeoProperty','value':{'type':'Point','coordinates':[1,2]},'previousValue':{'type':'Point','coordinates':[3,4]}",
      GONE("'type':'GeoProperty','value':'urn:ngsi-ld:null','previousValue':{'type':'Point','coordinates':[1,2]}") }
  };

  for (int i = 0; i < (int) (sizeof(v) / sizeof(v[0])); i++)
  {
    char entity[512];
    char changes[512];
    char expected[512];

    snprintf(entity,   sizeof(entity),   "{'id':'urn:B1','type':'" EX "Building','" T "':{'@none':{'type':'%s','value':%s}}}", v[i].type, v[i].now);
    snprintf(changes,  sizeof(changes),  "[{'attr':'" T "','reason':'attributeModified','preValue':{'@none':{'type':'%s','value':%s}}}]", v[i].type, v[i].before);
    snprintf(expected, sizeof(expected), "[{'id':'urn:B1','type':'Building','temperature':{%s}}]", v[i].out);
    sub("urn:S1", "", ",'showChanges':true", "");
    change(LdNotifyEntityUpdate, entity, changes);
    COR_CHECK_STR(data(), expected);

    // The entity deleted: nothing now, and the value it had
    sub("urn:S1", ",'notificationTrigger':['entityDeleted']", ",'showChanges':true", "");
    change(LdNotifyEntityDelete, entity, NULL);
    COR_CHECK_STR(data(), v[i].deleted);
  }

  // The change of an attribute the entity no longer has
  sub("urn:S1", ",'notificationTrigger':['attributeUpdated']", ",'showChanges':true", "");
  change(LdNotifyEntityUpdate, "{'id':'urn:B1','type':'" EX "Building'}", "[7,{'attr':7},{'attr':'" T "','reason':'attributeModified'},{'attr':'" T "','reason':'attributeModified','preValue':{'@none':{'type':'Property','value':3},'x':{}}}]");
  COR_CHECK_STR(data(), "[{'id':'urn:B1','type':'Building','temperature':{'type':'Property','previousValue':3}}]");

  // Not in the simplified format; and only on the instances that were written
  sub("urn:S1", "", ",'showChanges':true,'format':'simplified'", "");
  change(LdNotifyEntityUpdate, ENTITY, PRE("'@none':{'type':'Property','value':20}"));
  COR_CHECK_STR(data(), "[{'id':'urn:B1','type':'Building','scope':['/A/1'],'temperature':21}]");

  sub("urn:S1", "", ",'showChanges':true", "");
  change(LdNotifyEntityUpdate, "{'id':'urn:B1','type':'" EX "Building','" T "':{'@none':{'type':'Property','value':21,'modifiedAt':5},'urn:ds:1':{'type':'Property','value':5,'modifiedAt':9}}}",
         PRE("'@none':{'type':'Property','value':21,'modifiedAt':5},'urn:ds:1':{'type':'Property','value':4,'modifiedAt':5}"));
  COR_CHECK_STR(data(), "[{'id':'urn:B1','type':'Building','temperature':[{'type':'Property','value':21},{'type':'Property','value':5,'datasetId':'urn:ds:1','previousValue':4}]}]");
  done();
}



// § 5.2.6.6.1 accept: the media type, and where the @context is; § 9.5.3 ngsildConformance
COR_TEST(theMediaType)
{
  init();

  sub("urn:S1", "", ",'attributes':['temperature']", "");
  change(LdNotifyEntityCreate, ENTITY, NULL);
  const char* reqP = testPeerRequest(&peer, 0);
  COR_CHECK(strncmp(reqP, "POST /notify HTTP/1.1\r\n", 23) == 0);
  COR_CHECK(strcasestr(reqP, "\r\nContent-Type: application/json\r\n") != NULL);
  COR_CHECK(strcasestr(reqP, "\r\nLink: <" TEST_CONTEXT ">; rel=\"http://www.w3.org/ns/json-ld#context\"; type=\"application/ld+json\"\r\n") != NULL);
  COR_CHECK(strcasestr(reqP, "NGSILD-Tenant") == NULL);

  corNgsild.tenantName = "t1";
  sub("urn:S1", "", ",'attributes':['temperature'],'format':'concise'", ",'accept':'application/ld+json','receiverInfo':[{'key':'X-Token','value':'abc'}]");
  change(LdNotifyEntityCreate, ENTITY, NULL);
  reqP = testPeerRequest(&peer, 1);
  COR_CHECK(strcasestr(reqP, "\r\nContent-Type: application/ld+json\r\n") != NULL);
  COR_CHECK(strcasestr(reqP, "\r\nLink:") == NULL);
  COR_CHECK(strcasestr(reqP, "\r\nX-Token: abc\r\n") != NULL);
  COR_CHECK(strcasestr(reqP, "\r\nNGSILD-Tenant: t1\r\n") != NULL);
  COR_CHECK(strcasestr(reqP, "\r\nNgsild-Attribute-Format: concise\r\n") != NULL);
  COR_CHECK_STR(V(testPeerBody(&peer, 1), "data|0|@context"), TEST_CONTEXT);

  // GeoJSON: one @context, in the FeatureCollection; with Prefer body=json in the Link header
  sub("urn:S1", "", ",'pick':['id','type','temperature']", ",'accept':'application/geo+json'");
  change(LdNotifyEntityCreate, ALL, NULL);
  CorNode* bodyP = testPeerBody(&peer, 2);
  reqP = testPeerRequest(&peer, 2);
  COR_CHECK(strcasestr(reqP, "\r\nContent-Type: application/geo+json\r\n") != NULL);
  COR_CHECK(strcasestr(reqP, "\r\nLink:") == NULL);
  COR_CHECK_STR(V(bodyP, "data|type"), "FeatureCollection");
  COR_CHECK_STR(V(bodyP, "data|@context"), TEST_CONTEXT);
  COR_CHECK_STR(V(bodyP, "data|features|0|id"), "urn:B1");
  COR_CHECK_STR(S(M(bodyP, "data|features|0|geometry")), "{'type':'Point','coordinates':[1,2]}");
  COR_CHECK(M(bodyP, "data|features|0|properties|location") == NULL);      // not picked: only the geometry
  COR_CHECK(M(bodyP, "data|features|0|properties|temperature") != NULL);

  sub("urn:S1", "", ",'geometryProperty':'position'", ",'accept':'application/geo+json','receiverInfo':[7,{'key':'X','value':'y'},{'key':'Prefer','value':'body=json'}]");
  change(LdNotifyEntityCreate, "{'id':'urn:B1','type':'" EX "Building','" EX "position':{'@none':{'type':'GeoProperty','value':{'type':'Point','coordinates':[8,9]}}}}", NULL);
  bodyP = testPeerBody(&peer, 3);
  COR_CHECK(strcasestr(testPeerRequest(&peer, 3), "\r\nLink: <" TEST_CONTEXT ">") != NULL);
  COR_CHECK(M(bodyP, "data|@context") == NULL);
  COR_CHECK_STR(S(M(bodyP, "data|features|0|geometry")), "{'type':'Point','coordinates':[8,9]}");
  COR_CHECK(M(bodyP, "data|features|0|properties|position") != NULL);

  // Left out: the geometry all the same
  sub("urn:S1", "", ",'omit':['location']", ",'accept':'application/geo+json'");
  change(LdNotifyEntityCreate, ALL, NULL);
  COR_CHECK_STR(S(M(testPeerBody(&peer, 4), "data|features|0|geometry")), "{'type':'Point','coordinates':[1,2]}");
  COR_CHECK(M(testPeerBody(&peer, 4), "data|features|0|properties|location") == NULL);
  sub("urn:S1", "", ",'attributes':['location']", ",'accept':'application/geo+json'");
  change(LdNotifyEntityCreate, ALL, NULL);
  COR_CHECK(M(testPeerBody(&peer, 5), "data|features|0|properties|location") != NULL);

  // For a receiver of an older version of the API: no JsonProperty before 1.8
  sub("urn:S1", ",'ngsildConformance':'1.6'", "", "");
  change(LdNotifyEntityCreate, "{'id':'urn:B1','type':'" EX "Building','" T "':{'@none':{'type':'JsonProperty','value':{'a':1}}}}", NULL);
  COR_CHECK_STR(V(testPeerBody(&peer, 6), "data|0|temperature|type"), "Property");
  done();
}



static int statusCalls = 0;

static void status(LdSubCacheItem* itemP, void* tenantP)
{
  (void) tenantP;
  (void) itemP;
  ++statusCalls;
}

COR_TEST(theOutcome)
{
  static const char* answerV[] = { ANSWER_500, NULL, ANSWER_200, ANSWER_500 };

  init();
  testPeerStop(&peer);
  ++peerIx;
  testPeerStart(&peer, answerV, 4);
  ldSubStatusHook = status;

  LdSubCacheItem* itemP = sub("urn:S1", ",'x-ngsiv2-maxFailsLimit':3", "", "");
  for (int i = 0; i < 3; i++)
    change(LdNotifyEntityCreate, ENTITY, NULL);
  COR_CHECK_INT(itemP->timesSent, 3);
  COR_CHECK_INT(itemP->timesFailed, 2);
  COR_CHECK_INT(itemP->failsInARow, 0);
  COR_CHECK_INT(itemP->lastNotification, corRest.requestStartTime);
  COR_CHECK_INT(itemP->lastSuccess, corRest.requestStartTime);
  for (int i = 0; i < 5; i++)
    change(LdNotifyEntityCreate, ENTITY, NULL);
  COR_CHECK_INT(itemP->status, LdSubStatusStopped);        // three in a row
  COR_CHECK_INT(itemP->timesSent, 6);
  COR_CHECK_INT(statusCalls, 1);

  // In the cooldown after the failure: none
  itemP = sub("urn:S1", "", "", ",'cooldown':1000");
  change(LdNotifyEntityCreate, ENTITY, NULL);
  change(LdNotifyEntityCreate, ENTITY, NULL);
  COR_CHECK_INT(itemP->timesSent, 1);
  corRest.requestStartTime += 1000000000;
  change(LdNotifyEntityCreate, ENTITY, NULL);
  COR_CHECK_INT(itemP->timesSent, 2);

  // One notification, and paused
  itemP = sub("urn:S1", ",'oneshot':true", "", "");
  change(LdNotifyEntityCreate, ENTITY, NULL);
  change(LdNotifyEntityCreate, ENTITY, NULL);
  COR_CHECK_INT(itemP->timesSent, 1);
  COR_CHECK_INT(itemP->status, LdSubStatusPaused);
  COR_CHECK_INT(statusCalls, 2);

  // Slower than it may be
  static const char* slowV[] = { "-3000" };
  testPeerStop(&peer);
  ++peerIx;
  testPeerStart(&peer, slowV, 1);
  itemP = sub("urn:S1", "", "", ",'timeout':100");
  change(LdNotifyEntityCreate, ENTITY, NULL);
  COR_CHECK_INT(itemP->timesFailed, 1);
  done();
}



static void join(CorNode* dataP, const char* mode, int level, bool sysAttrs, void* tenantP)
{
  (void) tenantP;
  COR_CHECK_STR(mode, "flat");
  COR_CHECK_INT(level, 2);
  COR_CHECK(sysAttrs == true);
  corTreeChildAdd(dataP, J("{'id':'urn:C1','type':'" EX "Room'}"));
}

static bool keepNone = false;

static void filter(void* tenantP, const char* subId, CorNode* dataP, CorAlloc* kaP)
{
  (void) tenantP;
  (void) kaP;
  COR_CHECK_STR(subId, "urn:S1");
  corTreeChildRemove(dataP, dataP->value.head);
  if (keepNone == true)
    corTreeChildRemove(dataP, dataP->value.head);
}

COR_TEST(theHooks)
{
  init();
  corNgsild.tenantP = cacheP;
  ldLinkedEntitiesHookSet(join);
  ldNotifyFilterHook = filter;

  LdSubCacheItem* itemP = sub("urn:S1", "", ",'join':'flat','joinLevel':2,'sysAttrs':true", "");
  change(LdNotifyEntityCreate, ENTITY, NULL);
  COR_CHECK_STR(data(), "[{'id':'urn:C1','type':'Room'}]");
  keepNone = true;
  change(LdNotifyEntityCreate, ENTITY, NULL);
  COR_CHECK_INT(itemP->timesSent, 1);
  COR_CHECK_INT(itemP->timesFailed, 0);
  done();
}



// An NGSIv2 format: the plugin renders
static int          v2N = 0;
static LdNotifyBody v2V[2];
static char         v2Data[4096];

static int v2(LdSubCacheItem* itemP, CorNode* dataP, const char* tenant, LdNotifyBody** bodyVP, CorAlloc* allocP)
{
  (void) itemP;
  (void) tenant;
  (void) allocP;
  snprintf(v2Data, sizeof(v2Data), "%s", S(dataP));
  *bodyVP = v2V;
  return v2N;
}

static bool jexlAnswer = false;
static bool jexl(LdSubCacheItem* itemP, CorNode* entityP, const char* tenant) { (void) itemP; (void) entityP; (void) tenant; return jexlAnswer; }

static bool has(const char* uri) { return strncmp(uri, "mqtt:", 5) == 0; }
static char sentUri[64];
static char sentPayload[4096];

static bool transport(const char* uri, const char* payload, const char* infoJson)
{
  (void) infoJson;
  snprintf(sentUri, sizeof(sentUri), "%s", uri);
  snprintf(sentPayload, sizeof(sentPayload), "%s", payload);
  return true;
}

COR_TEST(theV2Formats)
{
  init();

#define V2 ",'format':'x-ngsiv2-normalized'"
  LdSubCacheItem* itemP = sub("urn:S1", "", V2, "");
  change(LdNotifyEntityCreate, ENTITY, NULL);                // no plugin
  COR_CHECK_INT(itemP->timesFailed, 1);
  COR_CHECK(sent() == false);

  ldNotifyV2Hook = v2;
  const char* nameV[]  = { "X-One", "Content-Length" };
  const char* valueV[] = { "1", "999" };
  v2N          = 2;
  v2V[0].treeP = J("{'a':1}");
  v2V[1]       = (LdNotifyBody) { .noBody = true, .method = "PUT", .timeoutMs = 2000, .headerN = 2, .headerNameV = nameV, .headerValueV = valueV };
  change(LdNotifyEntityCreate, ENTITY, NULL);
  COR_CHECK_INT(testPeerCount(&peer), 2);
  COR_CHECK(strncmp(testPeerRequest(&peer, 0), "POST ", 5) == 0);
  COR_CHECK_STR(S(testPeerBody(&peer, 0)), "{'a':1}");
  COR_CHECK(strcasestr(testPeerRequest(&peer, 0), "\r\nLink:") == NULL);
  COR_CHECK(strncmp(testPeerRequest(&peer, 1), "PUT ", 4) == 0);
  COR_CHECK(strcasestr(testPeerRequest(&peer, 1), "\r\nX-One: 1\r\n") != NULL);
  COR_CHECK(strcasestr(testPeerRequest(&peer, 1), "999") == NULL);
  COR_CHECK(strcasestr(testPeerRequest(&peer, 1), "Content-Type") == NULL);

  // Another transport: the body as it is, and its own topic
  ldNotifyTransportSet(has, transport);
  v2N    = 1;
  v2V[0] = (LdNotifyBody) { .text = "text", .contentType = "text/plain", .url = "mqtt://a/b", .headerN = 1, .headerNameV = nameV, .headerValueV = valueV };
  change(LdNotifyEntityCreate, ENTITY, NULL);
  COR_CHECK_STR(sentUri, "mqtt://a/b");
  COR_CHECK_STR(sentPayload, "text");

  // What the plugin is given
  struct { const char* members; const char* notification; LdNotifyOp op; const char* changes; const char* data; } v[] =
  {
    { "", V2 ",'attributes':['*'],'x-ngsiv2-metadata':['actionType']", LdNotifyEntityCreate, NULL,
      "[{'id':'urn:B1','type':'" EX "Building','scope':['/A/1'],'" T "':{'type':'Property','value':21,'x-ngsiv2-actionType':'append'}}]" },
    { "", V2 ",'x-ngsiv2-metadata':['actionType']", LdNotifyEntityUpdate, "[{'attr':'" T "','reason':'attributeModified'},{'attr':'x','reason':'attributeModified'},{'attr':7}]",
      "[{'id':'urn:B1','type':'" EX "Building','scope':['/A/1'],'" T "':{'type':'Property','value':21,'x-ngsiv2-actionType':'update'}}]" },
    { "", V2 ",'x-ngsiv2-metadata':['actionType']", LdNotifyEntityUpdate, "[{'attr':'" T "','reason':'attributeCreated'},{'attr':'" H "','reason':'attributeDeleted'}]",
      "[{'id':'urn:B1','type':'" EX "Building','scope':['/A/1'],'" T "':{'type':'Property','value':21,'x-ngsiv2-actionType':'append'},'" H "':{'type':'Property','value':'urn:ngsi-ld:null','x-ngsiv2-actionType':'delete'}}]" },
    { ",'notificationTrigger':['entityDeleted']", V2 ",'x-ngsiv2-metadata':['actionType','previousValue','dateDeleted']", LdNotifyEntityDelete, NULL,
      "[{'id':'urn:B1','type':'" EX "Building'," ISO ",'scope':['/A/1'],'" T "':{'type':'Property','value':21," ISO ",'previousValue':21,'x-ngsiv2-actionType':'delete'}," DEL "}]" },
    { "", V2 ",'attributes':['alterationType','temperature']", LdNotifyEntityCreate, NULL,
      "[{'id':'urn:B1','type':'" EX "Building','scope':['/A/1'],'" T "':{'type':'Property','value':21},'x-ngsiv2-alterationType':'entityCreate'}]" },
    { "", V2 ",'attributes':['alterationType','temperature']", LdNotifyEntityUpdate, PRE("'@none':{'type':'Property','value':20}"),
      "[{'id':'urn:B1','type':'" EX "Building','scope':['/A/1'],'" T "':{'type':'Property','value':21},'x-ngsiv2-alterationType':'entityChange'}]" },
    { "", V2 ",'attributes':['alterationType','temperature']", LdNotifyEntityUpdate, PRE("'@none':{'type':'Property','value':21}"),
      "[{'id':'urn:B1','type':'" EX "Building','scope':['/A/1'],'" T "':{'type':'Property','value':21},'x-ngsiv2-alterationType':'entityUpdate'}]" },
    { ",'notificationTrigger':['entityDeleted']", V2 ",'attributes':['alterationType','temperature']", LdNotifyEntityDelete, NULL,
      "[{'id':'urn:B1','type':'" EX "Building','scope':['/A/1'],'" T "':{'type':'Property','value':21},'x-ngsiv2-alterationType':'entityDelete'}]" },
    { ",'x-ngsiv2-notifyOn':'change'", V2 ",'x-ngsiv2-onlyChangedAttrs':true", LdNotifyEntityUpdate,
      "[{'attr':'" H "','reason':'attributeModified','preValue':{'@none':{'type':'Property','value':2}}},{'attr':'" T "','reason':'attributeModified','preValue':{'@none':{'type':'Property','value':21}}}]",
      "[{'id':'urn:B1','type':'" EX "Building','" H "':{'type':'Property','value':1}}]" }
  };
  ldNotifyTransportSet(NULL, NULL);
  v2V[0] = (LdNotifyBody) { .text = "x" };
  for (int i = 0; i < (int) (sizeof(v) / sizeof(v[0])); i++)
  {
    sub("urn:S1", v[i].members, v[i].notification, "");
    change(v[i].op, (i == 8) ? "{'id':'urn:B1','type':'" EX "Building','" T "':{'@none':{'type':'Property','value':21}},'" H "':{'@none':{'type':'Property','value':1}}}" : ENTITY, v[i].changes);
    COR_CHECK_STR(v2Data, v[i].data);
  }
  sub("urn:S1", "", V2 ",'attributes':['alterationType','temperature']", "");
  corNgsild.forcedUpdate = true;
  change(LdNotifyEntityUpdate, ENTITY, PRE("'@none':{'type':'Property','value':21}"));
  corNgsild.forcedUpdate = false;
  COR_CHECK(strstr(v2Data, "'entityChange'") != NULL);

  // In an NGSI-LD format: the entity's deletion alone, and the kind of change
  sub("urn:S1", ",'notificationTrigger':['attributeDeleted']", ",'x-ngsiv2-metadata':['actionType']", "");
  int before = testPeerCount(&peer);
  change(LdNotifyEntityDelete, ENTITY, NULL);
  COR_CHECK_STR(V(testPeerBody(&peer, before), "data|0|temperature|x-ngsiv2-actionType"), "delete");

  // A template sees the whole entity
  sub("urn:S1", "", V2 ",'attributes':['x']", ",'x-ngsiv2-httpCustom':{'url':'x'}");
  change(LdNotifyEntityCreate, ENTITY, NULL);
  COR_CHECK_STR(v2Data, "[{'id':'urn:B1','type':'" EX "Building','scope':['/A/1'],'x-ngsiv2-context':{'id':'urn:B1','type':'" EX "Building','scope':['/A/1'],'" T "':{'type':'Property','value':21}}}]");

  // The JEXL condition
  itemP = sub("urn:S1", ",'x-ngsiv2-jexlExpression':'a|b'", "", "");
  CorNode* entityP = J(ENTITY);
  change(LdNotifyEntityCreate, ENTITY, NULL);
  ldSubV2JexlMatch = jexl;
  change(LdNotifyEntityCreate, ENTITY, NULL);
  COR_CHECK_INT(ldSubscriptionNotifyAssembled(cacheP, itemP, &entityP, 1), 0);
  COR_CHECK_INT(itemP->timesSent, 0);
  jexlAnswer = true;
  change(LdNotifyEntityCreate, ENTITY, NULL);
  COR_CHECK_INT(itemP->timesSent, 1);
  done();
}



// § 10.5.7: the entities put together from several sources
COR_TEST(assembled)
{
  init();

  LdSubCacheItem* itemP    = sub("urn:S1", ",'q':'https://example%2Eorg/temperature>20','scopeQ':'/A/#'", ",'pick':['id']", "");
  CorNode*        entityV[] = { J(ENTITY), NULL, J("{'id':'urn:B2','type':'" EX "Building'}"), J("{'id':'urn:B3','type':'" EX "Building','scope':['/A/2']}") };

  COR_CHECK_INT(ldSubscriptionNotifyAssembled(cacheP, NULL, entityV, 4), 0);
  COR_CHECK_INT(ldSubscriptionNotifyAssembled(cacheP, itemP, entityV, 0), 0);
  COR_CHECK_INT(ldSubscriptionNotifyAssembled(cacheP, itemP, entityV, 4), 1);
  COR_CHECK_STR(data(), "[{'id':'urn:B1'}]");
  COR_CHECK_INT(ldSubscriptionNotifyAssembled(cacheP, itemP, &entityV[1], 3), 0);
  done();
}



// § 5.2.6.5.2 throttling: at most one notification in so many seconds, with the last state
static LdPeriodicTickFn tick;
static const char*      retrieved = ENTITY;

static void     capture(LdPeriodicTickFn fn, void* ctx) { (void) ctx; tick = fn; }
static CorNode* retrieve(void* tenantP, const char* entityId, void* allocP) { (void) tenantP; (void) allocP; COR_CHECK(entityId != NULL); return (retrieved != NULL) ? J(retrieved) : NULL; }

static void visitAll(LdTenantCachesVisitFn visit, void* arg)
{
  LdTenantCaches none = { 0 };
  LdTenantCaches one  = { .subCacheP = cacheP, .tenantP = cacheP };

#if defined(__linux__)    // mocks
  visit(&none, arg);
  visit(&one, arg);
}

static void tickAt(uint64_t now)
{
  corRest.requestStartTime = now;
  tick(NULL, now, &corRest.kalloc);
}

COR_TEST(theThrottling)
{
  init();
  ldPeriodicLoopRegisterMock = capture;
  ldThrottleFlushStart(NULL, retrieve);
  tickAt(T0);
  ldThrottleFlushStart(visitAll, retrieve);
#endif  // mocks


  LdSubCacheItem* itemP = sub("urn:S1", ",'throttling':5,'notificationTrigger':['entityUpdated','entityDeleted']", ",'attributes':['temperature']", "");
  change(LdNotifyEntityUpdate, ENTITY, MODIFIED);
  COR_CHECK(sent() == false);                               // the flush sends it
  tickAt(T0);
  COR_CHECK_STR(data(), "[{'id':'urn:B1','type':'Building','scope':['/A/1'],'temperature':{'type':'Property','value':21}}]");
  COR_CHECK_INT(itemP->lastNotification, T0);

  change(LdNotifyEntityUpdate, ENTITY, MODIFIED);
  change(LdNotifyEntityUpdate, ENTITY, MODIFIED);
  change(LdNotifyEntityDelete, TWO, NULL);
  tickAt(T0 + 4000000000);
  COR_CHECK(sent() == false);
  tickAt(T0 + 5000000000);
  COR_CHECK_STR(data(), "[{'id':'urn:B1','type':'Building','scope':['/A/1'],'temperature':{'type':'Property','value':21}},{'id':'urn:B2','type':['Building','Tower']," DEL "}]");

  // Gone since, and not by a delete
  change(LdNotifyEntityUpdate, ENTITY, MODIFIED);
  retrieved = NULL;
  tickAt(T0 + 20000000000);
  COR_CHECK(sent() == false);
  retrieved = ENTITY;

  change(LdNotifyEntityUpdate, ENTITY, MODIFIED);
  itemP->status = LdSubStatusPaused;
  tickAt(T0 + 30000000000);
  COR_CHECK(sent() == false);

  // Expired before its time to send came (§ 10.5.7: active subscriptions only)
  itemP->status    = LdSubStatusActive;
  itemP->expiresAt = T0 + 35000000000;
  tickAt(T0 + 40000000000);
  COR_CHECK(sent() == false);
  COR_CHECK_INT(itemP->status, LdSubStatusExpired);
  done();
}



static int notTaken(CorRestClientRequest* reqP, void* key, CorRestAsyncDone doneF, void* ctx) { (void) reqP; (void) key; (void) doneF; (void) ctx; return -1; }

// Sent by the client's own thread: counted when the answer comes
COR_TEST(theAsyncSender)
{
  init();
  COR_CHECK_INT(corRestClientAsyncInit(1, 8, 64), 0);

  LdSubCacheItem* itemP = sub("urn:S1", "", "", "");
  for (int i = 0; i < 20; i++)
    change(LdNotifyEntityCreate, ENTITY, NULL);
  for (int i = 0; (i < 2000) && (__atomic_load_n(&itemP->refCount, __ATOMIC_SEQ_CST) != 0); i++)
    usleep(1000);
  COR_CHECK_INT(itemP->refCount, 0);
  COR_CHECK_INT(itemP->timesSent, 20);
  COR_CHECK_INT(itemP->timesFailed, 0);

#if defined(__linux__)    // mocks
  // Not taken: sent here
  corRestClientAsyncSendMock = notTaken;
  change(LdNotifyEntityCreate, ENTITY, NULL);
  corRestClientAsyncSendMock = NULL;
  COR_CHECK_INT(itemP->timesSent, 21);
  COR_CHECK_INT(itemP->refCount, 0);
#endif  // mocks


  corRestClientAsyncStop();
  COR_CHECK_INT(testPeerCount(&peer), 21);
  done();
}



static void* noRealloc(void* p, size_t size) { (void) p; (void) size; return NULL; }

COR_TEST(theDeferredOnes)
{
  init();

  ldNotifyDispatchPending();
  ldNotifyDefer(NULL, J(ENTITY), LdNotifyEntityCreate, NULL);
  ldNotifyDefer(cacheP, NULL, LdNotifyEntityCreate, NULL);
  ldNotifyDefer(cacheP, J(ENTITY), LdNotifyEntityCreate, NULL);          // no subscriptions
  ldNotifyDeferDelete(NULL, J(ENTITY), 1);
  ldNotifyDeferDelete(cacheP, NULL, 1);
  ldNotifyDeferDelete(cacheP, J(ENTITY), 1);
  COR_CHECK_INT(corNgsild.pendingN, 0);
  ldSubscriptionNotifyBatch(NULL, NULL, 0);

  LdNotifyPendingEntry noEntity = { .op = LdNotifyEntityCreate };
  LdNotificationText   text;
  LdSubCacheItem*      itemP = sub("urn:S1", ",'entities':[]", "", "");
  ldSubscriptionNotifyBatch(cacheP, &noEntity, 1);
  COR_CHECK_INT(itemP->timesSent, 0);
  COR_CHECK(ldNotificationText(itemP, J("[]"), &text) == false);

#if defined(__linux__)    // mocks
  sub("urn:S1", ",'notificationTrigger':['entityDeleted','entityCreated']", ",'pick':['id']", "");
  reallocMock = noRealloc;
  ldNotifyDefer(cacheP, J(ENTITY), LdNotifyEntityCreate, NULL);
  ldNotifyDeferDelete(cacheP, J(ENTITY), 1);
  reallocMock = NULL;
  COR_CHECK_INT(corNgsild.pendingN, 0);
#endif  // mocks


  for (int i = 0; i < 40; i++)
  {
    if (i & 1)
      ldNotifyDefer(cacheP, J(ENTITY), LdNotifyEntityCreate, NULL);
    else
      ldNotifyDeferDelete(cacheP, J(ENTITY), 1);
  }
  ldNotifyDispatchPending();
  COR_CHECK_INT(testPeerCount(&peer), 1);
  COR_CHECK(M(testPeerBody(&peer, 0), "data|39") != NULL);
  COR_CHECK(M(testPeerBody(&peer, 0), "data|40") == NULL);
  COR_CHECK_INT(corNgsild.pendingN, 0);
  done();
}



// Every one counted
static LdSubCacheItem* sharedP;

static void* notifier(void* vP)
{
  (void) vP;
  testRequest();
  for (int i = 0; i < 500; i++)
  {
    change(LdNotifyEntityCreate, ENTITY, NULL);
    corAllocBufferReset(&corRest.kalloc, true);
    corRest.corJsonP = corJsonCreate(&corRest.corJson, &corRest.kalloc);
  }
  testRequestEnd();
  return NULL;
}

static bool nowhere(const char* uri, const char* payload, const char* infoJson) { (void) uri; (void) payload; (void) infoJson; return false; }

COR_TEST(manyThreadsNotify)
{
  pthread_t tidV[4];

  init();
  ldNotifyTransportSet(has, nowhere);
  sharedP = ldSubCacheItemAdd(cacheP, X("{'id':'urn:S1','entities':[{'type':'Building'}],'notification':{'endpoint':{'uri':'mqtt://a'}}}"), NULL, LdFormatUnset);
  for (int i = 0; i < 4; i++)
    pthread_create(&tidV[i], NULL, notifier, NULL);
  for (int i = 0; i < 4; i++)
    pthread_join(tidV[i], NULL);
  COR_CHECK_INT(sharedP->timesSent, 2000);
  COR_CHECK_INT(sharedP->timesFailed, 2000);
  COR_CHECK_INT(sharedP->refCount, 0);
  done();
}



COR_TEST(theCorners)
{
  init();
  ldNotifyDefer(NULL, NULL, LdNotifyEntityCreate, NULL);

  // An instance more is a change of the value
  COR_CHECK_INT(ldNotifyChangeLevel(J("{'p':{'@none':{'value':1},'urn:d':{'value':1}}}"), J("{'attr':'p','reason':'attributeModified','preValue':{'@none':{'value':1}}}")), LdNotifyOnValueChange);

  // No report of what has changed: told, also when only new values are
  sub("urn:S1", "", "", "");
  ldNotifyValueChangeOnly = true;
  change(LdNotifyEntityUpdate, ENTITY, NULL);
  ldNotifyValueChangeOnly = false;
  COR_CHECK(testPeerCount(&peer) <= 1);
  seen = testPeerCount(&peer);

  // Times that a store keeps as text
  sub("urn:S1", ",'notificationTrigger':['entityDeleted'],'watchedAttributes':['temperature']", ",'sysAttrs':true,'showChanges':true", "");
  change(LdNotifyEntityDelete, "{'id':'urn:B1','type':'" EX "Building','createdAt':'c','modifiedAt':'m','" H "':{'@none':{'value':1}},'x':{},'" T "':{'@none':{'type':'Property','value':21,'createdAt':'c1','modifiedAt':'m1'}}}", NULL);
  COR_CHECK_STR(data(), "[{'id':'urn:B1','type':'Building'," DEL ",'createdAt':'c','modifiedAt':'m',"
                "'temperature':{'type':'Property','value':'urn:ngsi-ld:null','createdAt':'c1','modifiedAt':'m1'," DEL ",'previousValue':21}}]");

  // URL parameters of the endpoint
  LdSubCacheItem* itemP = sub("urn:S1", "", "", "");
  char            url[128];
  snprintf(url, sizeof(url), "%s/notify?a=b&c=d", peer.url);
  char* was = itemP->endpointUri;
  itemP->endpointUri = url;
  change(LdNotifyEntityCreate, ENTITY, NULL);
  itemP->endpointUri = was;
  COR_CHECK(strncmp(testPeerRequest(&peer, testPeerCount(&peer) - 1), "POST /notify?a=b&c=d HTTP/1.1", 29) == 0);
  done();
}
