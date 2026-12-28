//
// FILE            ldEntityMapTest.c
//
// AUTHOR          Ken Zangelin
//
// Copyright 2026 Seamware
// SPDX-License-Identifier: Apache-2.0
//
// ldEntityMap.c - TS 104-175 § 5.2.6.5.5, § 9.6: an EntityMap is a frozen set of entity ids and where each is
//
#include <pthread.h>                                     // pthread_create

#include "corNgsild/ldEntityMap.h"                       // ldEntityMapCreate

#include "testNgsild.C.h"                                // testInit, J, S
#include "mocks.h"                                       // callocMock



#define SECOND 1000000000ULL

static LdEntityMapStore* storeP;

static void init(void)
{
  testInit();
  storeP = ldEntityMapStoreCreate();
}

// Every map out and freed: nothing is held any more
static void done(void)
{
  while (storeP->head != NULL)
    ldEntityMapRemove(storeP, storeP->head->mapId);
  COR_CHECK(storeP->tail == NULL);
  COR_CHECK_INT(ldEntityMapBytesTotal(), 0);
  pthread_rwlock_destroy(&storeP->lock);
  free(storeP);
  testRequestEnd();
}

static uint64_t now(void)
{
  struct timespec ts;
  clock_gettime(CLOCK_REALTIME, &ts);
  return (uint64_t) ts.tv_sec * SECOND + ts.tv_nsec;
}

static LdEntityMap* map(uint64_t lifetime, int entries)
{
  static const char* noneV[] = { "@none" };
  LdEntityMap*       mapP    = ldEntityMapCreate(storeP, lifetime, NULL);

  for (int i = 0; i < entries; i++)
  {
    char id[32];
    snprintf(id, sizeof(id), "urn:E%d", i);
    ldEntityMapAddEntry(mapP, id, noneV, 1);
  }
  return mapP;
}



COR_TEST(aMap)
{
  init();
  int          tenant;
  uint64_t     before = now();
  LdEntityMap* mapP   = ldEntityMapCreate(storeP, 0, &tenant);
  const char*  srcV[] = { "@none", "urn:R1" };
  const char*  oneV[] = { "urn:R2" };

  COR_CHECK(mapP->tenantP == &tenant);
  COR_CHECK(strncmp(mapP->mapId, "urn:ngsi-ld:EntityMap:", 22) == 0);
  COR_CHECK((mapP->expiresAt >= before + 300 * SECOND) && (mapP->expiresAt <= now() + 300 * SECOND));     // 5 minutes unless said

  ldEntityMapAddEntry(mapP, "urn:E1", srcV, 2);
  ldEntityMapAddEntry(mapP, "urn:E2", oneV, 1);
  ldEntityMapAddEntry(mapP, "urn:E3", srcV, 1);
  ldEntityMapAddEntry(mapP, "urn:E4", NULL, 0);
  ldEntityMapAddEntry(mapP, "urn:E5", NULL, 2);
  ldEntityMapAddEntry(mapP, NULL, srcV, 1);
  ldEntityMapAddEntry(NULL, "urn:E1", srcV, 1);
  ldEntityMapAddLinkedMap(mapP, "urn:R1", "urn:M1");
  ldEntityMapAddLinkedMap(mapP, "urn:R2", "urn:M2");
  ldEntityMapAddLinkedMap(mapP, "urn:R1", "urn:M3");
  ldEntityMapAddLinkedMap(mapP, NULL, "urn:M3");
  ldEntityMapSetExpiresAt(mapP, 1700000000123000000ULL);
  mapP->expiresAt = 1700000000123000000ULL;

  char want[1024];
  snprintf(want, sizeof(want), "{'id':'%s','type':'EntityMap','expiresAt':'2023-11-14T22:13:20.123Z','entityMap':{'urn:E1':['@none','urn:R1'],'urn:E2':['urn:R2'],"
           "'urn:E3':['@none'],'urn:E4':[],'urn:E5':[]},'linkedMaps':{'urn:R1':'urn:M3','urn:R2':'urn:M2'}}", mapP->mapId);
  COR_CHECK_STR(S(ldEntityMapToTree(mapP)), want);
  COR_CHECK_INT(mapP->entryCount, 5);

  LdEntityMapEntry* entryP = ldEntityMapEntryLookup(mapP, "urn:E2");
  COR_CHECK((entryP != NULL) && (strcmp(entryP->sourceIdV[0], "urn:R2") == 0) && (entryP->sourceIdV[1] == NULL));
  COR_CHECK(ldEntityMapEntryLookup(mapP, "urn:E9") == NULL);
  COR_CHECK(ldEntityMapEntryLookup(mapP, NULL)     == NULL);
  COR_CHECK(ldEntityMapEntryLookup(NULL, "urn:E1") == NULL);
  COR_CHECK(ldEntityMapToTree(NULL)                == NULL);
  COR_CHECK(ldEntityMapCreate(NULL, 0, NULL)       == NULL);
  ldEntityMapUnpin(mapP);
  done();
}



