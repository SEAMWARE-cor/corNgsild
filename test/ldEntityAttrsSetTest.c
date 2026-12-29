//
// FILE            ldEntityAttrsSetTest.c
//
// AUTHOR          Ken Zangelin
//
// Copyright 2026 Seamware
// SPDX-License-Identifier: Apache-2.0
// Append, Update Attributes and Partial Attribute Update - TS 104-175 § 8.4.2, § 10.2.3.4, § 10.2.4.4: ldEntityAttrsSet
#include "testNgsild.B.h"               // bDb, bFragment, bSorted, bHeap

#include "corNgsild/ldEntityAttrsSet.h" // ldEntityAttrsSet
#include "corNgsild/LdAttrType.h"       // LdAttrProperty



static LdMergeReport report;

//
// setAs - the entity after the fragment; also on the malloc heap, as a store in RAM does it - with the same result
//
static CorNode* setAs(CorNode* dbP, CorNode* fragmentP, bool overwriteScope)
{
  const char* before = bText(fragmentP);
  CorNode*    heapP  = bHeap(dbP);

  memset(&report, 0, sizeof(report));
  ldEntityAttrsSet(heapP, fragmentP, overwriteScope, B_NOW + 1, NULL, NULL);
  ldEntityAttrsSet(dbP,   fragmentP, overwriteScope, B_NOW + 1, &report, &corRest.kalloc);
  COR_CHECK_STR(bText(heapP), bText(dbP));
  COR_CHECK_STR(bText(fragmentP), before);
  corTreeFree(heapP);
  return dbP;
}

static const char* set(const char* entity, const char* fragment)
{
  return bSorted(setAs(bDb(entity), bFragment(fragment), true));
}

static const char* reported(void)                       // "attr:reason ..."
{
  static char buf[1024];

  buf[0] = 0;
  for (CorNode* cP = (report.changes != NULL) ? report.changes->value.head : NULL; cP != NULL; cP = cP->next)
  {
    const char* attr = corTreeLookup(cP, "attr")->value.s;
    if (strncmp(attr, B_PREFIX, sizeof(B_PREFIX) - 1) == 0)
      attr = &attr[sizeof(B_PREFIX) - 1];
    snprintf(&buf[strlen(buf)], sizeof(buf) - strlen(buf), "%s%s:%s%s", (buf[0] == 0) ? "" : " ", attr, corTreeLookup(cP, "reason")->value.s,
             (corTreeLookup(cP, "preValue") != NULL) ? "+" : "");
  }
  return buf;
}

#define NULLV     "'urn:ngsi-ld:null'"
#define ID        "'id':'urn:E1','type':'T'"
#define DB(attrs, modified)  "{" attrs "'createdAt':T0,'id':'urn:E1','modifiedAt':" modified ",'type':'^T'}"
#define P(value, created, modified)  "'^P':{'@none':{'createdAt':" created ",'modifiedAt':" modified ",'type':'Property','value':" value "}},"
#define E1        "{" ID ",'P':{'type':'Property','value':1}}"



COR_TEST(appended)
{
  COR_CHECK_STR(set("{" ID "}", "{'P':{'type':'Property','value':1}}"), DB(P("1", "T1", "T1"), "T1"));
  COR_CHECK_STR(reported(), "P:attributeCreated");
}

COR_TEST(replaced)                                      // the whole instance; createdAt stays
{
  COR_CHECK_STR(set("{" ID ",'P':{'type':'Property','value':{'a':1},'unitCode':'MTR','Q':{'type':'Property','value':7}}}", "{'P':{'type':'Property','value':{'b':2}}}"),
                DB(P("{'^b':2}", "T0", "T1"), "T1"));
  COR_CHECK_STR(reported(), "P:attributeModified+");
  COR_CHECK_STR(bSorted(corTreeLookup(report.changes->value.head, "preValue")),
                "{'@none':{'^Q':{'createdAt':T0,'modifiedAt':T0,'type':'Property','value':7},'createdAt':T0,'modifiedAt':T0,'type':'Property','unitCode':'MTR','value':{'^a':1}}}");
}

