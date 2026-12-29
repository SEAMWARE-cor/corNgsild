//
// FILE            ldRegCacheTest.c
//
// AUTHOR          Ken Zangelin
//
// Copyright 2026 Seamware
// SPDX-License-Identifier: Apache-2.0
//
// ldRegCache.c
//
#include <limits.h>                                      // INT_MAX
#include <pthread.h>                                     // pthread_create
#include <regex.h>                                       // regcomp

#include "corNgsild/ldRegCache.h"                        // ldRegCacheCreate

#include "testNgsild.C.h"                                // testInit, J, X
#include "mocks.h"                                       // callocMock



// -----------------------------------------------------------------------------
//
// add - a registration into the cache: its information[] and other members
//
static LdRegCacheItem* add(LdRegCache* cacheP, const char* id, const char* mode, const char* information, const char* members)
{
  char json[4096];

  snprintf(json, sizeof(json), "{'id':'%s','type':'ContextSourceRegistration','endpoint':'http://127.0.0.1:1','contextSourceAlias':'a','mode':'%s','information':[%s]%s%s}",
           id, mode, information, (members[0] != 0) ? "," : "", members);
  return ldRegCacheItemAdd(cacheP, J(json), &corRest.kalloc);
}



// -----------------------------------------------------------------------------
//
// ids - the ids of the matches, "R1 R2 ", and the matches released
//
static const char* ids(LdRegCacheItem** matchV, int n)
{
  static char buf[1024];
  int         len = 0;

  buf[0] = 0;
  for (int i = 0; i < n; i++)
    len += snprintf(&buf[len], sizeof(buf) - len, "%s ", (matchV[i]->regId != NULL) ? matchV[i]->regId : "-");
  if (n > 0)
    ldRegCacheMatchRelease(matchV, n);

  return buf;
}

static const char* retrieve(LdRegCache* cacheP, const char* entityId, const char* type, const char* scope, LdRegMode mode)
{
  LdRegCacheItem** matchV = NULL;
  char*            typeV[]  = { (char*) type,  NULL };
  char*            scopeV[] = { (char*) scope, NULL };
  int              n        = ldRegCacheMatchForRetrieveScoped(cacheP, entityId, (type != NULL) ? typeV : NULL, (scope != NULL) ? scopeV : NULL, mode, &matchV);

  return ids(matchV, n);
}

static const char* query(LdRegCache* cacheP, const char* id1, const char* id2, const char* idPattern, const char* type)
{
  LdRegCacheItem** matchV  = NULL;
  char*            idV[]   = { (char*) id1, (char*) id2, NULL };
  char*            typeV[] = { (char*) type, NULL };
  int              n       = ldRegCacheMatchForQuery(cacheP, idV, idPattern, (type != NULL) ? typeV : NULL, LdRegModeInclusive, &matchV);

  return ids(matchV, n);
}

static const char* discover(LdRegCache* cacheP, const char* id, const char* idPattern, const char* type, const char* attr)
{
  LdRegCacheItem** matchV  = NULL;
  char*            idV[]   = { (char*) id,   NULL };
  char*            typeV[] = { (char*) type, NULL };
  char*            attrV[] = { (char*) attr, NULL };
  int              n       = ldRegCacheMatchForDiscovery(cacheP, (type != NULL) ? typeV : NULL, idV, idPattern, (attr != NULL) ? attrV : NULL, &matchV);

  return ids(matchV, n);
}



COR_TEST(theDefaults)
{
  testInit();

  LdRegCache*     cacheP = ldRegCacheCreate();
  LdRegCacheItem* itemP  = ldRegCacheItemAdd(cacheP, J("{'id':'urn:R1','contextSourceAlias':'a','endpoint':'http://a.b'}"), &corRest.kalloc);

  // TS 104-175 § 5.2.6.5.3: inclusive, the operations of federationOps
  COR_CHECK_STR(itemP->regId, "urn:R1");
  COR_CHECK_INT(itemP->mode, LdRegModeInclusive);
  COR_CHECK(itemP->operationsMask == LD_OP_GROUP_FEDERATION);
  COR_CHECK_STR(itemP->endpoint, "http://a.b");
  COR_CHECK(itemP->forwardCtxP == corLdCoreContext());
  COR_CHECK(itemP->infoV  == NULL);
  COR_CHECK(itemP->scopeV == NULL);
  COR_CHECK(itemP->tenant == NULL);
  COR_CHECK_INT(itemP->expiresAt, 0);
  COR_CHECK_INT(itemP->timeoutMs, 0);
  COR_CHECK_INT(itemP->cooldownMs, 0);
  COR_CHECK_INT(ldRegCacheItemsTotal(), 1);

  COR_CHECK(ldRegCacheItemAdd(NULL, J("{}"), NULL) == NULL);
  COR_CHECK(ldRegCacheItemAdd(cacheP, NULL, NULL)  == NULL);
  COR_CHECK(ldRegCacheItemLookup(cacheP, "urn:R1") == itemP);
  COR_CHECK(ldRegCacheItemLookup(cacheP, "urn:R2") == NULL);
  COR_CHECK(ldRegCacheItemLookup(cacheP, NULL)     == NULL);
  COR_CHECK(ldRegCacheItemLookup(NULL, "urn:R1")   == NULL);
  COR_CHECK(ldRegCacheItemRemove(cacheP, NULL)     == false);
  COR_CHECK(ldRegCacheItemRemove(NULL, "urn:R1")   == false);

  ldRegCacheRelease(cacheP);
  ldRegCacheRelease(NULL);
  COR_CHECK_INT(ldRegCacheItemsTotal(), 0);
  testRequestEnd();
}