// No lifetime makes a map that is already over
COR_TEST(aVeryLongLifetime)
{
  init();
  static const uint64_t lifetimeV[] = { INT64_MAX, UINT64_MAX, UINT64_MAX - 5 };

  for (int i = 0; i < 3; i++)
  {
    LdEntityMap* mapP = map(lifetimeV[i], 0);
    COR_CHECK(ldEntityMapLookup(storeP, mapP->mapId) == mapP);
    mapP->automatic = true;
    ldEntityMapTouch(mapP);
    COR_CHECK(ldEntityMapLookup(storeP, mapP->mapId) == mapP);
    COR_CHECK((mapP->expiresAt >> 63) == 0);
    ldEntityMapUnpin(mapP);
  }
  done();
}



COR_TEST(theLinkedMapsOfAMapInUse)
{
  init();
  LdEntityMap* mapP = map(0, 0);

  COR_CHECK(ldEntityMapLinkedMapLookup(mapP, "urn:R1") == NULL);
  ldEntityMapLinkedMapSet(storeP, mapP, "urn:R1", "urn:M1");
  const char* oneP = ldEntityMapLinkedMapLookup(mapP, "urn:R1");
  ldEntityMapLinkedMapSet(storeP, mapP, "urn:R1", "urn:M1");
  COR_CHECK(ldEntityMapLinkedMapLookup(mapP, "urn:R1") == oneP);
  ldEntityMapLinkedMapSet(storeP, mapP, "urn:R2", "urn:M2");
  ldEntityMapLinkedMapSet(storeP, mapP, "urn:R1", "urn:M3");
  COR_CHECK_STR(oneP, "urn:M1");                                       // whoever has it, keeps it
  COR_CHECK_STR(ldEntityMapLinkedMapLookup(mapP, "urn:R1"), "urn:M3");
  COR_CHECK_STR(S(corTreeLookup(ldEntityMapToTree(mapP), "linkedMaps")), "{'urn:R2':'urn:M2','urn:R1':'urn:M3'}");
  ldEntityMapLinkedMapSet(storeP, mapP, "urn:R1", NULL);
  ldEntityMapLinkedMapSet(NULL, mapP, "urn:R1", "x");
  COR_CHECK(ldEntityMapLinkedMapLookup(NULL, "urn:R1") == NULL);
  ldEntityMapUnpin(mapP);
  done();
}



COR_TEST(inTheStore)
{
  init();
  LdEntityMap* mapV[4];
  for (int i = 0; i < 4; i++)
    mapV[i] = map(0, 1);

  for (int i = 0; i < 4; i++)
  {
    for (int j = 0; j < i; j++)
      COR_CHECK(strcmp(mapV[i]->mapId, mapV[j]->mapId) != 0);
    COR_CHECK(ldEntityMapLookupPinned(storeP, mapV[i]->mapId) == mapV[i]);
    COR_CHECK_INT(mapV[i]->refCount, 3);
    ldEntityMapUnpin(mapV[i]);
  }

  // The last, one in the middle and the first
  char id[80];
  strcpy(id, mapV[3]->mapId);
  COR_CHECK(ldEntityMapRemove(storeP, id) == true);
  COR_CHECK(storeP->tail == mapV[2]);
  COR_CHECK(ldEntityMapRemove(storeP, id) == false);
  COR_CHECK(ldEntityMapLookupPinned(storeP, id) == NULL);
  COR_CHECK_STR(mapV[3]->head->entityId, "urn:E0");                    // still paged
  ldEntityMapUnpin(mapV[3]);
  COR_CHECK(ldEntityMapRemove(storeP, mapV[1]->mapId) == true);
  COR_CHECK(ldEntityMapRemove(storeP, mapV[0]->mapId) == true);
  COR_CHECK((storeP->head == mapV[2]) && (storeP->tail == mapV[2]));

  // Over: not found, to delete it neither (TS 104-175 § 14.4), and gone with the next purge
  LdEntityMap* overP = map(0, 0);
  ldEntityMapSetExpiresAt(overP, now() - 1);
  COR_CHECK(ldEntityMapRemove(storeP, overP->mapId) == false);
  ldEntityMapUnpin(overP);
  ldEntityMapSetExpiresAt(mapV[2], now() - 1);
  COR_CHECK(ldEntityMapLookup(storeP, mapV[2]->mapId) == NULL);
  LdEntityMap* fifthP = map(0, 0);
  LdEntityMap* sixthP = map(0, 0);
  ldEntityMapSetExpiresAt(sixthP, 1);
  ldEntityMapPurgeExpired(storeP);
  COR_CHECK((storeP->head == fifthP) && (storeP->tail == fifthP) && (fifthP->next == NULL));
  ldEntityMapUnpin(fifthP);
  ldEntityMapUnpin(sixthP);
  for (int i = 0; i < 3; i++)
    ldEntityMapUnpin(mapV[i]);

  COR_CHECK(ldEntityMapLookup(NULL, "x")       == NULL);
  COR_CHECK(ldEntityMapLookup(storeP, NULL)    == NULL);
  COR_CHECK(ldEntityMapLookupPinned(NULL, "x") == NULL);
  COR_CHECK(ldEntityMapRemove(NULL, "x")       == false);
  ldEntityMapPurgeExpired(NULL);
  ldEntityMapSetExpiresAt(NULL, 1);
  ldEntityMapPin(NULL);
  ldEntityMapUnpin(NULL);
  ldEntityMapStoreRdLock(NULL);
  ldEntityMapStoreUnlock(NULL);
  done();
}



