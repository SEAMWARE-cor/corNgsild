//
// FILE            ldSnapshotTest.c
//
// AUTHOR          Ken Zangelin
//
// Copyright 2026 Seamware
// SPDX-License-Identifier: Apache-2.0
//
// ldSnapshotCache.c, ldSnapshotNotify.c
//
#include "corNgsild/LdSnapshotCache.h"                   // ldSnapshotCacheCreate
#include "corNgsild/ldSnapshotNotify.h"                  // ldSnapshotNotify

#include "testNgsild.C.h"                                // testInit, J, TestPeer
#include "mocks.h"                                       // callocMock



static int destroyed;

static void destroy(LdSnapshotCacheItem* itemP)
{
  __atomic_add_fetch(&destroyed, 1, __ATOMIC_SEQ_CST);
}



COR_TEST(aSnapshotIsInTheCacheOnce)
{
  testInit();

  LdSnapshotCache* cacheP = ldSnapshotCacheCreate();

  COR_CHECK(ldSnapshotCacheItemAdd(NULL, J("{'id':'urn:N1'}")) == NULL);
  COR_CHECK(ldSnapshotCacheItemAdd(cacheP, NULL)               == NULL);
  COR_CHECK(ldSnapshotCacheItemAdd(cacheP, J("{}"))            == NULL);
  COR_CHECK(ldSnapshotCacheItemAdd(cacheP, J("{'id':7}"))      == NULL);

  LdSnapshotCacheItem* aP = ldSnapshotCacheItemAdd(cacheP, J("{'id':'urn:N1'}"));
  LdSnapshotCacheItem* bP = ldSnapshotCacheItemAdd(cacheP, J("{'id':'urn:N2','snapshotPriority':9}"));
  LdSnapshotCacheItem* cP = ldSnapshotCacheItemAdd(cacheP, J("{'id':'urn:N3','snapshotPriority':3.5}"));
  LdSnapshotCacheItem* dP = ldSnapshotCacheItemAdd(cacheP, J("{'id':'urn:N5','snapshotPriority':'x'}"));

  COR_CHECK(ldSnapshotCacheItemAdd(cacheP, J("{'id':'urn:N1'}")) == NULL);
  COR_CHECK_INT(cacheP->count, 4);

  // TS 104-175 5.2.6.5.4: the initial status "preparing", the default priority 5, lastUsedAt set at creation
  COR_CHECK_STR(aP->id, "urn:N1");
  COR_CHECK_INT(aP->status, LdSnapshotPreparing);
  COR_CHECK_INT(aP->priority, 5);
  COR_CHECK_INT(bP->priority, 9);
  COR_CHECK_INT(cP->priority, 3);
  COR_CHECK_INT(dP->priority, 5);
  COR_CHECK_INT(aP->createdAt, corRest.requestStartTime);
  COR_CHECK_INT(aP->modifiedAt, corRest.requestStartTime);
  COR_CHECK_INT(aP->lastUsedAt, corRest.requestStartTime);
  COR_CHECK(aP->expiresAt > aP->createdAt);
  COR_CHECK_INT(aP->snapSeq, 0);
  COR_CHECK_INT(bP->snapSeq, 1);
  COR_CHECK_INT(cP->snapSeq, 2);

  COR_CHECK(ldSnapshotCacheItemLookup(cacheP, "urn:N2") == bP);
  COR_CHECK(ldSnapshotCacheItemLookup(cacheP, "urn:N4") == NULL);
  COR_CHECK(ldSnapshotCacheItemLookup(NULL,   "urn:N2") == NULL);
  COR_CHECK(ldSnapshotCacheItemLookup(cacheP, NULL)     == NULL);

  ldSnapshotCacheItemUnpin(aP);                          // the pins of the creators
  ldSnapshotCacheItemUnpin(bP);
  ldSnapshotCacheItemUnpin(cP);
  ldSnapshotCacheItemUnpin(dP);
  ldSnapshotCacheItemUnpin(NULL);
  ldSnapshotCacheItemPin(NULL);

  COR_CHECK(ldSnapshotCacheItemDelete(NULL, "urn:N1")   == false);
  COR_CHECK(ldSnapshotCacheItemDelete(cacheP, NULL)     == false);
  COR_CHECK(ldSnapshotCacheItemDelete(cacheP, "urn:N4") == false);
  COR_CHECK(ldSnapshotCacheItemDelete(cacheP, "urn:N2") == true);     // in the middle
  COR_CHECK(ldSnapshotCacheItemDelete(cacheP, "urn:N2") == false);
  COR_CHECK(ldSnapshotCacheItemDelete(cacheP, "urn:N5") == true);     // the head
  COR_CHECK(ldSnapshotCacheItemDelete(cacheP, "urn:N3") == true);
  COR_CHECK(ldSnapshotCacheItemDelete(cacheP, "urn:N1") == true);
  COR_CHECK_INT(cacheP->count, 0);

  ldSnapshotCacheRdLock(NULL);
  ldSnapshotCacheWrLock(NULL);
  ldSnapshotCacheUnlock(NULL);
  free(cacheP);
}



