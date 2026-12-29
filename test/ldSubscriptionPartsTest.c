//
// FILE            ldSubscriptionPartsTest.c
//
// AUTHOR          Ken Zangelin
//
// Copyright 2026 Seamware
// SPDX-License-Identifier: Apache-2.0
//
// ldSubStatus.c, ldRequestSubstitute.c, ldSubscriptionCompactQ.c, ldRegSubMerge.c, ldSubscriptionCounters.c
//
#include "corNgsild/LdSubStatus.h"                       // ldSubStatusFromString
#include "corNgsild/ldRequestSubstitute.h"               // ldRequestSubstitute
#include "corNgsild/ldSubscriptionCompactQ.h"            // ldSubscriptionCompactQ
#include "corNgsild/ldSubscriptionCounters.h"            // ldSubscriptionCountersInject
#include "corNgsild/ldRegSubMerge.h"                     // ldRegSubMerge
#include "corNgsild/ldQParse.h"                          // ldQParse

#include "testNgsild.C.h"                                // testInit, J, S



COR_TEST(statusNames)
{
  COR_CHECK_INT(ldSubStatusFromString(NULL),      LdSubStatusActive);
  COR_CHECK_INT(ldSubStatusFromString("active"),  LdSubStatusActive);
  COR_CHECK_INT(ldSubStatusFromString("paused"),  LdSubStatusPaused);
  COR_CHECK_INT(ldSubStatusFromString("expired"), LdSubStatusExpired);
  COR_CHECK_INT(ldSubStatusFromString("stopped"), LdSubStatusStopped);
  COR_CHECK_INT(ldSubStatusFromString("other"),   LdSubStatusActive);

  COR_CHECK_STR(ldSubStatusToString(LdSubStatusActive),  "active");
  COR_CHECK_STR(ldSubStatusToString(LdSubStatusPaused),  "paused");
  COR_CHECK_STR(ldSubStatusToString(LdSubStatusExpired), "expired");
  COR_CHECK_STR(ldSubStatusToString(LdSubStatusStopped), "stopped");
  COR_CHECK_STR(ldSubStatusToString((LdSubStatus) 99),   "active");
}



//
// receiverInfo's "urn:ngsi-ld:request": the value of the header in the request that triggers the notification
//
COR_TEST(headerFromTheRequest)
{
  testInit();

  corRest.in.httpHeaderV[0].key   = (char*) "Authorization";
  corRest.in.httpHeaderV[0].value = (char*) "Bearer x";
  corRest.in.httpHeaderV[1].key   = NULL;
  corRest.in.httpHeaderV[2].key   = (char*) "X-Trace";
  corRest.in.httpHeaderV[2].value = (char*) "17";
  corRest.in.httpHeaderCount      = 3;

  COR_CHECK_STR(ldRequestSubstitute("Authorization", "fixed"),               "fixed");
  COR_CHECK_STR(ldRequestSubstitute("authorization", "urn:ngsi-ld:request"), "Bearer x");
  COR_CHECK_STR(ldRequestSubstitute("X-TRACE",       "urn:ngsi-ld:request"), "17");
  COR_CHECK_STR(ldRequestSubstitute("X-Other",       "urn:ngsi-ld:request"), NULL);
  COR_CHECK_STR(ldRequestSubstitute(NULL,            "urn:ngsi-ld:request"), NULL);
  COR_CHECK_STR(ldRequestSubstitute("X-Trace",       NULL),                  NULL);
}



