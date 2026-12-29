//
// FILE            ldTreeMembersTest.c
//
// AUTHOR          Ken Zangelin
//
// Copyright 2026 Seamware
// SPDX-License-Identifier: Apache-2.0
//
// The small functions that add, remove or move members of an entity: ldStripSysAttrs, ldStripAtContext, ldAttrMember,
// ldExpiresAtPropagate, ldEntityFragment, ldObjectList, ldInstanceWritten, ldLinkedEntitiesHook, ldTermId
//
#include <sys/wait.h>                       // waitpid
#include <unistd.h>                         // fork

#include "testNgsild.B.h"                   // bTree, bText, ...

#include "corNgsild/ldAttrMember.h"         // ldAttrMembersStrip, ldTemporalMembersStrip
#include "corNgsild/ldEntityFragment.h"     // ldEntityFragmentForInfo
#include "corNgsild/ldExpiresAtPropagate.h" // ldExpiresAtPropagate
#include "corNgsild/ldInstanceWritten.h"    // ldInstanceWritten
#include "corNgsild/ldLinkedEntitiesHook.h" // ldLinkedEntitiesHookSet, ldLinkedEntitiesHookInvoke
#include "corNgsild/ldObjectList.h"         // ldObjectListWrap, ldObjectListUnwrap, ldListInputReduce
#include "corNgsild/ldStripAtContext.h"     // ldStripAtContext
#include "corNgsild/ldStripSysAttrs.h"      // ldStripSysAttrs
#include "corNgsild/ldTermId.h"             // ldTermId, ldNodeRename, ldTreeStampCanonical



// -----------------------------------------------------------------------------
//
// ldStripSysAttrs - the system attributes of an entity, its attributes and their sub-attributes; never inside a value
//
static const char* stripped(const char* text)
{
  CorNode* treeP = bTree(text);
  ldStripSysAttrs(treeP);
  return bText(treeP);
}

#define SYS  "'createdAt':1,'modifiedAt':2"

COR_TEST(stripSysAttrs)
{
  COR_CHECK_STR(stripped("{'id':'urn:E1'," SYS ",'expiresAt':3,'P':{'type':'Property','value':1," SYS ",'s':{'type':'Property','value':2," SYS "}}}"),
                "{'id':'urn:E1','expiresAt':3,'P':{'type':'Property','value':1,'s':{'type':'Property','value':2}}}");
  COR_CHECK_STR(stripped("{'id':'urn:E1','P':[{'value':1," SYS "},{'value':2," SYS "}]}"), "{'id':'urn:E1','P':[{'value':1},{'value':2}]}");
  COR_CHECK_STR(stripped("[{'id':'urn:E1'," SYS "},{'id':'urn:E2'," SYS ",'P':{'value':1," SYS "}},3]"), "[{'id':'urn:E1'},{'id':'urn:E2','P':{'value':1}},3]");
  COR_CHECK_STR(stripped("{'type':'Property','value':1," SYS "}"), "{'type':'Property','value':1}");
  COR_CHECK_STR(stripped("{'id':'urn:E1','value':{'type':'Property','value':1," SYS "}}"), "{'id':'urn:E1','value':{'type':'Property','value':1}}");
  COR_CHECK_STR(stripped("{'id':'urn:E1','expiresAtHistory':[{'value':1," SYS "}]}"), "{'id':'urn:E1','expiresAtHistory':[{'value':1," SYS "}]}");
  COR_CHECK_STR(stripped("3"), "3");
  ldStripSysAttrs(NULL);
}

COR_TEST(stripSysAttrsLeavesValues)                     // § 5.2.2.5: a value is the user's
{
#define SAME(text)  COR_CHECK_STR(stripped(text), text)
  SAME("{'id':'urn:E1','P':{'type':'Property','value':{" SYS ",'x':{" SYS "}}}}");
  SAME("{'id':'urn:E1','P':{'type':'Property','value':[{" SYS "},{" SYS "}]}}");
  SAME("{'id':'urn:E1','P':{'type':'JsonProperty','json':{" SYS "}}}");
  SAME("{'id':'urn:E1','P':{'type':'JsonProperty','json':[{" SYS "}]}}");
  SAME("{'id':'urn:E1','P':{'type':'ListProperty','valueList':[{" SYS "}]}}");
  SAME("{'type':'Property','value':{" SYS "}}");
  SAME("{'type':'Property','value':[{" SYS "}]}");
  SAME("[{'type':'Property','value':{" SYS "}},{'type':'Property','value':[{" SYS "}],'datasetId':'urn:d:1'}]");
}