#if defined(__linux__)    // mocks
static void* noMemory(size_t n, size_t size) { return NULL; }

COR_TEST(snapshotOutOfMemory)
{
  testInit();

  LdSnapshotCache* cacheP = ldSnapshotCacheCreate();
  CorNode*         treeP  = J("{'id':'urn:N1'}");

  callocMock = noMemory;
  COR_CHECK(ldSnapshotCacheCreate() == NULL);
  COR_CHECK(ldSnapshotCacheItemAdd(cacheP, treeP) == NULL);
  callocMock = NULL;

  // The lock was given back
  ldSnapshotCacheWrLock(cacheP);
  ldSnapshotCacheUnlock(cacheP);
  ldSnapshotCacheRdLock(cacheP);
  ldSnapshotCacheUnlock(cacheP);
  COR_CHECK_INT(cacheP->count, 0);
  free(cacheP);
}
#endif  // mocks


COR_TEST(aPinnedSnapshotOutlivesItsDelete)
{
  testInit();
  ldSnapshotCacheDestroyHookSet(destroy);

  LdSnapshotCache*     cacheP = ldSnapshotCacheCreate();
  LdSnapshotCacheItem* itemP  = ldSnapshotCacheItemAdd(cacheP, J("{'id':'urn:N1'}"));

  ldSnapshotCacheItemUnpin(itemP);
  ldSnapshotRequestRelease();                            // none pinned

  COR_CHECK(ldSnapshotCacheItemLookupPinned(NULL,   "urn:N1") == NULL);
  COR_CHECK(ldSnapshotCacheItemLookupPinned(cacheP, "urn:N2") == NULL);
  corNgsild.snapshotPinned = ldSnapshotCacheItemLookupPinned(cacheP, "urn:N1");
  COR_CHECK(corNgsild.snapshotPinned == itemP);

  COR_CHECK(ldSnapshotCacheItemDelete(cacheP, "urn:N1") == true);
  COR_CHECK_INT(destroyed, 0);
  COR_CHECK_STR(itemP->id, "urn:N1");                    // still there for who has it

  ldSnapshotRequestRelease();
  COR_CHECK_INT(destroyed, 1);
  COR_CHECK(corNgsild.snapshotPinned == NULL);
  free(cacheP);
}



static LdSnapshotCache* sharedP;
static int              added;
static int              deleted;

static void* addAndDelete(void* vP)
{
  for (int i = 0; i < 300; i++)
  {
    char    id[32];
    CorNode idNode   = { .type = CorString, .name = (char*) "id" };
    CorNode treeNode = { .type = CorObject };

    snprintf(id, sizeof(id), "urn:N%d", i % 7);
    idNode.value.s      = id;
    treeNode.value.head = &idNode;
    treeNode.value.tail = &idNode;

    LdSnapshotCacheItem* itemP = ldSnapshotCacheItemAdd(sharedP, &treeNode);
    if (itemP != NULL)
    {
      __atomic_add_fetch(&added, 1, __ATOMIC_SEQ_CST);
      ldSnapshotCacheItemUnpin(itemP);
    }

    LdSnapshotCacheItem* pinnedP = ldSnapshotCacheItemLookupPinned(sharedP, id);
    if (ldSnapshotCacheItemDelete(sharedP, id) == true)
      __atomic_add_fetch(&deleted, 1, __ATOMIC_SEQ_CST);
    if (pinnedP != NULL)
    {
      if (strcmp(pinnedP->id, id) != 0)
        abort();
      ldSnapshotCacheItemUnpin(pinnedP);
    }
  }

  return NULL;
}

COR_TEST(manyThreadsOneDestroyEach)
{
  pthread_t tidV[4];

  testInit();
  ldSnapshotCacheDestroyHookSet(destroy);
  sharedP = ldSnapshotCacheCreate();

  for (int i = 0; i < 4; i++)
    pthread_create(&tidV[i], NULL, addAndDelete, NULL);
  for (int i = 0; i < 4; i++)
    pthread_join(tidV[i], NULL);

  COR_CHECK(added > 0);
  COR_CHECK_INT(deleted + sharedP->count, added);
  COR_CHECK_INT(destroyed, deleted);
  while (sharedP->head != NULL)
    ldSnapshotCacheItemDelete(sharedP, sharedP->head->id);
  free(sharedP);
}



// -----------------------------------------------------------------------------
//
// The SnapshotNotification - TS 104-175 16.8, 5.2.6.9.3
//
static LdSnapshotCacheItem* snapshot(TestPeer* peerP, const char* members)
{
  static LdSnapshotCacheItem item;
  char                       json[2048];

  snprintf(json, sizeof(json), "{'id':'urn:N1','endpoint':'%s/snap'%s}", peerP->url, members);
  item.id        = (char*) "urn:N1";
  item.tree      = J(json);
  item.priority  = 7;
  item.expiresAt = 1700000003600000000ULL + 3600000000000ULL;

  return &item;
}



