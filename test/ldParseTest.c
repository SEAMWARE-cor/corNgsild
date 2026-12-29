//
// FILE            ldParseTest.c
//
// AUTHOR          Ken Zangelin
//
// Copyright 2026 Seamware
// SPDX-License-Identifier: Apache-2.0
//
// The hook of the JSON parser: the term of every member, and "@id" / "@type" as "id" / "type"
//
#include "corJson/corJsonRender.h"      // corJsonFastRender

#include "corNgsild/ldParse.h"          // ldPrePayloadParseHook, ldParseKeyHook, ldParseAliasesApply
#include "corNgsild/ldTermId.h"         // LD_TERM_NOT_CORE

#include "testNgsild.A.h"               // test*
#include "mocks.h"                      // callocMock



// -----------------------------------------------------------------------------
//
// aliased - a body once its aliases are applied; NULL if it is refused
//
static const char* aliased(const char* json)
{
  static char buf[4096];
  CorNode*    treeP = testTree(json);

  if (ldParseAliasesApply() == false)
    return NULL;

  corJsonFastRender(treeP, buf);
  for (char* p = buf; *p != 0; p++)
  {
    if (*p == '"')
      *p = '\'';
  }
  return buf;
}


COR_TEST(terms)
{
  CorNode* treeP = testTree("{'@id': 1, 'type': 2, 'observedAt': 3, 'myName': 4, 'https://a.b/c': 5}");

  static const uint16_t termV[] = { CorTermId, CorTermType, CorTermObservedAt, LD_TERM_NOT_CORE, LD_TERM_NOT_CORE };
  int ix = 0;
  for (CorNode* nodeP = treeP->value.head; nodeP != NULL; nodeP = nodeP->next, ix++)
    COR_CHECK_INT(nodeP->termId, termV[ix]);
  COR_CHECK_INT(ix, 5);
}


COR_TEST(aliases)
{
  COR_CHECK_STR(aliased("{'@id':'urn:e:1','@type':'T','p':{'@type':'Property','value':1}}"),
                "{'id':'urn:e:1','type':'T','p':{'type':'Property','value':1}}");
  COR_CHECK_STR(aliased("[{'@id':'a','p':[{'@type':'Property','s':{'@type':'Property'}}],'@type':'T'},{'@id':'b'}]"),
                "[{'id':'a','p':[{'type':'Property','s':{'type':'Property'}}],'type':'T'},{'id':'b'}]");
  COR_CHECK_STR(aliased("{'entities':[{'@type':'T'}],'endpoint':{'x':{'@id':1}}}"), "{'entities':[{'type':'T'}],'endpoint':{'x':{'id':1}}}");

  // Inside a value the names are somebody's own JSON
  static const char* asIs[] =
  {
    "{'p':{'value':{'@type':'x','@id':'y','a':{'@type':'z'},'b':[{'@id':1}]}}}",
    "{'p':{'json':[[{'@type':'x'}]]}}",
    "{'p':{'valueList':[{'a':[{'@type':'x'}]}],'languageMap':{'@id':1}}}",
    "{'@context':{'a':{'@id':'urn:x','@type':'@id'}}}",
    "{'p':{'@type':'DateTime','@value':'2026-01-01T00:00:00Z'}}",
    "{'p':{'@value':5,'@type':'xsd:integer'}}"
  };
  for (unsigned int ix = 0; ix < sizeof(asIs) / sizeof(asIs[0]); ix++)
    COR_CHECK_STR(aliased(asIs[ix]), asIs[ix]);

  // ... and after it they are not
  COR_CHECK_STR(aliased("{'p':{'value':{'a':{'b':{'@id':1}}},'s':{'@type':'Property'}},'r':{'@type':'Property'}}"),
                "{'p':{'value':{'a':{'b':{'@id':1}}},'s':{'type':'Property'}},'r':{'type':'Property'}}");
}