// -----------------------------------------------------------------------------
//
// ldStripAtContext
//
COR_TEST(stripAtContext)
{
  CorNode* treeP = bTree("{'@context':'http://a','a':1,'b':{'@context':['x']},'c':[{'d':2,'@context':{}},[{'@context':3}],4]}");

  ldStripAtContext(treeP);
  COR_CHECK_STR(bText(treeP), "{'a':1,'b':{},'c':[{'d':2},[{}],4]}");
  ldStripAtContext(NULL);
}



// -----------------------------------------------------------------------------
//
// ldAttrMembersStrip, ldTemporalMembersStrip - what a client may not send in a temporal request: dropped from each instance
//
COR_TEST(temporalMembersStrip)
{
  CorNode* treeP = bTree("{'id':'urn:E1','createdAt':1,'^P':[{'value':1," SYS ",'deletedAt':3,'instanceId':'urn:i:1'},{'value':2,'instanceId':'x'},5],"
                         "'^Q':{'value':3,'deletedAt':4},'^R':6}");

  ldTemporalMembersStrip(treeP);
  COR_CHECK_STR(bText(treeP), "{'id':'urn:E1','createdAt':1,'^P':[{'value':1},{'value':2},5],'^Q':{'value':3},'^R':6}");

  ldTemporalMembersStrip(NULL);
  ldTemporalMembersStrip(bTree("[]"));
  ldAttrMembersStrip(NULL, LdSourceEntityRequest, LdAttrProperty);

  CorNode* attrP = bTree("{'type':'Property','value':1," SYS ",'instanceId':'x'}");
  ldAttrMembersStrip(attrP, LdSourceEntityRequest, LdAttrProperty);
  COR_CHECK_STR(bText(attrP), "{'type':'Property','value':1,'instanceId':'x'}");
}



// -----------------------------------------------------------------------------
//
// ldExpiresAtPropagate - § 8.5.2: an entity's expiresAt on each of its attributes, unless they expire before
//
static const char* propagated(const char* text)
{
  CorNode* treeP = bTree(text);
  ldExpiresAtPropagate(treeP, &corRest.kalloc);
  return bText(treeP);
}

COR_TEST(expiresAtPropagate)
{
#define DAY(d)  "'2030-01-" d "T00:00:00Z'"
  COR_CHECK_STR(propagated("{'id':'urn:E1','type':'T','scope':'/a'," SYS ",'deletedAt':1,'@x':{},'expiresAt':" DAY("05")
                           ",'P':{'@none':{'value':1},'urn:d:1':{'value':2,'expiresAt':" DAY("03") "},'urn:d:2':{'expiresAt':" DAY("07") "},'n':1},'Q':5}"),
                "{'id':'urn:E1','type':'T','scope':'/a'," SYS ",'deletedAt':1,'@x':{},'expiresAt':" DAY("05")
                ",'P':{'@none':{'value':1,'expiresAt':" DAY("05") "},'urn:d:1':{'value':2,'expiresAt':" DAY("03") "},'urn:d:2':{'expiresAt':" DAY("05") "},'n':1},'Q':5}");

  // a reified one; and what is no time is left
  COR_CHECK_STR(propagated("{'expiresAt':" DAY("05") ",'P':{'a':{'expiresAt':{'type':'Property','value':" DAY("07") "}},'b':{'expiresAt':{'value':1}},"
                           "'c':{'expiresAt':true},'d':{'expiresAt':'soon'}}}"),
                "{'expiresAt':" DAY("05") ",'P':{'a':{'expiresAt':{'type':'Property','value':" DAY("05") "}},'b':{'expiresAt':{'value':1}},"
                "'c':{'expiresAt':true},'d':{'expiresAt':'soon'}}}");

  // the database's form
  COR_CHECK_STR(propagated("{'expiresAt':50,'P':{'a':{},'b':{'expiresAt':60},'c':{'expiresAt':40}}}"),
                "{'expiresAt':50,'P':{'a':{'expiresAt':50},'b':{'expiresAt':50},'c':{'expiresAt':40}}}");

  // no expiresAt, or none that is a time
  COR_CHECK_STR(propagated("{'P':{'a':{}}}"),                    "{'P':{'a':{}}}");
  COR_CHECK_STR(propagated("{'expiresAt':true,'P':{'a':{}}}"),   "{'expiresAt':true,'P':{'a':{}}}");
  COR_CHECK_STR(propagated("[]"), "[]");
  ldExpiresAtPropagate(NULL, NULL);

  CorNode* namelessP = bTree("{'expiresAt':50,'P':{'a':{}}}");
  namelessP->value.tail->name = NULL;
  ldExpiresAtPropagate(namelessP, &corRest.kalloc);
  COR_CHECK_STR(bText(namelessP->value.tail->value.head), "{}");
}

