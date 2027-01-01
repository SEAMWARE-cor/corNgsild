//
// FILE            ldSubCacheTest.c
//
// AUTHOR          Ken Zangelin
//
// Copyright 2026 Seamware
// SPDX-License-Identifier: Apache-2.0
//
// ldSubCache.c
//
#include <pthread.h>                                     // pthread_create
#include <regex.h>                                       // regexec

#include "corNgsild/ldEntityMatch.h"                     // ldEntityMatchType, ldEntityMatchQ
#include "corNgsild/ldTypes.h"                           // ldFormatIsV2
#include "corNgsild/ldSubscriptionNotify.h"              // LD_TRIGGER_*

#include "testNgsild.C.h"                                // testInit, J, X
#include "mocks.h"                                       // callocMock



// -----------------------------------------------------------------------------
//
// add - a subscription into the cache, its members given; {id, type, notification} filled in
//
static LdSubCacheItem* add(LdSubCache* cacheP, const char* id, const char* members)
{
  char json[4096];

  snprintf(json, sizeof(json), "{'id':'%s','type':'Subscription','notification':{'endpoint':{'uri':'http://a.b/c'}}%s%s}",
           id, (members[0] != 0) ? "," : "", members);
  return ldSubCacheItemAdd(cacheP, X(json), NULL, LdFormatUnset);
}



COR_TEST(theDefaults)
{
  testInit();

  LdSubCache* cacheP = ldSubCacheCreate();

  COR_CHECK(ldSubCacheEmpty(NULL)   == true);
  COR_CHECK(ldSubCacheEmpty(cacheP) == true);
  COR_CHECK(ldSubCacheItemAdd(NULL, J("{}"), NULL, LdFormatUnset)   == NULL);
  COR_CHECK(ldSubCacheItemAdd(cacheP, NULL, NULL, LdFormatUnset)    == NULL);

  LdSubCacheItem* itemP = add(cacheP, "urn:S1", "");

  COR_CHECK(ldSubCacheEmpty(cacheP) == false);
  COR_CHECK_STR(itemP->subId, "urn:S1");
  COR_CHECK_STR(itemP->endpointUri, "http://a.b/c");
  COR_CHECK_INT(itemP->endpointAccept, CorMimeJson);      // TS 104-175 § 5.2.6.6.1: application/json without accept
  COR_CHECK_INT(itemP->status, LdSubStatusActive);
  COR_CHECK_INT(itemP->triggerMask, 0);                   // LD_TRIGGER_DEFAULT
  COR_CHECK_INT(itemP->format, LdFormatNone);
  COR_CHECK(itemP->entitySelectors == NULL);
  COR_CHECK(itemP->watchedAttrsV   == NULL);
  COR_CHECK(itemP->qExpr           == NULL);
  COR_CHECK(itemP->geoRel          == NULL);
  COR_CHECK(itemP->contextUrl      == NULL);
  COR_CHECK(itemP->notifJoinActive == false);
  COR_CHECK_INT(itemP->expiresAt, 0);

  // An id that is no string, no id at all: cached, not to be found
  ldSubCacheItemAdd(cacheP, J("{'id':7,'notification':{}}"), NULL, LdFormatNone);
  COR_CHECK_INT(cacheP->itemCount, 2);
  COR_CHECK(ldSubCacheItemLookup(cacheP, "7")      == NULL);
  COR_CHECK(ldSubCacheItemLookup(cacheP, NULL)     == NULL);
  COR_CHECK(ldSubCacheItemLookup(NULL, "urn:S1")   == NULL);
  COR_CHECK(ldSubCacheItemLookup(cacheP, "urn:S1") == itemP);
  COR_CHECK(ldSubCacheItemRemove(cacheP, NULL)     == false);
  COR_CHECK(ldSubCacheItemRemove(NULL, "urn:S1")   == false);
  COR_CHECK(ldSubCacheItemRemove(cacheP, "urn:S9") == false);

  ldSubCacheRelease(NULL);
  ldSubCacheRelease(cacheP);
  testRequestEnd();
}



COR_TEST(aCorruptSubscriptionIsRefused)
{
  testInit();

  LdSubCache* cacheP = ldSubCacheCreate();

  COR_CHECK(ldSubCacheItemAdd(cacheP, J("{'id':'urn:S1','entities':[{'type':'T','idPattern':'x'}]}"), NULL, LdFormatUnset) == NULL);
  COR_CHECK(ldSubCacheItemAdd(cacheP, J("{'x':1}"), NULL, LdFormatUnset)                                                   == NULL);
  COR_CHECK(ldSubCacheItemAdd(cacheP, J("{'id':'urn:S1','notification':{'format':7}}"), NULL, LdFormatUnset)               == NULL);
  COR_CHECK(ldSubCacheItemAdd(cacheP, J("{'notification':{'format':7}}"), NULL, LdFormatUnset)                             == NULL);
  COR_CHECK_INT(cacheP->itemCount, 0);

  ldSubCacheRelease(cacheP);
  testRequestEnd();
}