// One pin per request
COR_TEST(thePinOfTheRequest)
{
  init();
  LdEntityMap* aP = map(0, 0);
  LdEntityMap* bP = map(0, 0);

  ldEntityMapStoreRdLock(storeP);
  ldEntityMapPin(aP);
  ldEntityMapStoreUnlock(storeP);
  ldEntityMapRequestPin(aP);
  COR_CHECK_INT(aP->refCount, 3);
  ldEntityMapRequestPin(bP);
  COR_CHECK_INT(aP->refCount, 2);
  ldEntityMapRequestRelease();
  COR_CHECK_INT(bP->refCount, 1);
  ldEntityMapRequestRelease();
  COR_CHECK_INT(bP->refCount, 1);
  ldEntityMapUnpin(aP);
  done();
}



COR_TEST(whatItWasMadeFor)
{
  init();
  LdEntityMap* mapP = map(0, 0);
  ldEntityMapSetFilters(NULL, "T", NULL, NULL, NULL, NULL, NULL, NULL);
  ldEntityMapSetFilters(mapP, NULL, NULL, NULL, NULL, NULL, NULL, NULL);
  COR_CHECK(mapP->boundType == NULL);
  ldEntityMapSetFilters(mapP, "T", "a>1", "/a", "near;maxDistance==1", "Point", "[1,2]", "location");
  COR_CHECK_STR(mapP->boundType,        "T");
  COR_CHECK_STR(mapP->boundQ,           "a>1");
  COR_CHECK_STR(mapP->boundScopeQ,      "/a");
  COR_CHECK_STR(mapP->boundGeorel,      "near;maxDistance==1");
  COR_CHECK_STR(mapP->boundGeometry,    "Point");
  COR_CHECK_STR(mapP->boundCoordinates, "[1,2]");
  COR_CHECK_STR(mapP->boundGeoproperty, "location");
  ldEntityMapSetStoredQ(mapP, "x>1");
  int64_t bytes = mapP->bytes;
  ldEntityMapSetStoredQ(mapP, "y>1");
  COR_CHECK_STR(mapP->boundQStored, "y>1");
  COR_CHECK_INT(mapP->bytes, bytes);
  ldEntityMapSetStoredQ(mapP, NULL);
  ldEntityMapSetStoredQ(NULL, "x");

  // The URL's parameters: all but those of the page and of the map
  static CorRestKeyValue paramV[] = { { .key = "limit", .value = "1" }, { .key = "type", .value = "T" }, { .key = "offset", .value = "2" }, { .key = "entityMap", .value = "true" },
                                      { .key = "count", .value = NULL }, { .key = "entityMapLifetime", .value = "PT1M" } };
  ldEntityMapSetQueryParams(NULL);
  ldEntityMapSetQueryParams(mapP);
  COR_CHECK_INT(mapP->queryParamCount, 0);
  COR_CHECK(ldEntityMapQueryParam(mapP, "type") == NULL);
  corRest.in.uriParamV     = paramV;
  corRest.in.uriParamCount = 6;
  ldEntityMapSetQueryParams(mapP);
  COR_CHECK_INT(mapP->queryParamCount, 2);
  COR_CHECK_STR(ldEntityMapQueryParam(mapP, "type"),  "T");
  COR_CHECK_STR(ldEntityMapQueryParam(mapP, "count"), "");
  COR_CHECK(ldEntityMapQueryParam(mapP, "limit") == NULL);
  COR_CHECK(ldEntityMapQueryParam(NULL, "limit") == NULL);

  // Those of a body: the URL's stay
  ldEntityMapQueryParamAdd(mapP, "type", "U");
  ldEntityMapQueryParamAdd(mapP, "q", "a>1");
  ldEntityMapQueryParamAdd(mapP, "attrs", NULL);
  COR_CHECK_STR(ldEntityMapQueryParam(mapP, "type"), "T");
  COR_CHECK_STR(ldEntityMapQueryParam(mapP, "q"),    "a>1");
  COR_CHECK_INT(mapP->queryParamCount, 3);
  ldEntityMapUnpin(mapP);
  done();
}