COR_TEST(expiresAtOfTwoForms)                           // the entity's in the database's form, an attribute's as text - and the other way
{
  COR_CHECK_STR(propagated("{'expiresAt':1893801600000000000,'P':{'a':{'expiresAt':" DAY("07") "},'b':{'expiresAt':" DAY("01") "},"
                           "'c':{'expiresAt':{'value':" DAY("07") "}}}}"),
                "{'expiresAt':1893801600000000000,'P':{'a':{'expiresAt':1893801600000000000},'b':{'expiresAt':" DAY("01") "},"
                "'c':{'expiresAt':{'value':1893801600000000000}}}}");
  COR_CHECK_STR(propagated("{'expiresAt':" DAY("05") ",'P':{'a':{'expiresAt':1893974400000000000}}}"),
                "{'expiresAt':" DAY("05") ",'P':{'a':{'expiresAt':1893801600000000000}}}");
}



// -----------------------------------------------------------------------------
//
// ldEntityFragmentForInfo - the part of an entity that a registration covers
//
COR_TEST(entityFragment)
{
#define ENTITY "{'id':'urn:E1','type':'T','@context':'http://a','^P':{'value':1},'^Q':2,'scope':'/a'}"
  bInit();
  char*     names[] = { (char*) B_PREFIX "Q", (char*) B_PREFIX "Z", NULL };
  char*     none[]  = { (char*) B_PREFIX "Z", NULL };
  LdRegInfo info    = { 0 };
  CorNode*  entityP = bTree(ENTITY);

  info.attributeNamesV = names;
  COR_CHECK_STR(bText(ldEntityFragmentForInfo(entityP, &info, &corRest.kalloc, false)), "{'id':'urn:E1','type':'T','@context':'http://a','^Q':2}");
  COR_CHECK_STR(bText(entityP), ENTITY);
  COR_CHECK_STR(bText(ldEntityFragmentForInfo(entityP, &info, &corRest.kalloc, true)),  "{'id':'urn:E1','type':'T','@context':'http://a','^Q':2}");
  COR_CHECK_STR(bText(entityP), "{'id':'urn:E1','type':'T','@context':'http://a','^P':{'value':1},'scope':'/a'}");

  info.attributeNamesV = none;
  COR_CHECK(ldEntityFragmentForInfo(entityP, &info, &corRest.kalloc, true) == NULL);

  info.attributeNamesV = NULL;                          // every attribute - and the @context once, and still on the entity
  entityP = bTree(ENTITY);
  COR_CHECK_STR(bText(ldEntityFragmentForInfo(entityP, &info, &corRest.kalloc, false)),
                "{'id':'urn:E1','type':'T','@context':'http://a','^P':{'value':1},'^Q':2,'scope':'/a'}");
  COR_CHECK_STR(bText(ldEntityFragmentForInfo(entityP, &info, &corRest.kalloc, true)),
                "{'id':'urn:E1','type':'T','@context':'http://a','^P':{'value':1},'^Q':2,'scope':'/a'}");
  COR_CHECK_STR(bText(entityP), "{'id':'urn:E1','type':'T','@context':'http://a'}");
  COR_CHECK(ldEntityFragmentForInfo(entityP, &info, &corRest.kalloc, true) == NULL);     // nothing left of it
  COR_CHECK_STR(bText(ldEntityFragmentForInfo(bTree("{'^P':1}"), &info, &corRest.kalloc, true)), "{'^P':1}");

  COR_CHECK(ldEntityFragmentForInfo(NULL, &info, &corRest.kalloc, true)    == NULL);
  COR_CHECK(ldEntityFragmentForInfo(entityP, NULL, &corRest.kalloc, true)  == NULL);
  COR_CHECK(ldEntityFragmentForInfo(entityP, &info, NULL, true)            == NULL);

  CorNode* namelessP = bTree("{'^P':1}");
  namelessP->value.head->name = NULL;
  info.attributeNamesV = names;
  COR_CHECK(ldEntityFragmentForInfo(namelessP, &info, &corRest.kalloc, true) == NULL);
}