COR_TEST(theMembers)
{
  testInit();
  testContext();

  LdSubCache*     cacheP = ldSubCacheCreate();
  LdSubCacheItem* itemP  = ldSubCacheItemAdd(cacheP, X(
    "{'id':'urn:S1','type':'Subscription','status':'paused','expiresAt':'2023-11-14T22:13:20Z','throttling':2.5,'lang':'en','localOnly':true,"
    " 'entities':[{'type':'Building|Tower','idPattern':'^urn:B'},{'type':'*','id':'urn:B9'},7,{'type':'Room','idPattern':'('}],"
    " 'watchedAttributes':['temperature','humidity@urn:ds:1',7],"
    " 'q':'temperature>20','scopeQ':'/A/#','csf':'endpoint==\\\"x\\\"',"
    " 'geoQ':{'georel':'near;maxDistance==1000','geometry':'Point','coordinates':[-3.7,40.4],'geoproperty':'position'},"
    " 'notificationTrigger':['entityCreated','attributeDeleted',7],'datasetId':['urn:ds:1','@none'],'oneshot':true,'splitEntities':true,"
    " 'jsonldContext':'http://context.test/building.jsonld','ngsildConformance':'1.6','modifiedAt':'2023-11-14T22:13:20Z',"
    " 'temporalQ':{'timerel':'between','timeAt':'2023-11-14T22:13:20Z','endTimeAt':'2023-11-14T22:13:21Z','timeproperty':'modifiedAt'},"
    " 'notification':{'attributes':['temperature'],'pick':['id','type','scope','name'],'omit':['humidity'],'format':'concise','sysAttrs':true,"
    "   'showChanges':true,'join':'flat','joinLevel':3,'geometryProperty':'position',"
    "   'endpoint':{'uri':'http://a.b/c','accept':'application/geo+json','cooldown':1500,'timeout':250.5,"
    "     'receiverInfo':[{'key':'X','value':'y'}],'notifierInfo':[{'key':'MQTT-QoS','value':'1'}]}}}"), NULL, LdFormatUnset);

  COR_CHECK_INT(itemP->status, LdSubStatusPaused);
  COR_CHECK_INT(itemP->expiresAt,  1700000000000000000LL);
  COR_CHECK_INT(itemP->modifiedAt, 1700000000000000000LL);
  COR_CHECK(itemP->throttling == 2.5);
  COR_CHECK_STR(itemP->lang, "en");
  COR_CHECK(itemP->localOnly     == true);
  COR_CHECK(itemP->oneshot       == true);
  COR_CHECK(itemP->splitEntities == true);

  // The selectors: "*" is any type, a pattern that does not compile is none
  LdSubEntitySelector* selP = itemP->entitySelectors;
  COR_CHECK(ldEntityMatchType(J("'https://example.org/Tower'"), selP->typeExpr) == true);
  COR_CHECK(ldEntityMatchType(J("'https://example.org/Room'"),  selP->typeExpr) == false);
  COR_CHECK_INT(regexec(&selP->idPatternList->regex, "urn:B1", 0, NULL, 0), 0);
  selP = selP->next;
  COR_CHECK(selP->typeExpr == NULL);
  COR_CHECK_STR(selP->id, "urn:B9");
  selP = selP->next;
  COR_CHECK(selP->idPatternList == NULL);
  COR_CHECK(selP->next == NULL);

  COR_CHECK_STR(itemP->watchedAttrsV[0], EX "temperature");
  COR_CHECK_STR(itemP->watchedAttrsV[1], EX "humidity");
  COR_CHECK(itemP->watchedAttrsV[2] == NULL);
  COR_CHECK(itemP->watchedDsV[0]    == NULL);
  COR_CHECK_STR(itemP->watchedDsV[1], "urn:ds:1");

  COR_CHECK(itemP->qExpr     != NULL);
  COR_CHECK(itemP->csfExpr   != NULL);
  COR_CHECK(itemP->scopeExpr != NULL);
  COR_CHECK(itemP->geoRel    != NULL);
  COR_CHECK_STR(itemP->geoGeometry, "Point");
  COR_CHECK_STR(itemP->geoCoordinates, "[-3.7,40.4]");
  COR_CHECK_STR(itemP->geoProperty, EX "position");       // § 5.2.6.7.2: the subscription's @context expands it

  COR_CHECK_INT(itemP->triggerMask, LD_TRIGGER_ENTITY_CREATED | LD_TRIGGER_ATTR_DELETED);
  COR_CHECK_STR(itemP->datasetIdV[0], "urn:ds:1");
  COR_CHECK_STR(itemP->datasetIdV[1], "@none");
  COR_CHECK_STR(itemP->contextUrl, TEST_CONTEXT);
  COR_CHECK_INT(itemP->conformanceMajor, 1);
  COR_CHECK_INT(itemP->conformanceMinor, 6);

  COR_CHECK_STR(itemP->tqTimerel, "between");
  COR_CHECK_INT(itemP->tqTimeAtNs,    1700000000000000000LL);
  COR_CHECK_INT(itemP->tqEndTimeAtNs, 1700000001000000000LL);
  COR_CHECK_STR(itemP->tqTimeproperty, "modifiedAt");

  COR_CHECK_STR(itemP->notifAttrsV[0], EX "temperature");
  COR_CHECK_STR(itemP->notifPickV[2], "scope");
  COR_CHECK_STR(itemP->notifPickV[3], EX "name");
  COR_CHECK_STR(itemP->notifOmitV[0], EX "humidity");
  COR_CHECK_INT(itemP->format, LdFormatConcise);
  COR_CHECK(itemP->sysAttrs    == true);
  COR_CHECK(itemP->showChanges == true);
  COR_CHECK_STR(itemP->notifJoin, "flat");
  COR_CHECK(itemP->notifJoinActive == true);
  COR_CHECK_INT(itemP->notifJoinLevel, 3);
  COR_CHECK_STR(itemP->geometryProperty, EX "position");
  COR_CHECK_INT(itemP->endpointAccept, CorMimeGeoJson);
  COR_CHECK_INT(itemP->cooldownNs, 1500000000);
  COR_CHECK_INT(itemP->timeoutMs, 250);
  COR_CHECK(itemP->receiverInfo != NULL);
  COR_CHECK(itemP->notifierInfo != NULL);

  ldSubCacheRelease(cacheP);
  testRequestEnd();
}