COR_TEST(qInTheReadersTerms)
{
  testInit();
  testContext();

  CorNode* subP = J("{'id':'urn:S1','q':'https%3A%2F%2Fexample.org%2Ftemperature>20'}");
  LdQNode* qP   = ldQParse((char*) corAllocStrdup(&corRest.kalloc, "temperature>20"), &corRest.kalloc);

  ldSubscriptionCompactQ(subP, NULL, corNgsild.contextP, &corRest.kalloc);
  COR_CHECK_STR(V(subP, "q"), "https%3A%2F%2Fexample.org%2Ftemperature>20");

  ldSubscriptionCompactQ(subP, qP, corNgsild.contextP, &corRest.kalloc);
  COR_CHECK_STR(V(subP, "q"), "temperature>20");

  CorNode* noQ = J("{'id':'urn:S1'}");
  ldSubscriptionCompactQ(noQ, qP, corNgsild.contextP, &corRest.kalloc);
  COR_CHECK_STR(S(noQ), "{'id':'urn:S1'}");

  CorNode* badQ = J("{'q':7}");
  ldSubscriptionCompactQ(badQ, qP, corNgsild.contextP, &corRest.kalloc);
  COR_CHECK_STR(S(badQ), "{'q':7}");
}



static const char* merged(const char* target, const char* fragment)
{
  CorNode* targetP = J(target);

  ldRegSubMerge(targetP, J(fragment), &corRest.kalloc);
  return S(targetP);
}



//
// TS 104-175 8.4.2 - Partial Update Patch Behaviour: the first level only, in place; NGSI-LD Null deletes
//
COR_TEST(partialUpdate)
{
  testInit();

  const char* sub = "{'id':'urn:S1','type':'Subscription','description':'d','notification':{'format':'concise','endpoint':{'uri':'http://a'}},'q':'x'}";

  COR_CHECK_STR(merged(sub, "{'description':'e'}"),
                "{'id':'urn:S1','type':'Subscription','description':'e','notification':{'format':'concise','endpoint':{'uri':'http://a'}},'q':'x'}");

  // An object is replaced whole
  COR_CHECK_STR(merged(sub, "{'notification':{'endpoint':{'uri':'http://b'}}}"),
                "{'id':'urn:S1','type':'Subscription','description':'d','notification':{'endpoint':{'uri':'http://b'}},'q':'x'}");

  // New at the end, the null marker deletes - one that is not there: nothing
  COR_CHECK_STR(merged(sub, "{'throttling':5,'q':'urn:ngsi-ld:null','description':null,'scopeQ':'urn:ngsi-ld:null'}"),
                "{'id':'urn:S1','type':'Subscription','notification':{'format':'concise','endpoint':{'uri':'http://a'}},'throttling':5}");

  // id and type stay
  COR_CHECK_STR(merged("{'id':'urn:S1','type':'Subscription'}", "{'id':'urn:S2','type':'X'}"), "{'id':'urn:S1','type':'Subscription'}");

  ldRegSubMerge(NULL, J("{}"), &corRest.kalloc);
  ldRegSubMerge(J("{}"), NULL, &corRest.kalloc);

  CorNode* noName = J("{'a':1}");
  noName->value.head->name = NULL;
  CorNode* targetP = J("{'b':1}");
  ldRegSubMerge(targetP, noName, &corRest.kalloc);
  COR_CHECK_STR(S(targetP), "{'b':1}");
}



//
// The fragment lives in the request, the target in the cache: what is merged is copied
//
COR_TEST(partialUpdateCopies)
{
  testInit();

  CorNode* targetP   = J("{'a':1}");
  CorNode* fragmentP = J("{'b':{'c':'text'}}");

  ldRegSubMerge(targetP, fragmentP, &corRest.kalloc);
  M(fragmentP, "b|c")->value.s = (char*) "changed";
  COR_CHECK_STR(S(targetP), "{'a':1,'b':{'c':'text'}}");
}



#define T1 1700000000000000000LL                         // 2023-11-14T22:13:20Z
#define T2 1700000001500000000LL

static const char* counted(LdSubCacheItem* itemP, const char* sub)
{
  CorNode* subP = J(sub);

  ldSubscriptionCountersInject(subP, itemP);
  return S(subP);
}