// -----------------------------------------------------------------------------
//
// ldObjectList - objectList: [{"object": <URI>}] on the wire, [<URI>] inside
//
static const char* wrapped(CorNode* treeP)
{
  ldObjectListWrap(treeP, &corRest.kalloc);
  return bText(treeP);
}

static const char* reduced(const char* text)
{
  CorNode* treeP = bTree(text);
  ldListInputReduce(treeP);
  return bText(treeP);
}

COR_TEST(objectListWrap)
{
  COR_CHECK_STR(wrapped(bTree("{'R':{'type':'ListRelationship','objectList':['urn:x:1','urn:x:2'],'previousObjectList':['urn:x:3']}}")),
                "{'R':{'type':'ListRelationship','objectList':[{'object':'urn:x:1'},{'object':'urn:x:2'}],'previousObjectList':[{'object':'urn:x:3'}]}}");
  COR_CHECK_STR(wrapped(bTree("[{'R':[{'objectList':[{'object':'urn:x:1'},'urn:ngsi-ld:null']}]},1]")),
                "[{'R':[{'objectList':[{'object':'urn:x:1'},'urn:ngsi-ld:null']}]},1]");
  COR_CHECK_STR(wrapped(bTree("{'R':{'objectList':'urn:ngsi-ld:null','valueList':'urn:ngsi-ld:null','previousValueList':[1]}}")),
                "{'R':{'objectList':['urn:ngsi-ld:null'],'valueList':['urn:ngsi-ld:null'],'previousValueList':[1]}}");
  ldObjectListWrap(NULL, NULL);
  COR_CHECK_STR(wrapped(bTree("1")), "1");
}

COR_TEST(objectListInAValueIsTheUsers)
{
  COR_CHECK_STR(wrapped(bTree("{'P':{'type':'Property','value':{'objectList':['a']}},'J':{'json':{'objectList':['a']}},'V':{'valueList':[{'objectList':['a']}]}}")),
                "{'P':{'type':'Property','value':{'objectList':['a']}},'J':{'json':{'objectList':['a']}},'V':{'valueList':[{'objectList':['a']}]}}");
  COR_CHECK_STR(reduced("{'P':{'type':'Property','value':{'objectList':[{'object':'a'}]}}}"), "{'P':{'type':'Property','value':{'objectList':[{'object':'a'}]}}}");
}

COR_TEST(objectListOfAHeapTree)                         // its strings are 32-byte nodes, too small to become objects where they are
{
  CorNode* treeP = bHeap(bTree("{'R':{'objectList':['urn:x:1','urn:x:2']},'S':{'objectList':'urn:ngsi-ld:null'}}"));

  ldObjectListWrap(treeP, NULL);
  COR_CHECK_STR(bText(treeP), "{'R':{'objectList':[{'object':'urn:x:1'},{'object':'urn:x:2'}]},'S':{'objectList':['urn:ngsi-ld:null']}}");
  corTreeFree(treeP);
}