COR_TEST(theMembers)
{
  testInit();
  testContext();

  LdRegCache*     cacheP = ldRegCacheCreate();
  LdRegCacheItem* itemP  = ldRegCacheItemAdd(cacheP, X(
    "{'id':'urn:R1','type':'ContextSourceRegistration','endpoint':'http://a.b','contextSourceAlias':'alias','tenant':'t1','mode':'redirect',"
    " 'operations':['retrieveEntity','updateOps',7,'noSuchOp'],'expiresAt':'2023-11-14T22:13:20Z','modifiedAt':'2023-11-14T22:13:20Z',"
    " 'information':[7,{'entities':[7,{'type':['Building',7,'Tower'],'idPattern':'^urn:B'},{'id':'urn:X'},{'type':'Room','id':'urn:B9','idPattern':'x'},{'type':'Room','idPattern':'('}],"
    "                   'attributeNames':['temperature',7]},{'attributeNames':['humidity']},{'entities':7,'attributeNames':[]}],"
    " 'location':{'type':'Point'},'observationSpace':{'type':'Point'},'operationSpace':{'type':'Point'},"
    " 'management':{'timeout':250,'cooldown':1500.5,'localOnly':true},'scope':['/A','/B/#',7],"
    " 'contextSourceInfo':[7,{'key':'X-Key','value':'v'},{'key':7,'value':'v'},{'key':'k','value':7},{'key':'jsonldContext','value':'http://context.test/building.jsonld'}],"
    " 'status':'ok','timesSent':5,'timesFailed':2,'lastSuccess':20,'lastFailure':'2023-11-14T22:13:20Z'}"), &corRest.kalloc);

  COR_CHECK_INT(itemP->mode, LdRegModeRedirect);
  COR_CHECK_STR(itemP->tenant, "t1");
  COR_CHECK_STR(itemP->csourceAlias, "alias");
  COR_CHECK((itemP->operationsMask & LdOpRetrieveEntity) != 0);
  COR_CHECK_INT(itemP->expiresAt,  1700000000000000000LL);
  COR_CHECK_INT(itemP->modifiedAt, 1700000000000000000LL);

  LdRegInfo* riP = itemP->infoV;
  COR_CHECK_STR(riP->entityInfoV->type, EX "Building");
  COR_CHECK_STR(riP->entityInfoV->next->type, EX "Tower");
  COR_CHECK_INT(regexec(&riP->entityInfoV->next->idPatternList->regex, "urn:B1", 0, NULL, 0), 0);
  COR_CHECK_STR(riP->entityInfoV->next->next->id, "urn:B9");
  COR_CHECK(riP->entityInfoV->next->next->next->idPatternList == NULL);       // no regular expression
  COR_CHECK(riP->entityInfoV->next->next->next->next == NULL);
  COR_CHECK_STR(riP->attributeNamesV[0], EX "temperature");
  COR_CHECK(riP->attributeNamesV[1] == NULL);
  COR_CHECK(riP->next->entityInfoV == NULL);
  COR_CHECK_STR(riP->next->attributeNamesV[0], EX "humidity");
  COR_CHECK(riP->next->next->attributeNamesV == NULL);

  COR_CHECK(itemP->locationP         != NULL);
  COR_CHECK(itemP->observationSpaceP != NULL);
  COR_CHECK(itemP->operationSpaceP   != NULL);
  COR_CHECK_INT(itemP->timeoutMs, 250);
  COR_CHECK_INT(itemP->cooldownMs, 1500);
  COR_CHECK(itemP->localOnly == true);
  COR_CHECK_STR(itemP->scopeV[1], "/B/#");
  COR_CHECK(itemP->scopeV[2] == NULL);
  COR_CHECK_STR(itemP->contextSourceInfoKV[0], "X-Key");
  COR_CHECK_STR(itemP->contextSourceInfoKV[3], TEST_CONTEXT);
  COR_CHECK(itemP->contextSourceInfoKV[4] == NULL);
  COR_CHECK_STR(itemP->forwardCtxP->url, TEST_CONTEXT);

  COR_CHECK_INT(itemP->timesSent, 5);
  COR_CHECK_INT(itemP->timesFailed, 2);
  COR_CHECK_INT(itemP->lastSuccess, 20);
  COR_CHECK_INT(itemP->lastFailure, 1700000000000000000LL);
  COR_CHECK_INT(itemP->lastFlushedSent, 5);
  COR_CHECK_INT(itemP->lastFlushedFailure, 1700000000000000000LL);

  // The other forms: one scope, other number types, names stored before they were expanded, nothing usable
  itemP = ldRegCacheItemAdd(cacheP, J("{'contextSourceAlias':'a','mode':'auxiliary','scope':'/A','modifiedAt':17,'management':{'timeout':7.5,'cooldown':9},'operations':['unknown'],"
                                      "'information':[{'attributeNames':['temperature']}]}"), &corRest.kalloc);
  COR_CHECK(itemP->regId == NULL);
  COR_CHECK_INT(itemP->mode, LdRegModeAuxiliary);
  COR_CHECK_STR(itemP->scopeV[0], "/A");
  COR_CHECK_INT(itemP->modifiedAt, 17);
  COR_CHECK_INT(itemP->timeoutMs, 7);
  COR_CHECK_INT(itemP->cooldownMs, 9);
  COR_CHECK_INT(itemP->operationsMask, 0);

  itemP = ldRegCacheItemAdd(cacheP, J("{'contextSourceAlias':'a','mode':'exclusive','scope':[7],'management':7,'contextSourceInfo':[7],"
                                      "'timesSent':-1,'lastSuccess':-1,'information':[{'entities':[{'type':[7]}]}]}"), &corRest.kalloc);
  COR_CHECK_INT(itemP->mode, LdRegModeExclusive);
  COR_CHECK(itemP->scopeV == NULL);
  COR_CHECK(itemP->contextSourceInfoKV == NULL);
  COR_CHECK_INT(itemP->timesSent, 0);

  // A number of milliseconds that is no int
  itemP = ldRegCacheItemAdd(cacheP, J("{'contextSourceAlias':'a','mode':'other','scope':7,'management':{'timeout':1e30,'cooldown':99999999999}}"), &corRest.kalloc);
  COR_CHECK_INT(itemP->mode, LdRegModeInclusive);
  COR_CHECK_INT(itemP->timeoutMs, INT_MAX);
  COR_CHECK_INT(itemP->cooldownMs, INT_MAX);

  ldRegCacheRelease(cacheP);
  testRequestEnd();
}



