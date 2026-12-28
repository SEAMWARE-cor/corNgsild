//
// FILE            ldNotifyHooksTest.c
//
// AUTHOR          Ken Zangelin
//
// Copyright 2026 Seamware
// SPDX-License-Identifier: Apache-2.0
//
// The application's hooks around a notification: ldNotifyStatsHook.c, ldNotifyEntityRead.c, ldNotifyStream.c
//
#include "corNgsild/ldNotifyStatsHook.h"                 // ldNotifyStatsHookSet
#include "corNgsild/ldNotifyEntityRead.h"                // ldNotifyEntityReadSet
#include "corNgsild/ldNotifyStream.h"                    // ldNotifyStreamSet

#include "testNgsild.C.h"                                // testInit, J, S



static int statsV[2][2];

static void statsHook(bool csrSub, bool success)
{
  statsV[csrSub ? 1 : 0][success ? 1 : 0]++;
}



COR_TEST(statsHookCountsPerKind)
{
  ldNotifyStatsHookInvoke(false, true);                  // none set: nothing

  ldNotifyStatsHookSet(statsHook);
  ldNotifyStatsHookInvoke(false, true);
  ldNotifyStatsHookInvoke(true,  true);
  ldNotifyStatsHookInvoke(true,  false);

  COR_CHECK_INT(statsV[0][0], 0);
  COR_CHECK_INT(statsV[0][1], 1);
  COR_CHECK_INT(statsV[1][0], 1);
  COR_CHECK_INT(statsV[1][1], 1);

  ldNotifyStatsHookSet(NULL);
  ldNotifyStatsHookInvoke(true, false);
  COR_CHECK_INT(statsV[1][0], 1);
}



static void* readTenantP;

static CorNode* entityRead(void* tenantP, const char* entityId, void* allocP)
{
  readTenantP = tenantP;

  if (strcmp(entityId, "urn:ngsi-ld:Building:1") != 0)
    return NULL;

  return J("{'id':'urn:ngsi-ld:Building:1','type':'https://example.org/Building','createdAt':1700000000000000000,'modifiedAt':1700000000000000000,"
           "'https://example.org/name':{'@none':{'type':'Property','value':'Main','createdAt':1700000000000000000,'modifiedAt':1700000000000000000}}}");
}



//
// The entity as the API shows it: normalized, without the system attributes (TS 104-175 5.2.4: only when asked for)
//
COR_TEST(entityReadGivesTheApiForm)
{
  int tenant;

  testInit();

  COR_CHECK(ldNotifyEntityRead("urn:ngsi-ld:Building:1") == NULL);         // no reader yet

  ldNotifyEntityReadSet(entityRead);
  corNgsild.tenantP = &tenant;

  COR_CHECK(ldNotifyEntityRead(NULL) == NULL);
  COR_CHECK(ldNotifyEntityRead("")   == NULL);
  COR_CHECK(ldNotifyEntityRead("urn:ngsi-ld:Building:2") == NULL);
  COR_CHECK(readTenantP == &tenant);
  COR_CHECK_STR(S(ldNotifyEntityRead("urn:ngsi-ld:Building:1")),
                "{'id':'urn:ngsi-ld:Building:1','type':'https://example.org/Building','https://example.org/name':{'type':'Property','value':'Main'}}");
}



static int  putN;
static bool putKeeps = true;

static bool streamPut(void* tenantP, const char* subId, bool csrSub, const char* json)
{
  putN++;
  COR_CHECK_STR(subId, "urn:ngsi-ld:Subscription:1");
  COR_CHECK_STR(json, "{}");
  return putKeeps;
}



COR_TEST(eventStreamCountsWhenWritten)
{
  LdSubCacheItem item = { .subId = (char*) "urn:ngsi-ld:Subscription:1" };

  COR_CHECK(ldNotifyIsEventStream("urn:ngsi-ld:self") == true);
  COR_CHECK(ldNotifyIsEventStream("urn:ngsi-ld:sel")  == false);
  COR_CHECK(ldNotifyIsEventStream(NULL)               == false);

  COR_CHECK(ldNotifyStreamOn() == false);
  COR_CHECK(ldNotifyStreamHand(NULL, item.subId, false, "{}") == false);

  ldNotifyStatsHookSet(statsHook);
  ldNotifyStreamSet(streamPut);
  COR_CHECK(ldNotifyStreamOn() == true);

  //
  // Kept by the stream: not counted before it is written
  //
  ldNotifyStreamPut(&item, false, "{}", 17);
  COR_CHECK_INT(putN, 1);
  COR_CHECK_INT(item.timesSent, 0);

  //
  // Not kept: a failure
  //
  putKeeps = false;
  ldNotifyStreamPut(&item, true, "{}", 17);
  COR_CHECK_INT(item.timesSent, 1);
  COR_CHECK_INT(item.timesFailed, 1);
  COR_CHECK_INT(item.lastNotification, 17);
  COR_CHECK_INT(item.lastFailure, 17);
  COR_CHECK_INT(item.lastSuccess, 0);
  COR_CHECK_INT(statsV[1][0], 1);
}



COR_TEST(eventStreamSentCountsInTheCache)
{
  testInit();

  LdSubCache*     cacheP = ldSubCacheCreate();
  LdSubCacheItem* itemP  = ldSubCacheItemAdd(cacheP, J("{'id':'urn:S1','notification':{'endpoint':{'uri':'urn:ngsi-ld:self'}}}"), NULL, LdFormatUnset);

  ldNotifyStatsHookSet(statsHook);
  ldNotifyStreamSent(NULL,   "urn:S1", false, 1, 18);
  ldNotifyStreamSent(cacheP, "urn:S1", false, 0, 18);
  COR_CHECK_INT(itemP->timesSent, 0);

  ldNotifyStreamSent(cacheP, "urn:S1", false, 3, 18);
  COR_CHECK_INT(itemP->timesSent, 3);
  COR_CHECK_INT(itemP->timesFailed, 0);
  COR_CHECK_INT(itemP->lastNotification, 18);
  COR_CHECK_INT(itemP->lastSuccess, 18);
  COR_CHECK_INT(statsV[0][1], 3);

  ldNotifyStreamSent(cacheP, "urn:S2", true, 1, 19);     // the subscription is gone: the application's count alone
  COR_CHECK_INT(itemP->timesSent, 3);
  COR_CHECK_INT(statsV[1][1], 1);

  ldSubCacheRelease(cacheP);
}