COR_TEST(listInputReduce)
{
  COR_CHECK_STR(reduced("{'R':{'objectList':[{'object':'urn:x:1'},'urn:x:2',{'object':'a','b':1},{'object':1},{'a':'b'},{}]}}"),
                "{'R':{'objectList':['urn:x:1','urn:x:2',{'object':'a','b':1},{'object':1},{'a':'b'},{}]}}");
  COR_CHECK_STR(reduced("[{'R':{'objectList':[{'object':'urn:ngsi-ld:null'}]}},{'V':{'valueList':['urn:ngsi-ld:null']}},1]"),
                "[{'R':{'objectList':'urn:ngsi-ld:null'}},{'V':{'valueList':'urn:ngsi-ld:null'}},1]");
  COR_CHECK_STR(reduced("{'V':{'valueList':[]},'W':{'valueList':[1]},'X':{'valueList':['a']},'Y':{'valueList':['a','urn:ngsi-ld:null']}}"),
                "{'V':{'valueList':[]},'W':{'valueList':[1]},'X':{'valueList':['a']},'Y':{'valueList':['a','urn:ngsi-ld:null']}}");
  ldListInputReduce(NULL);
  COR_CHECK_STR(reduced("1"), "1");
  ldObjectListUnwrap(NULL);
  ldObjectListUnwrap(bTree("{}"));
}

COR_TEST(attributesNamedLikeValueKeys)                  // in an entity, a member named json or vocab is an attribute like any other
{
#define JSON_ATTR(list)  "{'id':'urn:E1','type':'T','json':{'type':'ListRelationship','objectList':" list "},'P':[{'type':'ListRelationship','objectList':" list "}]}"
  COR_CHECK_STR(wrapped(bTree(JSON_ATTR("['urn:x:1']"))),    JSON_ATTR("[{'object':'urn:x:1'}]"));
  COR_CHECK_STR(reduced(JSON_ATTR("[{'object':'urn:x:1'}]")), JSON_ATTR("['urn:x:1']"));
}



// -----------------------------------------------------------------------------
//
// ldInstanceWritten - was this instance written by the request?
//
COR_TEST(instanceWritten)
{
  bInit();                                              // the request's time: T0
#define WRITTEN(pre, post)  ldInstanceWritten(bTree(pre), bTree(post), "@none")
#define NOW                 "1700000000000000000"
  COR_CHECK(WRITTEN("{'@none':{'modifiedAt':1}}",             "{'@none':{'modifiedAt':1}}")             == false);
  COR_CHECK(WRITTEN("{'@none':{'modifiedAt':1}}",             "{'@none':{'modifiedAt':2}}")             == true);
  COR_CHECK(WRITTEN("{'@none':{'modifiedAt':1}}",             "{'urn:d:1':{'modifiedAt':1}}")           == true);
  COR_CHECK(WRITTEN("{'urn:d:1':{'modifiedAt':1}}",           "{'urn:d:1':{'modifiedAt':2}}")           == false);
  COR_CHECK(WRITTEN("{'@none':{'v':1}}",                      "{'@none':{'v':1}}")                      == true);
  COR_CHECK(WRITTEN("{'@none':{'modifiedAt':'x'}}",           "{'@none':{'modifiedAt':1}}")             == true);
  COR_CHECK(WRITTEN("{'@none':{'v':1,'modifiedAt':" NOW "}}", "{'@none':{'v':1,'modifiedAt':" NOW "}}") == false);
  COR_CHECK(WRITTEN("{'@none':{'v':1,'modifiedAt':" NOW "}}", "{'@none':{'v':2,'modifiedAt':" NOW "}}") == true);
  COR_CHECK(ldInstanceWritten(NULL, NULL, "@none")                 == false);
  COR_CHECK(ldInstanceWritten(NULL, bTree("{'@none':{}}"), "@none") == true);
}



// -----------------------------------------------------------------------------
//
// ldLinkedEntitiesHook
//
static int hookCalls = 0;