// The matching of TS 104-175 § 9.4.2, for one entity
COR_TEST(matchingAnEntity)
{
  testInit();
  ldDistributed = true;

  LdRegCache* cacheP = ldRegCacheCreate();

  add(cacheP, "type",    "inclusive", "{'entities':[{'type':'T'}]}", "");
  add(cacheP, "id",      "inclusive", "{'entities':[{'type':'T','id':'urn:E1'}]}", "");
  add(cacheP, "pattern", "inclusive", "{'entities':[{'type':'T','idPattern':'^urn:E[12]$'}]}", "");
  add(cacheP, "other",   "inclusive", "{'entities':[{'type':'U'}]}", "");
  add(cacheP, "two",     "inclusive", "{'entities':[{'type':'U'},{'type':'T','id':'urn:E2'}]},{'entities':[{'type':'V'}]}", "");
  add(cacheP, "gone",    "inclusive", "{'entities':[{'type':'T'}]}", "'expiresAt':'2023-11-14T22:13:20Z'");
  add(cacheP, "scoped",  "inclusive", "{'entities':[{'type':'T'}]}", "'scope':['/X','/A/#']");
  add(cacheP, "excl",    "exclusive", "{'entities':[{'type':'T','id':'urn:E1'}],'attributeNames':['http://a/p']}", "");

  COR_CHECK_STR(retrieve(cacheP, "urn:E1", "T",  NULL,   LdRegModeInclusive), "type id pattern ");
  COR_CHECK_STR(retrieve(cacheP, "urn:E2", "T",  NULL,   LdRegModeInclusive), "type pattern two ");
  COR_CHECK_STR(retrieve(cacheP, "urn:E3", "T",  NULL,   LdRegModeInclusive), "type ");
  COR_CHECK_STR(retrieve(cacheP, "urn:E3", "T",  "/A/1", LdRegModeInclusive), "type scoped ");
  COR_CHECK_STR(retrieve(cacheP, "urn:E3", "T",  "/B",   LdRegModeInclusive), "type ");
  COR_CHECK_STR(retrieve(cacheP, "urn:E1", NULL, NULL,   LdRegModeInclusive), "type id pattern other two ");
  COR_CHECK_STR(retrieve(cacheP, NULL,     "T",  NULL,   LdRegModeInclusive), "type id pattern two ");
  COR_CHECK_STR(retrieve(cacheP, "urn:E1", "Z",  NULL,   LdRegModeInclusive), "");
  COR_CHECK_STR(retrieve(cacheP, "urn:E1", "T",  NULL,   LdRegModeExclusive), "excl ");
  COR_CHECK_STR(retrieve(cacheP, "urn:E1", "T",  NULL,   LdRegModeRedirect),  "");

  LdRegCacheItem** matchV = NULL;
  COR_CHECK_INT(ldRegCacheMatchForRetrieve(cacheP, "urn:E1", NULL, LdRegModeExclusive, &matchV), 1);
  ldRegCacheMatchRelease(matchV, 1);
  ldRegCacheMatchRelease(NULL, 1);
  COR_CHECK_INT(ldRegCacheMatchForRetrieve(NULL, "urn:E1", NULL, LdRegModeExclusive, &matchV), 0);
  COR_CHECK_INT(ldRegCacheMatchForRetrieve(cacheP, "urn:E1", NULL, LdRegModeExclusive, NULL), 0);

  ldDistributed = false;                                  // nothing is forwarded
  COR_CHECK_STR(retrieve(cacheP, "urn:E1", "T", NULL, LdRegModeInclusive), "");

  ldRegCacheRelease(cacheP);
  testRequestEnd();
}