static const char* pernotCounted(LdPernotItem* itemP, const char* sub)
{
  CorNode* subP = J(sub);

  ldPernotCountersInject(subP, itemP);
  return S(subP);
}

#define SUB       "{'id':'urn:S1','notification':{'format':'concise'}}"
#define SUB_STALE "{'id':'urn:S1','notification':{'timesSent':4,'timesFailed':1,'format':'concise','lastNotification':1,'lastSuccess':1,'lastFailure':1,'status':'ok'}}"



//
// TS 104-175 5.2.6.7.3, the output only members: timesSent and timesFailed greater than 0, the status of the last attempt
//
COR_TEST(notificationCounters)
{
  testInit();

  LdSubCacheItem item = { .status = LdSubStatusActive };
  LdPernotItem   pernot;

  memset(&pernot, 0, sizeof(pernot));

  ldSubscriptionCountersInject(NULL, &item);
  ldPernotCountersInject(NULL, &pernot);
  COR_CHECK_STR(counted(NULL, SUB), SUB);
  COR_CHECK_STR(pernotCounted(NULL, SUB), SUB);

  // Never notified: no counters, the stored ones are gone too
  COR_CHECK_STR(counted(&item, SUB),              SUB);
  COR_CHECK_STR(counted(&item, SUB_STALE),        SUB);
  COR_CHECK_STR(pernotCounted(&pernot, SUB_STALE), SUB);

  item.timesSent   = pernot.timesSent        = 3;
  item.lastSuccess = item.lastNotification   = T1;
  pernot.lastSuccess = pernot.lastNotification = T1;

  const char* ok = "{'id':'urn:S1','notification':{'format':'concise','timesSent':3,'lastNotification':'2023-11-14T22:13:20Z','lastSuccess':'2023-11-14T22:13:20Z','status':'ok'}}";
  COR_CHECK_STR(counted(&item, SUB_STALE), ok);
  COR_CHECK_STR(pernotCounted(&pernot, SUB_STALE), ok);

  item.timesFailed = pernot.timesFailed = 1;
  item.lastFailure = item.lastNotification     = T2;
  pernot.lastFailure = pernot.lastNotification = T2;

  const char* failed = "{'id':'urn:S1','notification':{'format':'concise','timesSent':3,'timesFailed':1,'lastNotification':'2023-11-14T22:13:21.500Z',"
                       "'lastSuccess':'2023-11-14T22:13:20Z','lastFailure':'2023-11-14T22:13:21.500Z','status':'failed'}}";
  COR_CHECK_STR(counted(&item, SUB_STALE), failed);
  COR_CHECK_STR(pernotCounted(&pernot, SUB_STALE), failed);

  // No notification object to put them in
  COR_CHECK_STR(counted(&item, "{'id':'urn:S1'}"),                  "{'id':'urn:S1'}");
  COR_CHECK_STR(counted(&item, "{'id':'urn:S1','notification':1}"), "{'id':'urn:S1','notification':1}");
  COR_CHECK_STR(pernotCounted(&pernot, "{'id':'urn:S1'}"),          "{'id':'urn:S1'}");
}



COR_TEST(stoppedInThisRun)
{
  testInit();

  LdSubCacheItem item = { .status = LdSubStatusStopped };

  COR_CHECK_STR(counted(&item, "{'id':'urn:S1','isActive':true,'status':'active'}"), "{'id':'urn:S1','isActive':false,'status':'stopped'}");
  COR_CHECK_STR(counted(&item, "{'id':'urn:S1'}"),                                   "{'id':'urn:S1','isActive':false,'status':'stopped'}");

  item.status = LdSubStatusPaused;                       // by the client: the document says it
  COR_CHECK_STR(counted(&item, "{'id':'urn:S1'}"), "{'id':'urn:S1'}");
  item.oneshot = true;
  COR_CHECK_STR(counted(&item, "{'id':'urn:S1'}"), "{'id':'urn:S1','isActive':false,'status':'paused'}");
}
