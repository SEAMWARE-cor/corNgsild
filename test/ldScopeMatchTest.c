//
// FILE            ldScopeMatchTest.c
//
// AUTHOR          Ken Zangelin
//
// Copyright 2026 Seamware
// SPDX-License-Identifier: Apache-2.0
//
// Scopes: TS 104-175 § 7.2.5 ('+' one level, '/#' the scope and everything below it) and § 5.2.7 (the leading '/' is optional)
//
#include <regex.h>                      // regcomp, regexec

#include "testNgsild.A.h"               // test*

#include "corNgsild/LdVocab.h"          // LD_VOCAB_*
#include "corNgsild/ldScopeMatch.h"     // Own interface



static const char* patternV[] = { "/#", "/Madrid", "/Madrid/#", "/Madrid/+", "/Madrid/+/Parque", "/+", "/+/#", "/+/Gardens", "/Madrid/Gardens/+/#", "/Madrid/G/#" };
static const char* scopeV[]   = { "/Madrid", "/Madrid/Gardens", "/Madrid/Gardens/Parque", "/Madrid/Sights/Parque", "/Madrid/Gardens/Parque/P1", "/Madri", "/Madrid2", "/CompanyA", "/CompanyA/Gardens", "/" };


COR_TEST(theSpecificationsExamples)
{
  // "Scope /Madrid/Gardens and the whole scope tree below"
  COR_CHECK(ldScopePatternMatch("/Madrid/Gardens/#", "/Madrid/Gardens"));
  COR_CHECK(ldScopePatternMatch("/Madrid/Gardens/#", "/Madrid/Gardens/ParqueNorte"));
  COR_CHECK(ldScopePatternMatch("/Madrid/Gardens/#", "/Madrid/Gardens/ParqueNorte/Parterre1"));
  COR_CHECK(ldScopePatternMatch("/Madrid/Gardens/#", "/Madrid")            == false);
  COR_CHECK(ldScopePatternMatch("/Madrid/Gardens/#", "/Madrid/GardensOld") == false);

  // "any other Scope with Madrid as first scope level and ParqueNorte as third scope level"
  COR_CHECK(ldScopePatternMatch("/Madrid/+/ParqueNorte", "/Madrid/Gardens/ParqueNorte"));
  COR_CHECK(ldScopePatternMatch("/Madrid/+/ParqueNorte", "/Madrid/Sights/ParqueNorte"));
  COR_CHECK(ldScopePatternMatch("/Madrid/+/ParqueNorte", "/Madrid/ParqueNorte")            == false);
  COR_CHECK(ldScopePatternMatch("/Madrid/+/ParqueNorte", "/Madrid/A/B/ParqueNorte")        == false);
  COR_CHECK(ldScopePatternMatch("/Madrid/+/ParqueNorte", "/Madrid/Gardens/ParqueNorte/P1") == false);
  COR_CHECK(ldScopePatternMatch("/Madrid/+/ParqueNorte", "/Madrid//ParqueNorte")           == false);

  // "/# matches any non-empty scope"
  COR_CHECK(ldScopePatternMatch("/#", "/Madrid/Gardens"));
  COR_CHECK(ldScopePatternMatch("/#", "") == false);

  COR_CHECK(ldScopePatternMatch("/Madrid", "/Madrid"));
  COR_CHECK(ldScopePatternMatch("/Madrid", "/Madrid/Gardens") == false);
  COR_CHECK(ldScopePatternMatch("/Madrid/Gardens", "/Madrid") == false);
  COR_CHECK(ldScopePatternMatch("/Madrid/+", "/Madrid/")      == false);
}


COR_TEST(regexes)
{
  static const struct { const char* pattern; const char* regex; } rV[] =
  {
    { "/Madrid",            "^/Madrid$" },
    { "/Madrid/#",          "^/Madrid(/.*)?$" },
    { "/Madrid/+/Parque",   "^/Madrid/[^/]+/Parque$" },
    { "/Madrid/+/#",        "^/Madrid/[^/]+(/.*)?$" },
    { "/#",                 ".+" },
    { "/a.b(c)[d]{e}\\^$|?*", "^/a\\.b\\(c\\)\\[d\\]\\{e\\}\\\\\\^\\$\\|\\?\\*$" },      // a stored scopeQ from before the grammar check
    { "",                   "^$" }
  };
  char buf[128];

  for (unsigned int ix = 0; ix < sizeof(rV) / sizeof(rV[0]); ix++)
  {
    COR_CHECK_INT(ldScopeToRegex(rV[ix].pattern, buf, sizeof(buf)), strlen(rV[ix].regex));
    COR_CHECK_STR(buf, rV[ix].regex);
  }
}