// § 5.2.6.6.2: id takes precedence over idPattern
COR_TEST(anIdBeforeItsPattern)
{
  testInit();
  ldDistributed = true;

  LdRegCache* cacheP = ldRegCacheCreate();

  add(cacheP, "both", "inclusive", "{'entities':[{'type':'T','id':'urn:E1','idPattern':'^urn'}]}", "");

  COR_CHECK_STR(retrieve(cacheP, "urn:E1", "T", NULL, LdRegModeInclusive), "both ");
  COR_CHECK_STR(retrieve(cacheP, "urn:E2", "T", NULL, LdRegModeInclusive), "");
  COR_CHECK_STR(query(cacheP, "urn:E1", NULL, NULL, "T"), "both ");
  COR_CHECK_STR(query(cacheP, "urn:E2", NULL, NULL, "T"), "");
  COR_CHECK_STR(query(cacheP, NULL, NULL, "2$", "T"), "");
  COR_CHECK_STR(discover(cacheP, "urn:E2", NULL, "T", NULL), "");

  ldRegCacheRelease(cacheP);
  testRequestEnd();
}



// § 9.3.3: a redirect registration may be of attributes only - of any entity (§ 9.4.2: there is no EntityInfo to match)
COR_TEST(attributesOnly)
{
  testInit();
  ldDistributed = true;

  LdRegCache* cacheP = ldRegCacheCreate();
  char*       attrV[] = { "http://a/p", NULL };

  add(cacheP, "attrs", "redirect", "{'attributeNames':['http://a/p']}", "");

  COR_CHECK_STR(retrieve(cacheP, "urn:E1", "T", NULL, LdRegModeRedirect), "attrs ");
  COR_CHECK_STR(ldRegCacheLocalWriteConflict(cacheP, "urn:E1", NULL, NULL, attrV, &corRest.kalloc), "attrs");
  COR_CHECK_STR(discover(cacheP, "urn:E1", NULL, "T", "http://a/p"), "attrs ");
  COR_CHECK_STR(discover(cacheP, "urn:E1", NULL, "T", "http://a/q"), "");

  add(cacheP, "incl", "inclusive", "{'attributeNames':['http://a/p']}", "");
  COR_CHECK_STR(query(cacheP, "urn:E1", NULL, NULL, "T"), "incl ");

  ldRegCacheRelease(cacheP);
  testRequestEnd();
}



COR_TEST(matchingAQuery)
{
  testInit();
  ldDistributed = true;

  LdRegCache* cacheP = ldRegCacheCreate();

  add(cacheP, "type",    "inclusive", "{'entities':[{'type':'T'}]}", "");
  add(cacheP, "id",      "inclusive", "{'entities':[{'type':'T','id':'urn:E1'}]}", "");
  add(cacheP, "pattern", "inclusive", "{'entities':[{'type':'T','idPattern':'^urn:E[12]$'}]}", "");
  add(cacheP, "other",   "inclusive", "{'entities':[{'type':'U'}]}", "");
  add(cacheP, "gone",    "inclusive", "{'entities':[{'type':'T'}]}", "'expiresAt':'2023-11-14T22:13:20Z'");
  add(cacheP, "redir",   "redirect",  "{'entities':[{'type':'T'}]}", "");

  COR_CHECK_STR(query(cacheP, NULL, NULL, NULL, "T"),               "type id pattern ");
  COR_CHECK_STR(query(cacheP, NULL, NULL, NULL, NULL),              "type id pattern other ");
  COR_CHECK_STR(query(cacheP, "urn:E1", NULL, NULL, "T"),           "type id pattern ");
  COR_CHECK_STR(query(cacheP, "urn:E9", "urn:E2", NULL, "T"),       "type pattern ");
  COR_CHECK_STR(query(cacheP, "urn:E9", NULL, NULL, "T"),           "type ");
  COR_CHECK_STR(query(cacheP, NULL, NULL, "1$", "T"),               "type id pattern ");
  COR_CHECK_STR(query(cacheP, NULL, NULL, "7$", "T"),               "type pattern ");      // two patterns: not decidable, a match
  COR_CHECK_STR(query(cacheP, "urn:E1", NULL, "7$", "T"),           "type pattern ");      // both hold for an id
  COR_CHECK_STR(query(cacheP, NULL, NULL, "", "Z"),                 "");

  LdRegCacheItem** matchV = NULL;
  COR_CHECK_INT(ldRegCacheMatchForQuery(NULL, NULL, NULL, NULL, LdRegModeInclusive, &matchV), 0);
  COR_CHECK_INT(ldRegCacheMatchForQuery(cacheP, NULL, NULL, NULL, LdRegModeInclusive, NULL), 0);
  ldDistributed = false;
  COR_CHECK_STR(query(cacheP, NULL, NULL, NULL, "T"), "");

  ldRegCacheRelease(cacheP);
  testRequestEnd();
}