COR_TEST(deleted)
{
  COR_CHECK_STR(set(E1, "{'P':" NULLV "}"), DB("", "T1"));
  COR_CHECK_STR(reported(), "P:attributeDeleted+");
  COR_CHECK_STR(set(E1, "{'P':{'type':'Property','value':" NULLV "}}"), DB("", "T1"));
  COR_CHECK_STR(reported(), "P:attributeDeleted+");
  COR_CHECK_STR(set("{" ID ",'P':{'type':'LanguageProperty','languageMap':{'en':'x'}}}", "{'P':{'type':'LanguageProperty','languageMap':{'@none':" NULLV "}}}"), DB("", "T1"));
  COR_CHECK_STR(reported(), "P:attributeDeleted+");
}

COR_TEST(nothingToDelete)                               // nothing changes: no new time, nothing reported, and no Null stored
{
  const char* nullV[] = { "{'Q':" NULLV "}", "{'Q':{'type':'Property','value':" NULLV "}}", "{'Q':{'type':'LanguageProperty','languageMap':{'@none':" NULLV "}}}",
                          "{'Q':{'type':'Relationship','object':" NULLV ",'datasetId':'urn:d:1'}}", "{'P':{'type':'Property','value':" NULLV ",'datasetId':'urn:d:1'}}" };
  for (int i = 0; i < 5; i++)
  {
    COR_CHECK_STR(set(E1, nullV[i]), DB(P("1", "T0", "T0"), "T0"));
    COR_CHECK_STR(reported(), "");
  }
}

#define INSTANCES "{" ID ",'P':[{'type':'Property','value':1},{'type':'Property','value':2,'datasetId':'urn:d:2'}]}"
#define NONE(value, created, modified)     "'@none':{'createdAt':" created ",'modifiedAt':" modified ",'type':'Property','value':" value "}"
#define INST(n, value, created, modified)  "'urn:d:" n "':{'createdAt':" created ",'modifiedAt':" modified ",'type':'Property','value':" value "}"

COR_TEST(instances)                                     // § 10.2.3.4: each by its datasetId, the others as they were
{
  COR_CHECK_STR(set(INSTANCES, "{'P':{'type':'Property','value':7,'datasetId':'urn:d:2'}}"),  DB("'^P':{" NONE("1", "T0", "T0") "," INST("2", "7", "T0", "T1") "},", "T1"));
  COR_CHECK_STR(set(INSTANCES, "{'P':{'type':'Property','value':7}}"),                        DB("'^P':{" NONE("7", "T0", "T1") "," INST("2", "2", "T0", "T0") "},", "T1"));
  COR_CHECK_STR(set(INSTANCES, "{'P':{'type':'Property','value':7,'datasetId':'urn:d:3'}}"),
                DB("'^P':{" NONE("1", "T0", "T0") "," INST("2", "2", "T0", "T0") "," INST("3", "7", "T1", "T1") "},", "T1"));
  COR_CHECK_STR(set(INSTANCES, "{'P':[{'type':'Property','value':" NULLV "},{'type':'Property','value':" NULLV ",'datasetId':'urn:d:7'}]}"),
                DB("'^P':{" INST("2", "2", "T0", "T0") "},", "T1"));
  COR_CHECK_STR(reported(), "P:attributeModified+");
  COR_CHECK_STR(set(INSTANCES, "{'P':[{'type':'Property','value':" NULLV "},{'type':'Property','value':" NULLV ",'datasetId':'urn:d:2'}]}"), DB("", "T1"));
  COR_CHECK_STR(reported(), "P:attributeDeleted+");
  COR_CHECK_STR(set("{" ID "}", "{'P':[{'type':'Property','value':3},{'type':'Property','value':" NULLV ",'datasetId':'urn:d:2'}]}"), DB(P("3", "T1", "T1"), "T1"));
}

COR_TEST(nullSubAttributes)                             // § 5.4.1 ex. 4: "removing the providedBy Relationship of the batteryLevel Property"
{
  const char* expected = DB(P("7", "T0", "T1"), "T1");

  COR_CHECK_STR(set("{" ID ",'P':{'type':'Property','value':1,'Q':{'type':'Relationship','object':'urn:a:b'}}}",
                    "{'P':{'type':'Property','value':7,'Q':" NULLV ",'unitCode':" NULLV "}}"), expected);
  COR_CHECK_STR(set(E1, "{'P':{'type':'Property','value':7,'Q':{'type':'Relationship','object':" NULLV "}}}"), expected);
  COR_CHECK_STR(set("{" ID "}", "{'P':{'type':'Property','value':7,'Q':" NULLV "}}"), DB(P("7", "T1", "T1"), "T1"));
  COR_CHECK_STR(set(INSTANCES, "{'P':{'type':'Property','value':7,'datasetId':'urn:d:3','Q':" NULLV "}}"),
                DB("'^P':{" NONE("1", "T0", "T0") "," INST("2", "2", "T0", "T0") "," INST("3", "7", "T1", "T1") "},", "T1"));
}