// TS 104-176 clause 7: the resource of the map to use
COR_TEST(theRequestHeader)
{
  static const struct { const char* key; char* value; const char* urlP; bool ok; const char* id; } v[] =
  {
    { "Accept",           "x",                                  NULL,     true,  NULL },
    { "NGSILD-EntityMap", "/ngsi-ld/v1/entityMaps/urn:M1",      NULL,     true,  "urn:M1" },
    { "ngsild-entitymap", "urn:M1",                             NULL,     true,  "urn:M1" },
    { "NGSILD-EntityMap", "/ngsi-ld/v1/entityMaps/urn:M1",      "urn:M1", true,  "urn:M1" },
    { "NGSILD-EntityMap", "/ngsi-ld/v1/entityMaps/urn:M1",      "urn:M2", false, "urn:M2" },
    { "NGSILD-EntityMap", "",                                   "urn:M2", true,  "urn:M2" },
    { "NGSILD-EntityMap", NULL,                                 NULL,     true,  NULL }
  };

  testInit();
  for (int i = 0; i < (int) (sizeof(v) / sizeof(v[0])); i++)
  {
    testRequestEnd();
    testRequest();
    corRest.in.httpHeaderV[0].key   = "Host";
    corRest.in.httpHeaderV[0].value = "h";
    corRest.in.httpHeaderV[1].key   = (char*) v[i].key;
    corRest.in.httpHeaderV[1].value = v[i].value;
    corRest.in.httpHeaderCount      = 2;
    corNgsild.entityMapId           = (char*) v[i].urlP;
    corNgsild.entityMapCreate       = true;
    COR_CHECK_INT(100 * i + ldEntityMapRequestHeader(), 100 * i + v[i].ok);
    COR_CHECK_STR((corNgsild.entityMapId != NULL) ? corNgsild.entityMapId : "none", (v[i].id != NULL) ? v[i].id : "none");
    COR_CHECK_INT(corRest.out.httpStatusCode == 400, v[i].ok == false);
  }
  testRequestEnd();
}



COR_TEST(entriesOut)
{
  init();
  LdEntityMap*      mapP = map(0, 6);
  LdEntityMapEntry* eV[6];
  int               n    = 0;
  for (LdEntityMapEntry* p = mapP->head; p != NULL; p = p->next)
    eV[n++] = p;

  LdEntityMapEntry* firstV[] = { eV[0], NULL, eV[3], eV[0], eV[5] };
  COR_CHECK_INT(ldEntityMapEntriesDrop(storeP, mapP, firstV, 5), 3);
  COR_CHECK_INT(mapP->entryCount, 3);
  COR_CHECK(mapP->tail == eV[4]);
  COR_CHECK(eV[3]->next == eV[4]);                                     // who stands on it, goes on
  COR_CHECK(ldEntityMapEntryLookup(mapP, "urn:E3") == NULL);
  COR_CHECK_STR(S(corTreeLookup(ldEntityMapToTree(mapP), "entityMap")), "{'urn:E1':['@none'],'urn:E2':['@none'],'urn:E4':['@none']}");
  COR_CHECK_INT(ldEntityMapEntriesDrop(storeP, mapP, firstV, 5), 0);
  COR_CHECK_INT(ldEntityMapEntriesDrop(storeP, mapP, eV, 6), 3);
  COR_CHECK((mapP->head == NULL) && (mapP->tail == NULL) && (mapP->entryCount == 0));

  // Marked, and not out of the list yet: as another thread may see it
  static const char* noneV[] = { "@none" };
  ldEntityMapAddEntry(mapP, "urn:E7", noneV, 1);
  mapP->head->dropped = true;
  COR_CHECK(ldEntityMapEntryLookup(mapP, "urn:E7") == NULL);
  COR_CHECK_STR(S(corTreeLookup(ldEntityMapToTree(mapP), "entityMap")), "{}");
  COR_CHECK_INT(ldEntityMapEntriesDrop(NULL, mapP, eV, 6), 0);
  COR_CHECK_INT(ldEntityMapEntriesDrop(storeP, mapP, eV, 0), 0);
  ldEntityMapUnpin(mapP);
  done();
}