// § 12.3.3: whatever the mode, and with --distributed off
COR_TEST(discovery)
{
  testInit();

  LdRegCache* cacheP = ldRegCacheCreate();

  add(cacheP, "type",    "inclusive", "{'entities':[{'type':'T'}]}", "");
  add(cacheP, "id",      "exclusive", "{'entities':[{'type':'T','id':'urn:E1'}],'attributeNames':['http://a/p','http://a/q']}", "");
  add(cacheP, "pattern", "redirect",  "{'entities':[{'type':'T','idPattern':'^urn:E[12]$'}]}", "");
  add(cacheP, "second",  "auxiliary", "{'entities':[{'type':'U'}],'attributeNames':['http://a/p']},{'entities':[{'type':'T'}],'attributeNames':['http://a/q']}", "");
  add(cacheP, "gone",    "inclusive", "{'entities':[{'type':'T'}]}", "'expiresAt':'2023-11-14T22:13:20Z'");

  COR_CHECK_STR(discover(cacheP, NULL, NULL, NULL, NULL),        "type id pattern second ");
  COR_CHECK_STR(discover(cacheP, NULL, NULL, "T", NULL),         "type id pattern second ");
  COR_CHECK_STR(discover(cacheP, NULL, NULL, "U", NULL),         "second ");
  COR_CHECK_STR(discover(cacheP, NULL, NULL, "T", "http://a/q"),          "type id pattern second ");
  COR_CHECK_STR(discover(cacheP, NULL, NULL, "T", "http://a/p"),          "type id pattern ");      // the same RegistrationInfo has both
  COR_CHECK_STR(discover(cacheP, "urn:E1", NULL, "T", NULL),     "type id pattern second ");
  COR_CHECK_STR(discover(cacheP, "urn:E3", NULL, "T", NULL),     "type second ");
  COR_CHECK_STR(discover(cacheP, NULL, "1$", "T", NULL),         "type id pattern second ");
  COR_CHECK_STR(discover(cacheP, NULL, "2$", "T", NULL),         "type pattern second ");
  COR_CHECK_STR(discover(cacheP, NULL, "2$", "Z", NULL),         "");

  LdRegCacheItem** matchV = NULL;
  COR_CHECK_INT(ldRegCacheMatchForDiscovery(NULL, NULL, NULL, NULL, NULL, &matchV), 0);
  COR_CHECK_INT(ldRegCacheMatchForDiscovery(cacheP, NULL, NULL, NULL, NULL, NULL), 0);

  ldRegCacheRelease(cacheP);
  testRequestEnd();
}