COR_TEST(otherFormsOfTheMembers)
{
  testInit();
  testContext();

  LdSubCache* cacheP = ldSubCacheCreate();

  // Stored before its names were expanded: expanded here, with the subscription's @context
  LdSubCacheItem* itemP = ldSubCacheItemAdd(cacheP, J(
    "{'id':'urn:S1','watchedAttributes':['temperature'],'throttling':3,'modifiedAt':1700000000000000000,'watched':1,'datasetId':[7],"
    " 'entities':[{'type':'Room'}],"
    " 'geoQ':{'georel':'near;maxDistance==1','geometry':'Point','coordinates':'[1,2]'},"
    " 'notification':{'attributes':['temperature'],'pick':['temperature'],'geometryProperty':'position','join':'@none','endpoint':{'cooldown':0.5,'timeout':-1}}}"),
    NULL, LdFormatSimplified);

  COR_CHECK_STR(itemP->watchedAttrsV[0], EX "temperature");
  COR_CHECK_STR(itemP->notifAttrsV[0],   EX "temperature");
  COR_CHECK_STR(itemP->notifPickV[0],    EX "temperature");
  COR_CHECK_STR(itemP->geometryProperty, EX "position");
  COR_CHECK(ldEntityMatchType(J("'https://example.org/Room'"), itemP->entitySelectors->typeExpr) == true);
  COR_CHECK(itemP->throttling == 3);
  COR_CHECK_INT(itemP->modifiedAt, 1700000000000000000LL);
  COR_CHECK(itemP->datasetIdV == NULL);
  COR_CHECK_STR(itemP->geoCoordinates, "[1,2]");
  COR_CHECK_STR(itemP->geoProperty, "location");          // § 5.2.6.7.2: the default, as stored
  COR_CHECK(itemP->notifJoinActive == false);
  COR_CHECK_INT(itemP->cooldownNs, 500000);
  COR_CHECK_INT(itemP->timeoutMs, 0);
  COR_CHECK_INT(itemP->format, LdFormatSimplified);       // the caller's

  // After a restart no request has an @context: the subscription's own knows its names
  corNgsild.contextP = NULL;
  itemP = ldSubCacheItemAdd(cacheP, J(
    "{'id':'urn:S8','_jcResolved':'http://context.test/building.jsonld','geoQ':{'georel':'within','geometry':'Point','coordinates':'[1,2]','geoproperty':'position'},"
    " 'notification':{'geometryProperty':'position','endpoint':{'uri':'http://a'}}}"), NULL, LdFormatNone);
  COR_CHECK_STR(itemP->geoProperty, EX "position");
  COR_CHECK_STR(itemP->geometryProperty, EX "position");

  itemP = add(cacheP, "urn:S2", "'geoQ':{'georel':'within','geometry':'Point','coordinates':'[1,2]','geoproperty':'*'}");
  COR_CHECK_STR(itemP->geoProperty, "*");
  itemP = add(cacheP, "urn:S3", "'geoQ':{'geoproperty':7,'coordinates':7,'geometry':7,'georel':7}");
  COR_CHECK_STR(itemP->geoProperty, "location");
  COR_CHECK(itemP->geoRel == NULL);
  itemP = add(cacheP, "urn:S4", "'geoQ':7,'temporalQ':{'timerel':'after'},'entities':7,'notificationTrigger':7,'watchedAttributes':[]");
  COR_CHECK(itemP->tqTimerel == NULL);
  COR_CHECK(itemP->watchedAttrsV == NULL);
  itemP = add(cacheP, "urn:S5", "'watchedAttributes':['@urn:ds:1','a@b','c']");      // no instance of an attribute
  COR_CHECK(itemP->watchedDsV == NULL);

  // The number of milliseconds is any number: no overflow, a very long one stays very long
  itemP = ldSubCacheItemAdd(cacheP, J("{'id':'urn:S6','notification':{'endpoint':{'uri':'http://a','cooldown':1e30,'timeout':1e30}}}"), NULL, LdFormatNone);
  itemP->lastFailure = 100;
  COR_CHECK(ldSubInCooldown(itemP, 200) == true);
  COR_CHECK(itemP->timeoutMs > 1000000);

  // A q parsed already is taken as it is
  LdQNode* qP = ldSubCacheItemLookup(cacheP, "urn:S1")->qExpr;
  COR_CHECK(qP == NULL);
  qP    = (LdQNode*) corAlloc(&cacheP->alloc, 1000);
  itemP = ldSubCacheItemAdd(cacheP, J("{'id':'urn:S7','q':'a','notification':{}}"), qP, LdFormatNone);
  COR_CHECK(itemP->qExpr == qP);

  ldSubCacheRelease(cacheP);
  testRequestEnd();
}