// The memory of the maps: the expired go first, then the broker's own, the one used longest ago first
COR_TEST(theLimit)
{
  init();
  LdEntityMap* askedP = map(0, 50);
  LdEntityMap* autoV[4];
  for (int i = 0; i < 4; i++)
  {
    autoV[i]            = map(60 * SECOND, 50);
    autoV[i]->automatic = true;
    autoV[i]->lastUsed  = (i == 1) ? 9 : 10 + i;
    ldEntityMapUnpin(autoV[i]);
  }

  int64_t one = askedP->bytes;
  ldEntityMapMaxBytes = 0;
  COR_CHECK(ldEntityMapAdmit(storeP, askedP) == true);                 // no limit
  ldEntityMapMaxBytes = 5 * one + 10;
  COR_CHECK(ldEntityMapAdmit(storeP, askedP) == true);
  COR_CHECK(ldEntityMapAdmit(NULL, askedP)   == true);

  LdEntityMap* newP = map(0, 50);
  newP->automatic   = true;
  newP->lastUsed    = 1;
  COR_CHECK(ldEntityMapAdmit(storeP, newP) == true);
  COR_CHECK(storeP->head->next == autoV[0]);
  COR_CHECK(autoV[0]->next == autoV[2]);                               // autoV[1] gave way
  autoV[0]->expiresAt = 1;                                             // an expired one first, used or not
  autoV[0]->lastUsed  = 100;
  ldEntityMapMaxBytes = 4 * one + 10;
  COR_CHECK(ldEntityMapAdmit(storeP, newP) == true);
  COR_CHECK((storeP->head == askedP) && (askedP->next == autoV[2]) && (autoV[2]->next == autoV[3]));

  // All of the broker's own gone, and still too much: the new one is not kept, what a client asked for is
  ldEntityMapMaxBytes = 2 * one - 10;
  COR_CHECK(ldEntityMapAdmit(storeP, newP) == false);
  COR_CHECK((storeP->head == askedP) && (storeP->tail == askedP));
  COR_CHECK_INT(newP->entryCount, 50);                                 // the caller still has it
  ldEntityMapUnpin(newP);

  // Too big by itself: nothing else goes
  autoV[0]            = map(0, 1);
  autoV[0]->automatic = true;
  ldEntityMapUnpin(autoV[0]);
  LdEntityMap* bigP = map(0, 500);
  COR_CHECK(ldEntityMapAdmit(storeP, bigP) == false);
  COR_CHECK(storeP->tail == autoV[0]);
  ldEntityMapUnpin(bigP);
  ldEntityMapUnpin(askedP);
  done();
}



COR_TEST(aPageServed)
{
  init();
  LdEntityMap* mapP = map(60 * SECOND, 0);

  mapP->lastUsed  = 1;
  mapP->expiresAt = 5;
  ldEntityMapTouch(NULL);
  ldEntityMapTouch(mapP);
  COR_CHECK(mapP->lastUsed > 1);
  COR_CHECK_INT(mapP->expiresAt, 5);
  mapP->automatic = true;
  ldEntityMapTouch(mapP);
  COR_CHECK((mapP->expiresAt > now() + 58 * SECOND) && (mapP->expiresAt <= now() + 60 * SECOND));
  ldEntityMapUnpin(mapP);
  done();
}



static LdEntityMap* sharedP;
static int          bad     = 0;
static int          stopped = 0;