// § 9.3.3: what an exclusive or a redirect registration covers is not written locally
COR_TEST(localWrites)
{
  testInit();

  LdRegCache* cacheP  = ldRegCacheCreate();
  char*       typeV[] = { "T", NULL };
  char*       pV[]    = { "http://a/x", "http://a/p", NULL };
  char*       qV[]    = { "http://a/q", NULL };
  uint64_t    now     = 1700000000000000001ULL;

  add(cacheP, "incl",  "inclusive", "{'entities':[{'type':'T'}]}", "");
  add(cacheP, "gone",  "exclusive", "{'entities':[{'type':'T','id':'urn:E1'}]}", "'expiresAt':'2023-11-14T22:13:20Z'");
  add(cacheP, "excl",  "exclusive", "{'entities':[{'type':'T','id':'urn:E1'}],'attributeNames':['http://a/p']}", "");
  add(cacheP, "redir", "redirect",  "{'entities':[{'type':'U'}]}", "");
  add(cacheP, "scope", "redirect",  "{'entities':[{'type':'S'}]}", "'scope':'/A'");

  COR_CHECK_STR(ldRegCacheLocalWriteConflict(cacheP, "urn:E1", typeV, NULL, pV, &corRest.kalloc), "excl");
  COR_CHECK(ldRegCacheLocalWriteConflict(cacheP, "urn:E1", typeV, NULL, qV, &corRest.kalloc)   == NULL);
  COR_CHECK(ldRegCacheLocalWriteConflict(cacheP, "urn:E1", typeV, NULL, NULL, &corRest.kalloc) == NULL);
  COR_CHECK(ldRegCacheLocalWriteConflict(cacheP, "urn:E2", typeV, NULL, pV, &corRest.kalloc)   == NULL);
  COR_CHECK(ldRegCacheLocalWriteConflict(NULL, "urn:E1", typeV, NULL, pV, &corRest.kalloc)     == NULL);
  COR_CHECK(ldRegCacheLocalWriteConflict(cacheP, NULL, typeV, NULL, pV, &corRest.kalloc)       == NULL);

  // Out of a payload
  struct { const char* entity; const char* regId; } v[] =
  {
    { "{'id':'urn:E1','type':'T','http://a/p':1}",                    "excl"  },
    { "{'id':'urn:E1','type':'T','scope':'/B','http://a/q':1}",       NULL    },
    { "{'id':'urn:E1','type':['T',7],'@context':'x','http://a/p':1}", "excl"  },
    { "{'id':'urn:E1','type':[7]}",                                   "redir" },
    { "{'type':'U'}",                                                 "redir" },
    { "{'type':'S'}",                                                 NULL    },
    { "{'type':'S','scope':'/A'}",                                    "scope" },
    { "{'type':'S','scope':['/B',7,'/A']}",                           "scope" },
    { "{'type':'S','scope':[7]}",                                     NULL    },
    { "[]",                                                           NULL    }
  };
  for (int i = 0; i < (int) (sizeof(v) / sizeof(v[0])); i++)
    COR_CHECK_STR(ldRegCacheLocalWriteConflictTree(cacheP, "urn:E1", J(v[i].entity), &corRest.kalloc), v[i].regId);
  COR_CHECK(ldRegCacheLocalWriteConflictTree(cacheP, "urn:E1", NULL, &corRest.kalloc) == NULL);

  // Who has the attribute alone
  COR_CHECK(ldRegCacheAttrExclusivelyClaimed(cacheP, "urn:E1", typeV, "http://a/p", now) == true);
  COR_CHECK(ldRegCacheAttrExclusivelyClaimed(cacheP, "urn:E1", typeV, "http://a/q", now) == false);
  COR_CHECK(ldRegCacheAttrExclusivelyClaimed(cacheP, "urn:E1", typeV, "http://a/q", now - 2) == true);     // "gone", before it was
  COR_CHECK(ldRegCacheAttrExclusivelyClaimed(cacheP, "urn:E2", typeV, "http://a/p", now) == false);
  COR_CHECK(ldRegCacheAttrExclusivelyClaimed(NULL, "urn:E1", typeV, "http://a/p", now) == false);

  // The registration's id is the caller's own copy; without an id or memory for it, a word for it
  ldRegCacheItemAdd(cacheP, J("{'contextSourceAlias':'a','mode':'redirect','information':[{'entities':[{'type':'N'}]}]}"), &corRest.kalloc);
  typeV[0] = "N";
  COR_CHECK_STR(ldRegCacheLocalWriteConflict(cacheP, "urn:E1", typeV, NULL, pV, &corRest.kalloc), "<no id>");
  COR_CHECK_STR(ldRegCacheLocalWriteConflict(cacheP, "urn:E1", typeV, NULL, pV, NULL), "<registration>");

  ldRegCacheRelease(cacheP);
  testRequestEnd();
}



COR_TEST(theCounters)
{
  testInit();

  LdRegCache*     cacheP = ldRegCacheCreate();
  LdRegCacheItem* itemP  = add(cacheP, "urn:R1", "inclusive", "", "");
  CorNode*        regP   = J("{'id':'urn:R1','status':'ok','timesSent':7,'timesFailed':1,'lastSuccess':'x','lastFailure':'y'}");

  // Never used: none of them - what a client says of them is ignored
  ldRegCountersInject(regP, itemP);
  COR_CHECK_STR(S(regP), "{'id':'urn:R1'}");

  itemP->timesSent   = 3;
  itemP->lastSuccess = 1700000000000000000ULL;
  ldRegCountersInject(regP, itemP);
  COR_CHECK_STR(S(regP), "{'id':'urn:R1','status':'ok','timesSent':3,'lastSuccess':'2023-11-14T22:13:20Z'}");

  itemP->timesFailed = 1;
  itemP->lastFailure = 1700000001000000000ULL;
  ldRegCountersInject(regP, itemP);
  COR_CHECK_STR(S(regP), "{'id':'urn:R1','status':'failed','timesSent':3,'timesFailed':1,'lastSuccess':'2023-11-14T22:13:20Z','lastFailure':'2023-11-14T22:13:21Z'}");

  itemP->lastFlushedSent = 2;
  LdRegCacheItem* newP = add(cacheP, "urn:R1", "inclusive", "", "");
  ldRegRunStateCarry(itemP, newP);
  COR_CHECK_INT(newP->timesSent, 3);
  COR_CHECK_INT(newP->timesFailed, 1);
  COR_CHECK_INT(newP->lastFlushedSent, 2);
  COR_CHECK(newP->lastFailure == itemP->lastFailure);

  ldRegCacheRelease(cacheP);
  testRequestEnd();
}