COR_TEST(languageMapWithDefault)                        // only the default is the Null: not the Null of the attribute
{
  CorNode* dbP = bDb("{" ID ",'P':{'type':'LanguageProperty','languageMap':{'fr':'y'}}}");
  setAs(dbP, bTree("{'^P':{'@none':{'type':'LanguageProperty','value':{'@none':" NULLV ",'en':'x'}}}}"), true);
  COR_CHECK(corTreeLookup(dbP, B_PREFIX "P") != NULL);
}

COR_TEST(types)                                         // the union: § 10.2.3.4
{
  COR_CHECK_STR(set("{" ID "}", "{'type':'U'}"),           "{'createdAt':T0,'id':'urn:E1','modifiedAt':T1,'type':['^T','^U']}");
  COR_CHECK_STR(reported(), "type:entityModified");
  COR_CHECK_STR(set("{" ID "}", "{'type':['U','T','V']}"), "{'createdAt':T0,'id':'urn:E1','modifiedAt':T1,'type':['^T','^U','^V']}");
  COR_CHECK_STR(set("{" ID "}", "{'type':'T'}"),           "{'createdAt':T0,'id':'urn:E1','modifiedAt':T1,'type':'^T'}");
  COR_CHECK_STR(set("{'id':'urn:E1','type':['T','U']}", "{'type':['U','V']}"), "{'createdAt':T0,'id':'urn:E1','modifiedAt':T1,'type':['^T','^U','^V']}");
  COR_CHECK_STR(bSorted(setAs(bTree("{'id':'x'}"), bTree("{'type':'^T'}"), true)), "{'id':'x','modifiedAt':T1,'type':'^T'}");
}

static int childCount(CorNode* containerP)
{
  int n = 0;
  for (CorNode* p = containerP->value.head; p != NULL; p = p->next)
    ++n;
  return n;
}

COR_TEST(manyTypesAndScopes)
{
  char* text = (char*) malloc(4096);
  int   len  = sprintf(text, "{'type':['T0'");

  for (int i = 1; i < 50; i++)
    len += sprintf(&text[len], ",'T%d'", i);
  len += sprintf(&text[len], "],'scope':['/s0'");
  for (int i = 1; i < 50; i++)
    len += sprintf(&text[len], ",'/s%d'", i);
  sprintf(&text[len], "]}");

  CorNode* dbP = setAs(bDb("{" ID ",'scope':'/a'}"), bFragment(text), false);
  COR_CHECK_INT(childCount(corTreeLookup(dbP, "type")),  51);
  COR_CHECK_INT(childCount(corTreeLookup(dbP, "scope")), 51);
  free(text);
}

COR_TEST(scopes)
{
#define SCOPED(scope) "{'createdAt':T0,'id':'urn:E1','modifiedAt':T1," scope "'type':'^T'}"
#define SCOPE(entity, fragment, overwrite)  bSorted(setAs(bDb("{" ID entity "}"), bFragment(fragment), overwrite))
  COR_CHECK_STR(SCOPE(",'scope':'/a'", "{'scope':'/b'}", true),              SCOPED("'scope':'/b',"));
  COR_CHECK_STR(reported(), "scope:entityModified");
  COR_CHECK_STR(SCOPE("",              "{'scope':'/b'}", true),              SCOPED("'scope':'/b',"));
  COR_CHECK_STR(SCOPE("",              "{'scope':'/b'}", false),             SCOPED("'scope':'/b',"));
  COR_CHECK_STR(SCOPE(",'scope':'/a'", "{'scope':'/b'}", false),             SCOPED("'scope':['/a','/b'],"));
  COR_CHECK_STR(SCOPE(",'scope':'/a'", "{'scope':'/a'}", false),             SCOPED("'scope':'/a',"));
  COR_CHECK_STR(SCOPE(",'scope':['/a','/b']", "{'scope':['/c','/a']}", false), SCOPED("'scope':['/a','/b','/c'],"));
  COR_CHECK_STR(SCOPE(",'scope':['/a','/b']", "{'scope':" NULLV "}", false), SCOPED(""));
  COR_CHECK_STR(SCOPE("",              "{'scope':" NULLV "}", true),         SCOPED(""));
}