static void* reader(void* arg)
{
  (void) arg;
  testRequest();
  while (__atomic_load_n(&stopped, __ATOMIC_ACQUIRE) == 0)
  {
    LdEntityMap* mapP = ldEntityMapLookupPinned(storeP, sharedP->mapId);

    if (mapP == NULL)
    {
      __atomic_add_fetch(&bad, 1, __ATOMIC_RELAXED);
      break;
    }
    ldEntityMapRequestPin(mapP);
    ldEntityMapTouch(mapP);

    CorNode*          treeP  = ldEntityMapToTree(mapP);
    LdEntityMapEntry* entryP = ldEntityMapEntryLookup(mapP, "urn:E199");
    const char*       linkP  = ldEntityMapLinkedMapLookup(mapP, "urn:R1");

    if ((treeP == NULL) || (entryP == NULL) || ((linkP != NULL) && (strncmp(linkP, "urn:M", 5) != 0)))
      __atomic_add_fetch(&bad, 1, __ATOMIC_RELAXED);
    testRequestEnd();                                                  // the pin goes with the request
    ldEntityMapRequestRelease();
    testRequest();
    usleep(100);                                                        // the lock prefers readers: a writer needs a gap
  }
  testRequestEnd();
  return NULL;
}

static void* dropper(void* arg)
{
  long first = (long) arg;

  for (int i = first; i < 199; i += 2)
  {
    char id[32];
    snprintf(id, sizeof(id), "urn:E%d", i);

    LdEntityMapEntry* entryP = ldEntityMapEntryLookup(sharedP, id);
    if ((entryP == NULL) || (ldEntityMapEntriesDrop(storeP, sharedP, &entryP, 1) != 1))
      __atomic_add_fetch(&bad, 1, __ATOMIC_RELAXED);
    snprintf(id, sizeof(id), "urn:M%d", i);
    ldEntityMapLinkedMapSet(storeP, sharedP, "urn:R1", id);
    ldEntityMapUnpin(map(0, 1));
    ldEntityMapPurgeExpired(storeP);
  }
  return NULL;
}

COR_TEST(manyAtOnce)
{
  pthread_t tid[6];

  init();
  sharedP            = map(0, 200);
  sharedP->automatic = true;
  for (long i = 0; i < 6; i++)
    pthread_create(&tid[i], NULL, (i < 4) ? reader : dropper, (void*) (i - 4));
  pthread_join(tid[4], NULL);
  pthread_join(tid[5], NULL);
  ldEntityMapSetExpiresAt(sharedP, now() + 60 * SECOND);
  __atomic_store_n(&stopped, 1, __ATOMIC_RELEASE);
  for (int i = 0; i < 4; i++)
    pthread_join(tid[i], NULL);
  COR_CHECK_INT(bad, 0);
  COR_CHECK_INT(sharedP->entryCount, 1);
  ldEntityMapUnpin(sharedP);
  done();
}



#if defined(__linux__)    // mocks
static int   failAt;
static int   calls;
static void* failing(void) { return (++calls == failAt) ? (void*) 1 : NULL; }
static void* callocFails(size_t n, size_t size) { return (failing() != NULL) ? NULL : __real_calloc(n, size); }
static void* mallocFails(size_t size)           { return (failing() != NULL) ? NULL : __real_malloc(size); }
static void* reallocFails(void* p, size_t size) { return (failing() != NULL) ? NULL : __real_realloc(p, size); }

// Each allocation failing in its turn
COR_TEST(outOfMemory)
{
  init();
  const char*     srcV[] = { "urn:R1" };
  CorRestKeyValue param  = { .key = "type", .value = "T" };

  callocMock = callocFails; calls = 0; failAt = 1;
  COR_CHECK(ldEntityMapStoreCreate() == NULL);

  for (failAt = 1; failAt < 12; failAt++)
  {
    calls       = 0;
    callocMock  = callocFails;
    mallocMock  = mallocFails;
    reallocMock = reallocFails;

    LdEntityMap* mapP = ldEntityMapCreate(storeP, 0, NULL);
    ldEntityMapAddEntry(mapP, "urn:E1", srcV, 1);
    ldEntityMapAddLinkedMap(mapP, "urn:R1", "urn:M1");
    ldEntityMapLinkedMapSet(storeP, mapP, "urn:R2", "urn:M2");
    corRest.in.uriParamCount = 1;
    corRest.in.uriParamV     = &param;
    ldEntityMapSetQueryParams(mapP);
    ldEntityMapQueryParamAdd(mapP, "q", "x");
    callocMock  = NULL;
    mallocMock  = NULL;
    reallocMock = NULL;
    if (mapP != NULL)
      ldEntityMapToTree(mapP);
    ldEntityMapUnpin(mapP);
  }
  COR_CHECK(calls >= 7);
  done();
}
#endif  // mocks