COR_TEST(removedAndPinned)
{
  testInit();
  ldDistributed = true;

  LdRegCache*      cacheP = ldRegCacheCreate();
  LdRegCacheItem*  aP     = add(cacheP, "urn:R1", "inclusive", "{'entities':[{'type':'T'}]}", "");
  LdRegCacheItem*  bP     = add(cacheP, "urn:R2", "inclusive", "{'entities':[{'type':'T'}]}", "");
  LdRegCacheItem*  cP     = add(cacheP, "urn:R3", "inclusive", "{'entities':[{'type':'T'}]}", "");
  LdRegCacheItem** matchV = NULL;
  int              n      = ldRegCacheMatchForRetrieve(cacheP, "urn:E", NULL, LdRegModeInclusive, &matchV);

  COR_CHECK_INT(n, 3);
  ldRegCacheItemPin(NULL);
  ldRegCacheItemUnpin(NULL);

  // Removed while a request is being forwarded to them
  COR_CHECK(ldRegCacheItemRemove(cacheP, "urn:R2") == true);
  COR_CHECK(ldRegCacheItemRemove(cacheP, "urn:R2") == false);
  COR_CHECK(ldRegCacheItemRemove(cacheP, "urn:R3") == true);
  COR_CHECK_INT(ldRegCacheItemsTotal(), 1);
  COR_CHECK_STR(bP->regId, "urn:R2");
  COR_CHECK_STR(cP->endpoint, "http://127.0.0.1:1");
  COR_CHECK(cacheP->last == aP);

  ldRegCacheItemUnpin(cP);                                // dropped by the caller
  ldRegCacheItemPin(cP);
  matchV[1] = cP;
  matchV[2] = bP;
  ldRegCacheMatchRelease(matchV, 2);                      // bP still pinned

  COR_CHECK(ldRegCacheItemRemove(cacheP, "urn:R1") == true);
  COR_CHECK(cacheP->retiredList == bP);
  COR_CHECK(cacheP->itemList == NULL);
  COR_CHECK_INT(ldRegCacheItemsTotal(), 0);

  ldRegCacheRelease(cacheP);
  testRequestEnd();
}



// -----------------------------------------------------------------------------
//
// The source's alias (TS 104-175 § 5.2.6.5.3 contextSourceAlias), asked for after the response
//
COR_TEST(theAliasIsProbed)
{
  testInit();
  testForwarding();

  const char*  answerV[] = { "HTTP/1.1 200 OK\r\nContent-Type: application/json\r\nContent-Length: 46\r\n\r\n{\"id\":\"urn:X\",\"contextSourceAlias\":\"broker-7\"}" };
  TestPeer     peer;
  LdRegCache*  cacheP = ldRegCacheCreate();
  char         json[256];

  testPeerStart(&peer, answerV, 1);

  snprintf(json, sizeof(json), "{'id':'urn:R1','endpoint':'%s'}", peer.url);
  LdRegCacheItem* itemP = ldRegCacheItemAdd(cacheP, J(json), &corRest.kalloc);
  COR_CHECK(itemP->csourceAlias == NULL);
  COR_CHECK_INT(corNgsild.probePendingN, 1);

  snprintf(json, sizeof(json), "{'id':'urn:R2','endpoint':'%s'}", peer.url);
  ldRegCacheItemAdd(cacheP, J(json), &corRest.kalloc);
  ldRegCacheItemRemove(cacheP, "urn:R2");                 // gone before it is asked

  snprintf(json, sizeof(json), "{'endpoint':'%s'}", peer.url);
  ldRegCacheItemAdd(cacheP, J(json), &corRest.kalloc);    // no id to find it by again
  COR_CHECK_INT(corNgsild.probePendingN, 2);

  ldRegCacheProbePending();
  COR_CHECK_INT(corNgsild.probePendingN, 0);
  COR_CHECK_STR(itemP->csourceAlias, "broker-7");
  COR_CHECK_INT(itemP->refCount, 0);
  COR_CHECK_INT(testPeerCount(&peer), 1);

  // The queue is full: the others are not asked
  for (int i = 0; i < PROBE_PENDING_MAX + 3; i++)
  {
    snprintf(json, sizeof(json), "{'id':'urn:R%d','endpoint':'%s'}", 100 + i, peer.url);
    ldRegCacheItemAdd(cacheP, J(json), &corRest.kalloc);
  }
  COR_CHECK_INT(corNgsild.probePendingN, PROBE_PENDING_MAX);
  ldRegCacheProbePending();
  COR_CHECK_INT(testPeerCount(&peer), 1 + PROBE_PENDING_MAX);
  COR_CHECK(ldRegCacheItemLookup(cacheP, "urn:R110")->csourceAlias == NULL);

  testPeerStop(&peer);
  ldRegCacheRelease(cacheP);
  testRequestEnd();
}



static LdRegCache* sharedP;
static int         bad;
static bool        stop;