// TS 104-175 § 5.2.6.6.1, TS 104-176 § 6.2.4: what the receiverInfo says of the media type and the @context
COR_TEST(theReceiverInfo)
{
  testInit();

  LdSubCache*     cacheP = ldSubCacheCreate();
  LdSubCacheItem* itemP;
  char            json[1024];
  struct { const char* endpoint; int accept; const char* contextUrl; } v[] =
  {
    { "'receiverInfo':[7,{'key':1},{'key':'content-type','value':'application/ld+json'}]", CorMimeLdJson, "http://r/c" },
    { "'receiverInfo':[{'key':'Content-Type','value':'urn:ngsi-ld:request'}]",             CorMimeJson,   "http://r/c" },
    { "'accept':'application/json','receiverInfo':[{'key':'Content-Type','value':'application/ld+json'}]", CorMimeJson, "http://r/c" },
    { "'receiverInfo':7",                                                                  CorMimeJson,   "http://r/c" },
    { "'receiverInfo':[{'key':'Link','value':'<http://x/y>; rel=\\\"http://www.w3.org/ns/json-ld#context\\\"'}]", CorMimeJson, "http://x/y" },
    { "'receiverInfo':[{'key':'Link','value':'<http://x/y>; rel=\\\"next\\\"'}]",          CorMimeJson,   "http://r/c" },
    { "'receiverInfo':[{'key':'Link','value':'<>; json-ld#context'}]",                     CorMimeJson,   "http://r/c" },
    { "'receiverInfo':[{'key':'Link','value':'json-ld#context'}]",                         CorMimeJson,   "http://r/c" },
    { "'receiverInfo':[{'key':'Link','value':'<json-ld#context'}]",                        CorMimeJson,   "http://r/c" },
  };

  for (int i = 0; i < (int) (sizeof(v) / sizeof(v[0])); i++)
  {
    snprintf(json, sizeof(json), "{'id':'urn:S%d','_jcResolved':'http://r/c','notification':{'endpoint':{'uri':'http://a',%s}}}", i, v[i].endpoint);
    itemP = ldSubCacheItemAdd(cacheP, J(json), NULL, LdFormatNone);
    COR_CHECK_INT(itemP->endpointAccept, v[i].accept);
    COR_CHECK_STR(itemP->contextUrl, v[i].contextUrl);
  }

  // The subscription's own jsonldContext before the Link
  itemP = ldSubCacheItemAdd(cacheP, J("{'id':'urn:S','jsonldContext':'http://j/c','notification':{'endpoint':{'uri':'http://a',"
                                      "'receiverInfo':[{'key':'Link','value':'<http://x/y>; json-ld#context'}]}}}"), NULL, LdFormatNone);
  COR_CHECK_STR(itemP->contextUrl, "http://j/c");

  // An event has no headers: JSON-LD unless accept says otherwise
  itemP = ldSubCacheItemAdd(cacheP, J("{'id':'urn:S10','notification':{'endpoint':{'uri':'urn:ngsi-ld:self'}}}"), NULL, LdFormatNone);
  COR_CHECK_INT(itemP->endpointAccept, CorMimeLdJson);
  itemP = ldSubCacheItemAdd(cacheP, J("{'id':'urn:S11','notification':{'endpoint':{'uri':'urn:ngsi-ld:self','accept':'application/json'}}}"), NULL, LdFormatNone);
  COR_CHECK_INT(itemP->endpointAccept, CorMimeJson);

  ldSubCacheRelease(cacheP);
  testRequestEnd();
}



COR_TEST(theNgsiv2Members)
{
  testInit();

  LdSubCache*     cacheP = ldSubCacheCreate();
  LdSubCacheItem* itemP  = ldSubCacheItemAdd(cacheP, X(
    "{'id':'urn:S1','type':'Subscription','x-ngsiv2-notifyOn':'valueChange','x-ngsiv2-maxFailsLimit':3,'x-ngsiv2-jexlExpression':'a>1',"
    " 'entities':[{'x-ngsiv2-typePattern':'^Bu'},{'x-ngsiv2-typePattern':'('}],"
    " 'notification':{'format':'x-ngsiv2-normalized','attributes':['*','alterationType','dateCreated'],'x-ngsiv2-covered':true,'x-ngsiv2-onlyChangedAttrs':true,"
    "   'x-ngsiv2-metadata':['previousValue','actionType','other'],"
    "   'endpoint':{'uri':'http://a','x-ngsiv2-httpCustom':{'url':'x'},'x-ngsiv2-mqttCustom':{'url':'x'},'x-ngsiv2-kafkaCustom':{'url':'x'}}}}"),
    NULL, LdFormatUnset);

  COR_CHECK_INT(itemP->notifyOn, LdNotifyOnValueChange);
  COR_CHECK_INT(itemP->maxFailsLimit, 3);
  COR_CHECK_STR(itemP->v2JexlExpression, "a>1");
  COR_CHECK_INT(regexec(&itemP->entitySelectors->typePattern->regex, "Building", 0, NULL, 0), 0);
  COR_CHECK(itemP->entitySelectors->next->typePattern == NULL);
  COR_CHECK(ldFormatIsV2(itemP->format) == true);
  COR_CHECK_STR(itemP->notifAttrsV[0], "*");
  COR_CHECK(itemP->v2AlterationType == true);
  COR_CHECK(itemP->sysAttrs         == true);
  COR_CHECK(itemP->showChanges      == true);
  COR_CHECK(itemP->v2ActionType     == true);
  COR_CHECK(itemP->v2Covered        == true);
  COR_CHECK(itemP->onlyChangedAttrs == true);
  COR_CHECK_STR(itemP->v2MetadataV[2], "other");
  COR_CHECK(itemP->v2HttpCustom != NULL);
  COR_CHECK(itemP->v2MqttCustom != NULL);
  COR_CHECK(itemP->v2KafkaCustom != NULL);

  itemP = ldSubCacheItemAdd(cacheP, X("{'id':'urn:S2','notification':{'x-ngsiv2-metadata':['dateModified']}}"), NULL, LdFormatUnset);
  COR_CHECK(itemP->sysAttrs == true);
  COR_CHECK(itemP->v2ActionType == false);

  ldSubCacheRelease(cacheP);
  testRequestEnd();
}