COR_TEST(bothSpellings)
{
  COR_CHECK_STR(aliased("{'id':'a','@id':'b'}"), NULL);
  testBad("Duplicate 'id' / '@id' in the payload");
  COR_CHECK_STR(aliased("{'@type':'a','type':'b'}"), NULL);
  testBad("Duplicate 'type' / '@type' in the payload");
  COR_CHECK_STR(aliased("{'room':{'@type':'a','type':'b'}}"), NULL);
  testBad("Duplicate 'type' / '@type' in 'room'");
  COR_CHECK_STR(aliased("{'room':[{'@type':'a','type':'b'}]}"), NULL);
  testBad("Duplicate 'type' / '@type' in 'an array item'");

  // The name as it was sent, also when the body has been expanded in between
  CorNode* treeP = testTree("{'room':{'@type':'a','type':'b'}}");
  corLdExpandTree(treeP, corLdCoreContext(), &corRest.kalloc);
  COR_CHECK_INT(ldParseAliasesApply(), false);
  testBad("Duplicate 'type' / '@type' in 'room'");

  corNgsild.contextP = NULL;
  treeP = testTree("{'room':{'@type':'a','type':'b'}}");
  corNgsild.contextP = NULL;
  corLdExpandTree(treeP, corLdCoreContext(), &corRest.kalloc);
  COR_CHECK_INT(ldParseAliasesApply(), false);
  testBad("Duplicate 'type' / '@type' in 'room'");
}


//
// More aliases than the first list has room for, and containers deeper than the levels followed
//
COR_TEST(manyAndDeep)
{
  char* json = malloc(200 * 40);
  char* want = malloc(200 * 40);
  int   len  = sprintf(json, "[");
  int   out  = sprintf(want, "[");

  for (int ix = 0; ix < 200; ix++)
  {
    len += sprintf(&json[len], "%s{'@id':%d,'@type':1}", (ix == 0) ? "" : ",", ix);
    out += sprintf(&want[out], "%s{'id':%d,'type':1}",   (ix == 0) ? "" : ",", ix);
  }
  strcpy(&json[len], "]");
  strcpy(&want[out], "]");
  COR_CHECK_STR(aliased(json), want);

  len = 0;
  for (int ix = 0; ix < 90; ix++)
    len += sprintf(&json[len], "{'a%d':", ix);
  len += sprintf(&json[len], "{'@id':1}");
  for (int ix = 0; ix < 90; ix++)
    json[len++] = '}';
  json[len] = 0;
  COR_CHECK(aliased(json) != NULL);

  free(json);
  free(want);
}


// An NGSI-LD service has its body read with the hook, another service (a plugin's) has not
COR_TEST(aRequest)
{
  static CorRestService ngsild = { .ldOp = LdOpCreateEntity };
  static CorRestService other;

  testRequest("/ngsi-ld/v1/entities");
  corRest.corJsonP = corJsonCreate(&corRest.corJson, &corRest.kalloc);
  ldPrePayloadParseHook();
  COR_CHECK(corRest.corJsonP->keyF == NULL);

  corRest.serviceP = &other;
  ldPrePayloadParseHook();
  COR_CHECK(corRest.corJsonP->keyF == NULL);
  COR_CHECK(corNgsild.parseP == NULL);

  corRest.serviceP = &ngsild;
  ldPrePayloadParseHook();
  COR_CHECK(corRest.corJsonP->keyF == ldParseKeyHook);
  COR_CHECK((corNgsild.parseP != NULL) && (corNgsild.parseP->aliasN == 0));
}


#if defined(__linux__)    // mocks
static void* noMemory(size_t count, size_t size)
{
  return NULL;
}


COR_TEST(outOfMemory)
{
  testRequest("/");
  LdParseState* stateP     = (LdParseState*) corAlloc(&corRest.kalloc, sizeof(LdParseState));
  CorNode*      containerP = testTree("{'@id': 1}");
  CorNode*      nodeP      = containerP->value.head;

  corNgsild.parseP = NULL;
  COR_CHECK_INT(ldParseAliasesApply(), true);
  COR_CHECK_INT(ldParseKeyHook(corRest.corJsonP, containerP, nodeP, 1), true);

  // The list of aliases cannot grow
  corNgsild.parseP = stateP;
  stateP->aliasMax = 100000;
  stateP->aliasN   = 100000;
  callocMock       = noMemory;
  COR_CHECK_INT(ldParseKeyHook(corRest.corJsonP, containerP, nodeP, 1), true);
  callocMock       = NULL;
  COR_CHECK_INT(stateP->aliasMax, 100000);
}
#endif  // mocks