// -----------------------------------------------------------------------------
//
// The two ways to evaluate a pattern - in the broker, and as a regular expression in a store - agree
//
COR_TEST(theRegexMatchesWhatThePatternDoes)
{
  for (unsigned int pIx = 0; pIx < sizeof(patternV) / sizeof(patternV[0]); pIx++)
  {
    char    buf[128];
    regex_t regex;

    ldScopeToRegex(patternV[pIx], buf, sizeof(buf));
    COR_CHECK_INT(regcomp(&regex, buf, REG_EXTENDED | REG_NOSUB), 0);
    for (unsigned int sIx = 0; sIx < sizeof(scopeV) / sizeof(scopeV[0]); sIx++)
    {
      bool regexMatch = (regexec(&regex, scopeV[sIx], 0, NULL, 0) == 0);

      if (ldScopePatternMatch(patternV[pIx], scopeV[sIx]) != regexMatch)
        printf("  '%s' on '%s'\n", patternV[pIx], scopeV[sIx]);
      COR_CHECK_INT(ldScopePatternMatch(patternV[pIx], scopeV[sIx]), regexMatch);
    }
    regfree(&regex);
  }
}


// -----------------------------------------------------------------------------
//
// A buffer too small: nothing written past it, and a regular expression that matches no scope - half of one matches others
//
COR_TEST(everyBufferSize)
{
  static const char* longV[] = { "/Madrid/+/Parque", "/Madrid/#", "/#", "/a.b" };

  for (unsigned int pIx = 0; pIx < sizeof(longV) / sizeof(longV[0]); pIx++)
  {
    char full[128];
    int  len = ldScopeToRegex(longV[pIx], full, sizeof(full));

    for (int size = 1; size < 40; size++)
    {
      char* buf = malloc(size);
      int   n   = ldScopeToRegex(longV[pIx], buf, size);

      if (size > len)
      {
        COR_CHECK_INT(n, len);
        COR_CHECK_STR(buf, full);
      }
      else
      {
        regex_t regex;

        COR_CHECK_INT(n, -1);
        COR_CHECK(strlen(buf) < (size_t) size);
        if (size >= 3)
        {
          COR_CHECK_INT(regcomp(&regex, buf, REG_EXTENDED | REG_NOSUB), 0);
          COR_CHECK(regexec(&regex, "/Madrid/Gardens/Parque", 0, NULL, 0) != 0);
          regfree(&regex);
        }
      }
      free(buf);
    }
  }
}


COR_TEST(canonical)
{
  CorNode* treeP = testTree("{'id':'urn:b:1','" LD_VOCAB_SCOPE "':['Madrid/Gardens','/CompanyA','urn:ngsi-ld:null',3]}");

  ldScopeCanonicalize(treeP, &corRest.kalloc);

  CorNode* itemP = corTreeLookup(treeP, LD_VOCAB_SCOPE);
  COR_CHECK(itemP != NULL);
  if (itemP == NULL)
    return;
  itemP = itemP->value.head;
  COR_CHECK_STR(itemP->value.s, "/Madrid/Gardens");
  COR_CHECK_STR(itemP->next->value.s, "/CompanyA");
  COR_CHECK_STR(itemP->next->next->value.s, "urn:ngsi-ld:null");               // a deleted Scope, not one
  COR_CHECK_INT(itemP->next->next->next->value.i, 3);
}


COR_TEST(canonicalInABatch)
{
  char     json[256];

  snprintf(json, sizeof(json), "[{'id':'a:1','%s':'Madrid'},{'id':'a:2'},7,{'id':'a:3','%s':''}]", LD_VOCAB_SCOPE, LD_VOCAB_SCOPE);

  CorNode* treeP = testTree(json);
  ldScopeCanonicalize(treeP, &corRest.kalloc);
  COR_CHECK_STR(corTreeLookup(treeP->value.head, LD_VOCAB_SCOPE)->value.s, "/Madrid");
  COR_CHECK_STR(corTreeLookup(treeP->value.head->next->next->next, LD_VOCAB_SCOPE)->value.s, "/");
  ldScopeCanonicalize(NULL, &corRest.kalloc);
  ldScopeCanonicalize(testTree("'Madrid'"), &corRest.kalloc);
}