COR_TEST(whatWasCountedBeforeARestart)
{
  testInit();

  LdSubCache*     cacheP = ldSubCacheCreate();
  LdSubCacheItem* itemP  = ldSubCacheItemAdd(cacheP, J(
    "{'id':'urn:S1','_subordinateRunNo':7,'_subordinates':[7,{},{'id':'urn:R1'},{'id':'urn:R2','regId':'urn:C1','runNo':3},{'id':'urn:R3','regId':'urn:C2'}],"
    " 'notification':{'timesSent':5,'timesFailed':2,'lastNotification':10,'lastSuccess':20,'lastFailure':30}}"), NULL, LdFormatNone);

  COR_CHECK_INT(itemP->timesSent, 5);
  COR_CHECK_INT(itemP->timesFailed, 2);
  COR_CHECK_INT(itemP->lastNotification, 10);
  COR_CHECK_INT(itemP->lastSuccess, 20);
  COR_CHECK_INT(itemP->lastFailure, 30);
  COR_CHECK_INT(itemP->lastFlushedSent, 5);
  COR_CHECK_INT(itemP->lastFlushedFailed, 2);
  COR_CHECK_INT(itemP->subordinateRunNo, 7);
  COR_CHECK_STR(itemP->subordinateP->remoteSubId, "urn:R2");
  COR_CHECK_STR(itemP->subordinateP->regId, "urn:C1");
  COR_CHECK_INT(itemP->subordinateP->runNo, 3);
  COR_CHECK_STR(itemP->subordinateP->next->remoteSubId, "urn:R3");
  COR_CHECK(itemP->subordinateP->next->next == NULL);
  COR_CHECK_STR(S(itemP->subTree), "{'id':'urn:S1','notification':{}}");

  // The times as text; what is no time, no number and no list
  itemP = ldSubCacheItemAdd(cacheP, J(
    "{'id':'urn:S2','_subordinateRunNo':'x','_subordinates':7,"
    " 'notification':{'timesSent':'x','lastNotification':'2023-11-14T22:13:20Z','lastSuccess':'2023-11-14T22:13:21Z','lastFailure':'2023-11-14T22:13:22Z'}}"),
    NULL, LdFormatNone);
  COR_CHECK_INT(itemP->timesSent, 0);
  COR_CHECK_INT(itemP->lastNotification, 1700000000000000000LL);
  COR_CHECK_INT(itemP->lastSuccess,      1700000001000000000LL);
  COR_CHECK_INT(itemP->lastFailure,      1700000002000000000LL);
  COR_CHECK_STR(S(itemP->subTree), "{'id':'urn:S2','notification':{}}");

  ldSubCacheRelease(cacheP);
  testRequestEnd();
}



COR_TEST(theRunStateSurvivesAPatch)
{
  testInit();

  LdSubCache*     cacheP = ldSubCacheCreate();
  LdSubCacheItem* oldP   = add(cacheP, "urn:S1", "");
  LdSubRunState   state;

  oldP->timesSent         = 10;
  oldP->lastFlushedSent   = 7;
  oldP->timesFailed       = 4;
  oldP->lastFlushedFailed = 3;
  oldP->lastNotification  = 100;
  oldP->lastSuccess       = 90;
  oldP->lastFailure       = 80;
  oldP->failsInARow       = 2;
  ldSubRunStateSave(oldP, &state);

  LdSubCacheItem* newP = add(cacheP, "urn:S1", "");
  newP->timesSent   = newP->lastFlushedSent   = 7;
  newP->timesFailed = newP->lastFlushedFailed = 3;
  newP->lastSuccess = 95;
  ldSubRunStateApply(newP, &state);
  COR_CHECK_INT(newP->timesSent, 10);
  COR_CHECK_INT(newP->lastFlushedSent, 7);
  COR_CHECK_INT(newP->timesFailed, 4);
  COR_CHECK_INT(newP->lastNotification, 100);
  COR_CHECK_INT(newP->lastSuccess, 95);
  COR_CHECK_INT(newP->lastFailure, 80);
  COR_CHECK_INT(newP->failsInARow, 2);

  // Stopped by its failures, set active: they count from 0
  state.status      = LdSubStatusStopped;
  newP->failsInARow = 0;
  ldSubRunStateApply(newP, &state);
  COR_CHECK_INT(newP->failsInARow, 0);

  ldSubCacheRelease(cacheP);
  testRequestEnd();
}