COR_TEST(snapshotNotification)
{
  const char* answerV[] = { ANSWER_200, ANSWER_500 };
  TestPeer    peer;

  testInit();
  testPeerStart(&peer, answerV, 2);
  corRest.requestStartTime        = 1700000000250000000ULL;
  corNgsild.tenantName            = "t1";
  corRest.in.httpHeaderV[0].key   = (char*) "X-Trace";
  corRest.in.httpHeaderV[0].value = (char*) "42";
  corRest.in.httpHeaderCount      = 1;

  ldSnapshotNotify(snapshot(&peer, ",'snapshotStatus':'partial','snapshotQueriesDetails':[{'resultStatus':'success'},{'resultStatus':'empty'}],"
                                   "'snapshotTemporalQueriesDetails':[{'resultStatus':'failure'}],"
                                   "'receiverInfo':[{'key':'Authorization','value':'Bearer x'},{'key':'X-Trace','value':'urn:ngsi-ld:request'}]"), false);

  COR_CHECK_INT(testPeerCount(&peer), 1);
  COR_CHECK(strncmp(testPeerRequest(&peer, 0), "POST /snap HTTP/1.1", 19) == 0);
  COR_CHECK_STR(testPeerHeader(&peer, 0, "Content-Type"),  "application/json");
  COR_CHECK_STR(testPeerHeader(&peer, 0, "NGSILD-Tenant"), "t1");
  COR_CHECK_STR(testPeerHeader(&peer, 0, "Authorization"), "Bearer x");
  COR_CHECK_STR(testPeerHeader(&peer, 0, "X-Trace"),       "42");

  CorNode* bodyP = testPeerBody(&peer, 0);
  COR_CHECK(strncmp(V(bodyP, "id"), "urn:", 4) == 0);
  COR_CHECK_STR(V(bodyP, "type"),                      "SnapshotNotification");
  COR_CHECK_STR(V(bodyP, "snapshotId"),                "urn:N1");
  COR_CHECK_STR(V(bodyP, "notifiedAt"),                "2023-11-14T22:13:20.250Z");
  COR_CHECK_STR(V(bodyP, "expiresAt"),                 "2023-11-14T23:13:23.600Z");
  COR_CHECK_STR(S(M(bodyP, "snapshotPriority")),       "7");
  COR_CHECK_STR(V(bodyP, "snapshotStatus"),            "partial");
  COR_CHECK_STR(S(M(bodyP, "snapshotQueriesDetails")), "[{'resultStatus':'success'},{'resultStatus':'empty'}]");
  COR_CHECK_STR(S(M(bodyP, "temporalSnapshotQueriesDetails")), "[{'resultStatus':'failure'}]");

  //
  // Deleted: expiresAt before notifiedAt. And a receiver that refuses it
  //
  ldSnapshotNotify(snapshot(&peer, ""), true);
  COR_CHECK_INT(testPeerCount(&peer), 2);
  bodyP = testPeerBody(&peer, 1);
  COR_CHECK_STR(V(bodyP, "notifiedAt"),     "2023-11-14T22:13:20.250Z");
  COR_CHECK_STR(V(bodyP, "expiresAt"),      "2023-11-14T22:13:19.250Z");
  COR_CHECK(M(bodyP, "snapshotQueriesDetails")         == NULL);
  COR_CHECK(M(bodyP, "temporalSnapshotQueriesDetails") == NULL);

  //
  // No endpoint, no notification
  //
  LdSnapshotCacheItem item = { .id = (char*) "urn:N1" };
  ldSnapshotNotify(NULL, false);
  ldSnapshotNotify(&item, false);
  item.tree = J("{'id':'urn:N1'}");
  ldSnapshotNotify(&item, false);
  item.tree = J("{'id':'urn:N1','endpoint':''}");
  ldSnapshotNotify(&item, false);
  item.tree = J("{'id':'urn:N1','endpoint':{'uri':'http://x'}}");
  ldSnapshotNotify(&item, false);
  COR_CHECK_INT(testPeerCount(&peer), 2);

  testPeerStop(&peer);
}



//
// Many queries, each with its problem: the body is as long as it needs to be
//
COR_TEST(snapshotNotificationOfManyQueries)
{
  const char* answerV[] = { ANSWER_200 };
  TestPeer    peer;

  testInit();
  testPeerStart(&peer, answerV, 1);

  LdSnapshotCacheItem* itemP    = snapshot(&peer, "");
  CorNode*             detailsP = corTreeArray(corRest.kallocP, "snapshotQueriesDetails");

  for (int i = 0; i < 2000; i++)
    corTreeChildAdd(detailsP, J("{'resultStatus':'failure','problemDetails':{'type':'https://uri.etsi.org/ngsi-ld/errors/InternalError','title':'Database Error'}}"));
  corTreeChildAdd(itemP->tree, detailsP);

  ldSnapshotNotify(itemP, false);

  int n = 0;
  for (CorNode* nP = M(testPeerBody(&peer, 0), "snapshotQueriesDetails|0"); nP != NULL; nP = nP->next)
    n++;
  COR_CHECK_INT(n, 2000);

  testPeerStop(&peer);
}