static void linkedEntities(CorNode* dataP, const char* mode, int joinLevel, bool sysAttrs, void* tenantP)
{
  ++hookCalls;
  COR_CHECK_STR(bText(dataP), "[1]");
  COR_CHECK_STR(mode, "flat");
  COR_CHECK_INT(joinLevel, 3);
  COR_CHECK(sysAttrs == true);
  COR_CHECK(tenantP == &hookCalls);
}

COR_TEST(linkedEntitiesHook)
{
  CorNode* dataP = bTree("[1]");

  ldLinkedEntitiesHookInvoke(dataP, "flat", 3, true, &hookCalls);
  COR_CHECK_INT(hookCalls, 0);
  ldLinkedEntitiesHookSet(linkedEntities);
  ldLinkedEntitiesHookInvoke(dataP, "flat", 3, true, &hookCalls);
  ldLinkedEntitiesHookInvoke(NULL,  "flat", 3, true, &hookCalls);
  ldLinkedEntitiesHookInvoke(dataP, NULL,   3, true, &hookCalls);
  ldLinkedEntitiesHookInvoke(dataP, "flat", 3, true, NULL);
  COR_CHECK_INT(hookCalls, 1);
}



// -----------------------------------------------------------------------------
//
// ldTermId - the core term a node's name is, however it is written; looked up once
//
COR_TEST(termId)
{
  CorNode* treeP = bTree("{'type':1,'https://uri.etsi.org/ngsi-ld/observedAt':2,'ngsi-ld:unitCode':3,'nothing':4,'^P':5}");
  CorTerm  ids[] = { CorTermType, CorTermObservedAt, CorTermUnitCode, CorTermNone, CorTermNone };
  int      ix    = 0;

  for (CorNode* nodeP = treeP->value.head; nodeP != NULL; nodeP = nodeP->next, ix++)
  {
    COR_CHECK_INT(ldTermId(nodeP), ids[ix]);
    COR_CHECK_INT(ldTermId(nodeP), ids[ix]);            // from the node
    COR_CHECK_INT(nodeP->termId, (ids[ix] == CorTermNone) ? LD_TERM_NOT_CORE : ids[ix]);
  }

  ldNodeRename(treeP->value.head, "object");
  COR_CHECK_INT(ldTermId(treeP->value.head), CorTermObject);
  COR_CHECK_INT(ldTermIdLookup(bTree("1")), CorTermNone);                 // no name
}

COR_TEST(treeStampCanonical)
{
  CorNode* treeP = bTree("{'type':'T','^P':{'@none':{'value':{'object':1},'@type':2,'@id':4}},'list':[{'scope':3}]}");

  ldTreeStampCanonical(treeP);

  CorNode* typeP     = treeP->value.head;
  CorNode* attrP     = typeP->next;
  CorNode* instanceP = attrP->value.head;
  CorNode* valueP    = instanceP->value.head;
  COR_CHECK_INT(typeP->termId,                             CorTermType);
  COR_CHECK_INT(attrP->termId,                             LD_TERM_NOT_CORE);
  COR_CHECK_INT(instanceP->termId,                         LD_TERM_NOT_CORE);
  COR_CHECK_INT(valueP->termId,                            CorTermValue);
  COR_CHECK_INT(valueP->value.head->termId,                CorTermObject);
  COR_CHECK_INT(valueP->next->termId,                      CorTermType);
  COR_CHECK_INT(valueP->next->next->termId,                CorTermId);
  COR_CHECK_INT(treeP->value.tail->value.head->value.head->termId, CorTermScope);

  typeP->termId = CorTermId;                            // stamped already: left as it is
  ldTreeStampCanonical(treeP);
  COR_CHECK_INT(typeP->termId, CorTermId);
}

#ifdef DEBUG
COR_TEST(staleTermIdStopsADebugBuild)                   // a node renamed without ldNodeRename
{
  CorNode* treeP = bTree("{'type':1}");

  ldTermId(treeP->value.head);
  treeP->value.head->name = (char*) "object";

  fflush(stdout);
  pid_t pid = fork();
  if (pid == 0)
  {
    ldTermId(treeP->value.head);
    _exit(0);
  }

  int status = 0;
  waitpid(pid, &status, 0);
  COR_CHECK(WIFSIGNALED(status));
}
#endif