COR_TEST(theCooldown)
{
  LdSubCacheItem item;

  memset(&item, 0, sizeof(item));
  COR_CHECK(ldSubInCooldown(&item, 1000) == false);       // never failed

  item.lastFailure = 1000;
  COR_CHECK(ldSubInCooldown(&item, 1000) == false);       // the default: none

  item.cooldownNs = 500;
  COR_CHECK(ldSubInCooldown(&item, 1000) == true);
  COR_CHECK(ldSubInCooldown(&item, 1499) == true);
  COR_CHECK(ldSubInCooldown(&item, 1500) == false);
  COR_CHECK(ldSubInCooldown(&item, 900)  == true);        // a request that began before the failure

  item.modifiedAt = 1001;                                 // PATCHed since
  COR_CHECK(ldSubInCooldown(&item, 1100) == false);
  item.modifiedAt = 1000;
  COR_CHECK(ldSubInCooldown(&item, 1100) == true);

  item.cooldownNs     = 0;
  ldDefaultCooldownNs = 200;
  COR_CHECK(ldSubInCooldown(&item, 1199) == true);
  COR_CHECK(ldSubInCooldown(&item, 1200) == false);
}



COR_TEST(removedAndPinned)
{
  testInit();

  LdSubCache*     cacheP = ldSubCacheCreate();
  LdSubCacheItem* aP     = add(cacheP, "urn:S1", "'entities':[{'id':'urn:E1','type':'A'}]");
  LdSubCacheItem* bP     = add(cacheP, "urn:S2", "'entities':[{'type':'A'},{'type':'B|C'}]");
  LdSubCacheItem* cP     = add(cacheP, "urn:S3", "'entities':[{'idPattern':'x'}]");

  ldSubCacheItemPin(NULL);
  ldSubCacheItemUnpin(NULL);
  ldSubCacheItemPin(aP);
  ldSubCacheItemPin(bP);

  // Pinned: out of the list, and still whole
  COR_CHECK(ldSubCacheItemRemove(cacheP, "urn:S2") == true);
  COR_CHECK(ldSubCacheItemRemove(cacheP, "urn:S2") == false);
  COR_CHECK(ldSubCacheItemRemove(cacheP, "urn:S1") == true);
  COR_CHECK(ldSubCacheItemLookup(cacheP, "urn:S1") == NULL);
  COR_CHECK_STR(aP->subId, "urn:S1");
  COR_CHECK(cacheP->itemList == cP);
  COR_CHECK(cacheP->last == cP);

  // Nobody has it any more: gone with the next change, the one still pinned stays
  ldSubCacheItemUnpin(bP);
  LdSubCacheItem* dP = add(cacheP, "urn:S4", "");
  COR_CHECK(cacheP->retiredList == aP);
  COR_CHECK(aP->next == NULL);

  // The last one of the list removed: the next is added after its predecessor
  COR_CHECK(ldSubCacheItemRemove(cacheP, "urn:S4") == true);
  COR_CHECK(cacheP->last == cP);
  dP = add(cacheP, "urn:S5", "");
  COR_CHECK(cP->next == dP);
  COR_CHECK_INT(cacheP->itemCount, 2);

  ldSubCacheItemRemove(cacheP, "urn:S3");
  ldSubCacheItemRemove(cacheP, "urn:S5");
  COR_CHECK(cacheP->itemList == NULL);
  COR_CHECK(cacheP->last == NULL);
  COR_CHECK(cacheP->always == NULL);

  ldSubCacheRelease(cacheP);                              // the pinned one too
  testRequestEnd();
}



// -----------------------------------------------------------------------------
//
// selected - does one of the subscription's selectors select the entity? The definition (TS 104-175 § 5.2.6.6.3), one by one
//
static bool selected(LdSubCacheItem* itemP, const char* entityId, CorNode* typeP)
{
  if (itemP->entitySelectors == NULL)
    return true;

  for (LdSubEntitySelector* selP = itemP->entitySelectors; selP != NULL; selP = selP->next)
  {
    if ((selP->typeExpr != NULL) && (ldEntityMatchType(typeP, selP->typeExpr) == false))
      continue;
    if ((selP->id != NULL) && (strcmp(selP->id, entityId) != 0))
      continue;
    if ((selP->id == NULL) && (selP->idPatternList != NULL) && (regexec(&selP->idPatternList->regex, entityId, 0, NULL, 0) != 0))
      continue;
    return true;
  }

  return false;
}