static void* prober(void* vP)
{
  (void) vP;
  testRequest();
  corNgsild.probePendingV[0].cacheP = sharedP;
  corNgsild.probePendingV[0].regId  = strdup("urn:R1");
  corNgsild.probePendingN           = 1;
  ldRegCacheProbePending();
  testRequestEnd();
  return NULL;
}

// Two requests ask for the same source's alias (a create and a PATCH): one answer is kept, the other freed
COR_TEST(theAliasProbedTwiceAtOnce)
{
  testInit();
  testForwarding();

  const char* answerV[] = { "HTTP/1.1 200 OK\r\nContent-Type: application/json\r\nContent-Length: 46\r\n\r\n{\"id\":\"urn:X\",\"contextSourceAlias\":\"broker-7\"}" };
  TestPeer    peer;
  pthread_t   tidV[4];
  char        json[256];

  testPeerStart(&peer, answerV, 1);
  sharedP = ldRegCacheCreate();
  snprintf(json, sizeof(json), "{'id':'urn:R1','endpoint':'%s'}", peer.url);
  LdRegCacheItem* itemP = ldRegCacheItemAdd(sharedP, J(json), &corRest.kalloc);
  ldRegCacheProbePending();
  free(itemP->probedAlias);
  itemP->probedAlias = itemP->csourceAlias = NULL;

  pthread_mutex_lock(&peer.mutex);                        // no answer before all of them have asked
  for (int i = 0; i < 4; i++)
    pthread_create(&tidV[i], NULL, prober, NULL);
  usleep(100000);
  pthread_mutex_unlock(&peer.mutex);
  for (int i = 0; i < 4; i++)
    pthread_join(tidV[i], NULL);

  COR_CHECK_STR(itemP->csourceAlias, "broker-7");
  COR_CHECK_INT(testPeerCount(&peer), 5);

  testPeerStop(&peer);
  ldRegCacheRelease(sharedP);                             // a second alias would leak
  testRequestEnd();
}



static void* reader(void* vP)
{
  char* typeV[] = { "T", NULL };

  (void) vP;
  testRequest();
  while (__atomic_load_n(&stop, __ATOMIC_SEQ_CST) == false)
  {
    LdRegCacheItem** matchV;
    int              n = ldRegCacheMatchForQuery(sharedP, NULL, "^urn", typeV, LdRegModeInclusive, &matchV);

    for (int i = 0; i < n; i++)
    {
      if ((strncmp(matchV[i]->regId, "urn:R", 5) != 0) || (strcmp(matchV[i]->endpoint, "http://127.0.0.1:1") != 0))
        __atomic_add_fetch(&bad, 1, __ATOMIC_SEQ_CST);
    }
    if (n > 0)
      ldRegCacheMatchRelease(matchV, n);
    if (ldRegCacheAttrExclusivelyClaimed(sharedP, "urn:E1", typeV, "p", 0) == true)
      __atomic_add_fetch(&bad, 1, __ATOMIC_SEQ_CST);
    usleep(100);                                                        // the lock prefers readers: a writer needs a gap
  }
  testRequestEnd();
  return NULL;
}

COR_TEST(readersWithAWriter)
{
  pthread_t tidV[4];

  testInit();
  ldDistributed = true;
  sharedP       = ldRegCacheCreate();

  for (int i = 0; i < 4; i++)
    pthread_create(&tidV[i], NULL, reader, NULL);

  for (int i = 0; i < 2000; i++)
  {
    char id[32];

    snprintf(id, sizeof(id), "urn:R%d", i % 20);
    ldRegCacheWrLock(sharedP);
    ldRegCacheItemRemove(sharedP, id);
    add(sharedP, id, "inclusive", "{'entities':[{'type':'T','idPattern':'1$'}]}", "");
    ldRegCacheUnlock(sharedP);
    if ((i % 100) == 0)
      corAllocBufferReset(&corRest.kalloc, true);
  }

  __atomic_store_n(&stop, true, __ATOMIC_SEQ_CST);
  for (int i = 0; i < 4; i++)
    pthread_join(tidV[i], NULL);

  COR_CHECK_INT(bad, 0);
  COR_CHECK_INT(ldRegCacheItemsTotal(), 20);
  ldRegCacheItemRemove(sharedP, "urn:R0");
  COR_CHECK(sharedP->retiredList == NULL);

  ldRegCacheRelease(sharedP);
  testRequestEnd();
}



#if defined(__linux__)    // mocks
static void* noCalloc(size_t n, size_t size)
{
  (void) n;
  (void) size;
  return NULL;
}

COR_TEST(noMemoryForACache)
{
  callocMock = noCalloc;
  LdRegCache* cacheP = ldRegCacheCreate();
  callocMock = NULL;

  COR_CHECK(cacheP == NULL);
  ldRegCacheRdLock(NULL);
  ldRegCacheWrLock(NULL);
  ldRegCacheUnlock(NULL);
}
#endif  // mocks