COR_TEST(expiresAt)
{
  COR_CHECK_STR(set("{" ID "}", "{'expiresAt':'2030-01-01T00:00:00Z'}"),
                "{'createdAt':T0,'expiresAt':1893456000000000000,'id':'urn:E1','modifiedAt':T1,'type':'^T'}");
  COR_CHECK_STR(reported(), "expiresAt:entityModified");
  COR_CHECK_STR(set("{" ID ",'expiresAt':'2029-01-01T00:00:00Z'}", "{'expiresAt':'2030-01-01T00:00:00Z'}"),
                "{'createdAt':T0,'expiresAt':1893456000000000000,'id':'urn:E1','modifiedAt':T1,'type':'^T'}");
  COR_CHECK_STR(set("{" ID ",'expiresAt':'2029-01-01T00:00:00Z'}", "{'expiresAt':" NULLV "}"), DB("", "T1"));
  COR_CHECK_STR(reported(), "expiresAt:attributeDeleted");
  COR_CHECK_STR(set("{" ID "}", "{'expiresAt':" NULLV "}"), DB("", "T1"));
}

COR_TEST(inheritedTimes)                                // a store that keeps an object's times only where they differ
{
  CorNode* dbP   = bTree("{'id':'urn:E1','createdAt':5,'^P':{'@none':{'value':1,'^Q':{'value':2,'createdAt':6}}},'^R':{'@none':{'value':1}}}");
  CorNode* noneP = corTreeLookup(dbP, B_PREFIX "P")->value.head;
  CorNode* rP    = corTreeLookup(dbP, B_PREFIX "R")->value.head;
  noneP->flags = rP->flags = 0x0C;                      // both times inherited
  noneP->kind  = rP->kind  = LdAttrProperty;            // the type is in the node

  setAs(dbP, bFragment("{'P':{'type':'Property','value':3},'R':{'type':'Property','value':3}}"), true);
  noneP = corTreeLookup(dbP, B_PREFIX "P")->value.head;
  COR_CHECK_INT(noneP->flags & 0x0C, 0x04);             // createdAt still is, modifiedAt is its own
  COR_CHECK_STR(bSorted(noneP), "{'modifiedAt':T1,'type':'Property','value':3}");
  COR_CHECK_STR(bSorted(corTreeLookup(report.changes->value.head, "preValue")),
                "{'@none':{'^Q':{'createdAt':6,'value':2},'createdAt':5,'modifiedAt':5,'type':'Property','value':1}}");
}

COR_TEST(notFragments)
{
  CorNode* dbP = bDb(E1);
  const char* before = bText(dbP);

  ldEntityAttrsSet(NULL, bTree("{}"), true, 1, NULL, &corRest.kalloc);
  ldEntityAttrsSet(dbP, NULL, true, 1, NULL, &corRest.kalloc);
  ldEntityAttrsSet(dbP, bTree("[]"), true, 1, NULL, &corRest.kalloc);
  ldEntityAttrsSet(dbP, bTree("{}"), true, 1, NULL, &corRest.kalloc);
  ldEntityAttrsSet(dbP, bTree("{'id':'urn:other','^P':7}"), true, 1, NULL, &corRest.kalloc);
  ldEntityAttrsSet(dbP, bTree("{'^P':{'@none':7}}"), true, 1, NULL, &corRest.kalloc);
  COR_CHECK_STR(bText(dbP), before);
}

COR_TEST(twiceIsOnce)
{
  const char* fragment = "{'P':[{'type':'Property','value':7},{'type':'Property','value':" NULLV ",'datasetId':'urn:d:2'}],'Q':{'type':'Relationship','object':'urn:a:b'},"
                         "'type':'U','scope':'/x'}";
  CorNode*    dbP      = setAs(bDb(INSTANCES), bFragment(fragment), false);
  const char* once     = bSorted(dbP);
  COR_CHECK_STR(bSorted(setAs(dbP, bFragment(fragment), false)), once);
}

COR_TEST(fragmentWithoutTimes)                          // one that is not from ldApiEntityToDbModel: an instance has its times
{
  CorNode* targetP = bDb(E1);
  setAs(targetP, bTree("{'^Q':{'@none':{'type':'Property','value':2}}}"), true);
  COR_CHECK_STR(bSorted(corTreeLookup(targetP, B_PREFIX "Q")), "{'@none':{'createdAt':T1,'modifiedAt':T1,'type':'Property','value':2}}");
}