COR_TEST(theCandidatesAreAllThatCanMatch)
{
  testInit();

  LdSubCache* cacheP    = ldSubCacheCreate();
  const char* selectorV[] =
  {
    "{'type':'A'}", "{'type':'B'}", "{'type':'A|B'}", "{'type':'A&B'}", "{'type':'(A|B)&C'}", "{'type':'A','idPattern':'1$'}", "{'type':'A','idPattern':'2$'}",
    "{'type':'*'}", "{'type':'B','id':'urn:E1'}", "{'type':'A','id':'urn:E2'}", "{'type':'C|A|C'}", "{'idPattern':'^urn'}", "{'type':'*','id':'urn:E3'}"
  };
  const char* typeV[]   = { "'A'", "'B'", "'C'", "['A','B']", "['A','B','C']", "['B','C']", "['A','A']", "'D'", "[]", "7", "['A',7]" };
  int         selectorN = sizeof(selectorV) / sizeof(selectorV[0]);
  int         typeN     = sizeof(typeV) / sizeof(typeV[0]);
  unsigned    seed      = 7;
  int         wrong     = 0;
  int         matches   = 0;
  int         fewer     = 0;

  for (int i = 0; i < 400; i++)
  {
    char id[32];
    char members[1024];
    int  len = snprintf(members, sizeof(members), "'entities':[");
    int  n   = rand_r(&seed) % 8;

    for (int s = 0; s < n; s++)
      len += snprintf(&members[len], sizeof(members) - len, "%s%s", (s > 0) ? "," : "", selectorV[rand_r(&seed) % selectorN]);
    snprintf(&members[len], sizeof(members) - len, "]");
    snprintf(id, sizeof(id), "urn:S%d", i);
    add(cacheP, id, (n == 0) ? "" : members);

    if ((i % 3) == 2)                                     // some of them removed again
    {
      snprintf(id, sizeof(id), "urn:S%d", (int) (rand_r(&seed) % (i + 1)));
      ldSubCacheItemRemove(cacheP, id);
    }

    char     entityId[16];
    CorNode* typeP = J(typeV[rand_r(&seed) % typeN]);
    snprintf(entityId, sizeof(entityId), "urn:E%d", (int) (rand_r(&seed) % 4));

    LdSubCacheItem** vP;
    int              candN = ldSubCacheCandidates(cacheP, entityId, typeP, &corRest.kalloc, &vP);
    int              c     = 0;

    fewer += cacheP->itemCount - candN;
    for (LdSubCacheItem* itemP = cacheP->itemList; itemP != NULL; itemP = itemP->next)
    {
      bool candidate = (c < candN) && (vP[c] == itemP);   // in the list's order, each once

      if (candidate == true)
        ++c;
      if (selected(itemP, entityId, typeP) == true)
      {
        ++matches;
        if (candidate == false)
          ++wrong;
      }
    }
    if (c != candN)
      ++wrong;
  }

  COR_CHECK_INT(wrong, 0);
  COR_CHECK(matches > 1000);
  COR_CHECK(fewer > 1000);

  // Without an id, every subscription; without a type, those that ask for none
  LdSubCacheItem** vP;
  COR_CHECK_INT(ldSubCacheCandidates(cacheP, NULL, NULL, &corRest.kalloc, &vP), cacheP->itemCount);
  COR_CHECK(vP[0] == cacheP->itemList);
  COR_CHECK(ldSubCacheCandidates(cacheP, "urn:E1", NULL, &corRest.kalloc, &vP) < cacheP->itemCount);
  COR_CHECK_INT(ldSubCacheCandidates(NULL, "urn:E1", NULL, &corRest.kalloc, &vP), 0);

  ldSubCacheRelease(cacheP);
  testRequestEnd();
}



// A subscription whose selectors have the same type is a candidate once: one slot of the answer's
COR_TEST(selectorsOfTheSameType)
{
  testInit();

  LdSubCache*      cacheP = ldSubCacheCreate();
  LdSubCacheItem*  itemP  = add(cacheP, "urn:S1", "'entities':[{'type':'A','idPattern':'1'},{'type':'A','idPattern':'2'},{'type':'A','idPattern':'3'},"
                                                  "{'type':'A','idPattern':'4'},{'type':'A|A|A'},{'type':'A','id':'urn:E1'},{'type':'B','id':'urn:E1'}]");
  LdSubCacheItem** vP;
  int              entryN = 0;

  for (int b = 0; b < LD_SUB_INDEX_BUCKETS; b++)
  {
    for (LdSubIndexEntry* entryP = cacheP->indexV[b]; entryP != NULL; entryP = entryP->next)
      ++entryN;
  }
  COR_CHECK_INT(entryN, 2);                               // "type A" and "id urn:E1"

  COR_CHECK_INT(ldSubCacheCandidates(cacheP, "urn:E1", J("'A'"), &corRest.kalloc, &vP), 1);
  COR_CHECK(vP[0] == itemP);

  ldSubCacheItemRemove(cacheP, "urn:S1");
  COR_CHECK_INT(ldSubCacheCandidates(cacheP, "urn:E1", J("'A'"), &corRest.kalloc, &vP), 0);

  ldSubCacheRelease(cacheP);
  testRequestEnd();
}



// -----------------------------------------------------------------------------
//
// Readers with writers
//
static LdSubCache* sharedP;
static int         bad;
static bool        stop;

static void* reader(void* vP)
{
  (void) vP;
  testRequest();

  CorNode* typeP = J("'A'");

  while (__atomic_load_n(&stop, __ATOMIC_SEQ_CST) == false)
  {
    LdSubCacheItem** candV;
    LdSubCacheItem*  pinV[64];
    int              pinN = 0;

    ldSubCacheRdLock(sharedP);
    int n = ldSubCacheCandidates(sharedP, "urn:E1", typeP, &corRest.kalloc, &candV);
    for (int i = 0; (i < n) && (pinN < 64); i++)
    {
      ldSubCacheItemPin(candV[i]);
      pinV[pinN++] = candV[i];
    }
    ldSubCacheUnlock(sharedP);

    for (int i = 0; i < pinN; i++)
    {
      if ((strncmp(pinV[i]->subId, "urn:S", 5) != 0) || (strcmp(pinV[i]->endpointUri, "http://a.b/c") != 0))
        __atomic_add_fetch(&bad, 1, __ATOMIC_SEQ_CST);
      ldSubCacheItemUnpin(pinV[i]);
    }
    corAllocBufferReset(&corRest.kalloc, true);
    typeP = J("'A'");
    usleep(100);                                                        // the lock prefers readers: a writer needs a gap
  }

  testRequestEnd();
  return NULL;
}

COR_TEST(readersWithAWriter)
{
  pthread_t tidV[4];

  testInit();
  sharedP = ldSubCacheCreate();

  for (int i = 0; i < 4; i++)
    pthread_create(&tidV[i], NULL, reader, NULL);

  for (int i = 0; i < 500; i++)
  {
    char id[32];

    snprintf(id, sizeof(id), "urn:S%d", i % 20);
    ldSubCacheWrLock(sharedP);
    ldSubCacheItemRemove(sharedP, id);
    add(sharedP, id, "'entities':[{'type':'A'},{'type':'A','idPattern':'x'}]");
    ldSubCacheUnlock(sharedP);
    if ((i % 100) == 0)
      corAllocBufferReset(&corRest.kalloc, true);
  }

  __atomic_store_n(&stop, true, __ATOMIC_SEQ_CST);
  for (int i = 0; i < 4; i++)
    pthread_join(tidV[i], NULL);

  COR_CHECK_INT(bad, 0);
  COR_CHECK_INT(sharedP->itemCount, 20);

  add(sharedP, "urn:S99", "");                            // every retired one freed by the next change
  COR_CHECK(sharedP->retiredList == NULL);

  ldSubCacheRelease(sharedP);
  testRequestEnd();
}



#if defined(__linux__)    // mocks
//
// No memory for the index: the subscription is a candidate of every entity, or it is refused - never silently not found
//
static __thread int mallocsLeft;
static __thread bool mallocOneFails;                             // the one after mallocsLeft - or all from there on
static void* mallocSome(size_t size)
{
  int left = mallocsLeft--;

  return ((left > 0) || ((mallocOneFails == true) && (left < 0))) ? __real_malloc(size) : NULL;
}

COR_TEST(noMemoryForTheIndex)
{
  testRequest();

  int refused = 0;
  int always  = 0;

  for (int ix = 0; ix < 80; ix++)
  {
    LdSubCache* cacheP = ldSubCacheCreate();
    CorNode*    subP   = J("{'id':'urn:S1','type':'Subscription','entities':[{'type':'A'},{'type':'B'},{'id':'urn:E1','type':'C'}],"
                           "'notification':{'endpoint':{'uri':'http://x.org'}}}");

    mallocsLeft    = ix / 2;
    mallocOneFails = (ix % 2 == 0);
    mallocMock     = mallocSome;
    LdSubCacheItem* itemP = ldSubCacheItemAdd(cacheP, subP, NULL, LdFormatUnset);
    mallocMock  = NULL;

    LdSubCacheItem** vP;

    if (itemP == NULL)
    {
      refused += 1;
      COR_CHECK_INT(cacheP->itemCount, 0);
      COR_CHECK_INT(ldSubCacheCandidates(cacheP, "urn:E1", J("'A'"), &corRest.kalloc, &vP), 0);
    }
    else
    {
      always += (cacheP->always != NULL) ? 1 : 0;
      COR_CHECK_INT(ldSubCacheCandidates(cacheP, "urn:E1", J("'X'"), &corRest.kalloc, &vP), 1);
      COR_CHECK_INT(ldSubCacheCandidates(cacheP, "urn:E2", J("['A','B']"), &corRest.kalloc, &vP), 1);
      ldSubCacheItemRemove(cacheP, "urn:S1");
      COR_CHECK_INT(ldSubCacheCandidates(cacheP, "urn:E1", J("['A','B']"), &corRest.kalloc, &vP), 0);
    }

    ldSubCacheRelease(cacheP);
  }

  COR_CHECK(refused > 0);
  COR_CHECK(always  > 0);
  testRequestEnd();
}



//
// Any one allocation of the item failing: it is refused, or has every selector, each with its type - without the type, or
// without one of the selectors, it would be notified of what it did not ask for
//
static void* callocSome(size_t n, size_t size)
{
  int left = mallocsLeft--;

  return ((left > 0) || (left < 0)) ? __real_calloc(n, size) : NULL;
}

COR_TEST(allSelectorsOrRefused)
{
  testRequest();

  int refused = 0;
  int whole   = 0;

  for (int ix = 0; ix < 60; ix++)
  {
    LdSubCache* cacheP = ldSubCacheCreate();
    CorNode*    subP   = J("{'id':'urn:S1','type':'Subscription','entities':[{'type':'A'},{'type':'(B;C)|D'},{'id':'urn:E1','type':'C'}],"
                           "'notification':{'endpoint':{'uri':'http://x.org'}}}");

    mallocsLeft    = ix;
    mallocOneFails = true;
    mallocMock     = mallocSome;
    callocMock     = callocSome;
    LdSubCacheItem* itemP = ldSubCacheItemAdd(cacheP, subP, NULL, LdFormatUnset);
    mallocMock     = NULL;
    callocMock     = NULL;

    if (itemP == NULL)
      refused += 1;
    else
    {
      int n = 0;

      for (LdSubEntitySelector* esP = itemP->entitySelectors; esP != NULL; esP = esP->next)
        n += (esP->typeExpr != NULL) ? 1 : 0;
      COR_CHECK_INT(n, 3);
      COR_CHECK_STR(itemP->subId, "urn:S1");
      whole += 1;
    }

    ldSubCacheRelease(cacheP);
  }

  COR_CHECK(refused > 10);
  COR_CHECK(whole   > 0);
  testRequestEnd();
}



static void* noCalloc(size_t n, size_t size)
{
  (void) n;
  (void) size;
  return NULL;
}

COR_TEST(noMemoryForACache)
{
  callocMock = noCalloc;
  LdSubCache* cacheP = ldSubCacheCreate();
  callocMock = NULL;

  COR_CHECK(cacheP == NULL);
  ldSubCacheRdLock(NULL);
  ldSubCacheWrLock(NULL);
  ldSubCacheUnlock(NULL);
}
#endif  // mocks
