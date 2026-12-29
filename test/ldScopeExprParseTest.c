//
// FILE            ldScopeExprParseTest.c
//
// AUTHOR          Ken Zangelin
//
// Copyright 2026 Seamware
// SPDX-License-Identifier: Apache-2.0
//
// scopeQ: TS 104-175 § 7.2.5; a stored Scope: § 5.2.7
//
#include "testNgsild.A.h"               // test*

#include "corNgsild/LdScopeExpr.h"      // Own interface



// -----------------------------------------------------------------------------
//
// text - an expression as groups: "a;b|c"
//
static char text[1024];

static const char* exprText(LdScopeExpr* exprP)
{
  if (exprP == NULL)
    return NULL;

  text[0] = 0;
  bool simple = true;
  for (int gIx = 0; gIx < exprP->groupCount; gIx++)
  {
    if (gIx > 0)
      strcat(text, "|");
    for (int ix = 0; ix < exprP->groupV[gIx].count; ix++)
    {
      if (ix > 0)
        strcat(text, ";");
      strcat(text, exprP->groupV[gIx].scopeV[ix]);
    }
    COR_CHECK(exprP->groupV[gIx].scopeV[exprP->groupV[gIx].count] == NULL);
    if (exprP->groupV[gIx].count > 1)
      simple = false;
  }
  COR_CHECK_INT(exprP->isSimple, simple);
  return text;
}

static const char* parse(const char* scopeQ)
{
  char*        p     = testExact(scopeQ);
  LdScopeExpr* exprP = ldScopeExprParse(p, &corRest.kalloc);

  free(p);
  return exprText(exprP);
}


COR_TEST(theSpecificationsExamples)
{
  testRequest("/");
  COR_CHECK_STR(parse("/Madrid"), "/Madrid");
  COR_CHECK_STR(parse("/Madrid/Gardens/#"), "/Madrid/Gardens/#");
  COR_CHECK_STR(parse("/Madrid/+/ParqueNorte"), "/Madrid/+/ParqueNorte");
  COR_CHECK_STR(parse("(/Madrid/Districts;/CompanyA)"), "/Madrid/Districts;/CompanyA");
  COR_CHECK_STR(parse("(/Madrid/Districts;/CompanyA)|CompanyB"), "/Madrid/Districts;/CompanyA|/CompanyB");
  COR_CHECK_STR(parse("(/Madrid/Districts;/CompanyA),CompanyB"), "/Madrid/Districts;/CompanyA|/CompanyB");
  COR_CHECK_STR(parse("/#"), "/#");
  testAccepted();
}


COR_TEST(accepted)
{
  testRequest("/");
  COR_CHECK_STR(parse("/A,/B|/C"), "/A|/B|/C");
  COR_CHECK_STR(parse("/+/#"), "/+/#");
  COR_CHECK_STR(parse("+"), "/+");
  COR_CHECK_STR(parse("(/A)"), "/A");
  COR_CHECK_STR(parse("(/A/#;/B)|(/C;/D;/E_1)"), "/A/#;/B|/C;/D;/E_1");
  COR_CHECK_STR(parse("/caf\xc3\xa9/\xe6\xb8\xa9"), "/caf\xc3\xa9/\xe6\xb8\xa9");
  COR_CHECK_STR(parse("/A/#|/B"), "/A/#|/B");
  testAccepted();
  COR_CHECK(ldScopeExprParse(NULL, &corRest.kalloc) == NULL);
  COR_CHECK(ldScopeExprParse("", &corRest.kalloc) == NULL);
}


COR_TEST(refused)
{
  static const struct { const char* scopeQ; const char* detail; } badV[] =
  {
    { "(/A;/B",       "unbalanced parenthesis" },
    { "/A)",          "unbalanced parenthesis" },
    { ")/A(",         "unbalanced parenthesis" },
    { "/",            "empty scope level" },
    { "/A//B",        "empty scope level" },
    { "/A/",          "empty scope level" },
    { "/A,",          "empty scope level" },
    { "|/A",          "empty scope level" },
    { "(/A;)",        "empty scope level" },
    { "()",           "empty scope level" },
    { "#",            "empty scope level" },
    { "/1A",          "starts with a letter" },
    { "/_A",          "starts with a letter" },
    { "/A/1",         "starts with a letter" },
    { "/A-B",         "does not allow" },
    { "/A.B",         "does not allow" },
    { "/A B",         "does not allow" },
    { "/A+",          "does not allow" },
    { "/+A",          "'+' is a whole scope level" },
    { "/++",          "separated by" },
    { "/A;/B",        "needs parentheses" },
    { "(/A;/B);/C",   "separated by" },
    { "(/A|/B)",      "closed by ')'" },
    { "((/A;/B))",    "empty scope level" },
    { "(/A;(/B;/C))", "empty scope level" },
    { "/#/A",         "empty scope level" },
    { "/A/#/B",       "only as the last level" },
    { "/A/#x",        "only as the last level" },
    { "/A/##",        "only as the last level" },
    { "/+#",          "only as the last level" },
    { "(/A)#",        "only as the last level" }
  };

  testRequest("/");
  for (unsigned int ix = 0; ix < sizeof(badV) / sizeof(badV[0]); ix++)
  {
    COR_CHECK_STR(parse(badV[ix].scopeQ), NULL);
    if (testBad(badV[ix].detail) == false)
      printf("  scopeQ '%s'\n", badV[ix].scopeQ);
  }
}


// -----------------------------------------------------------------------------
//
// What a subscription in the database may hold, from before the grammar was checked
//
COR_TEST(stored)
{
  testRequest("/");
  COR_CHECK_STR(exprText(ldScopeExprParseStored("/A;/B", &corRest.kalloc)), "/A;/B");
  COR_CHECK_STR(exprText(ldScopeExprParseStored("/A-1", &corRest.kalloc)), "/A-1");
  testAccepted();
  COR_CHECK(ldScopeExprParseStored("/A;", &corRest.kalloc) == NULL);
  testBad("empty scope pattern");
  COR_CHECK(ldScopeExprParseStored("/A,,/B", &corRest.kalloc) == NULL);
  testBad("empty scope pattern");
  COR_CHECK(ldScopeExprParseStored("(/A", &corRest.kalloc) == NULL);
  testBad("unbalanced");
}


COR_TEST(aScopeOfAnEntity)
{
  static const char* goodV[] = { "/Madrid", "Madrid", "/Madrid/Gardens/ParqueNorte", "/CompanyA/OrganizationB/UnitC", "a_1/b2", "\xc3\xa9t\xc3\xa9" };
  static const char* badV[]  = { "", "/", "//A", "/A/", "/A//B", "/1", "/_a", "/A-B", "/A B", "/A/+", "/#", "+", "/A,/B", "/A;B", "urn:x" };

  for (unsigned int ix = 0; ix < sizeof(goodV) / sizeof(goodV[0]); ix++)
    COR_CHECK_STR(ldScopeSyntax(goodV[ix]), NULL);
  for (unsigned int ix = 0; ix < sizeof(badV) / sizeof(badV[0]); ix++)
  {
    char* p = testExact(badV[ix]);
    if (ldScopeSyntax(p) == NULL)
      printf("  scope '%s'\n", p);
    COR_CHECK(ldScopeSyntax(p) != NULL);
    free(p);
  }
}


COR_TEST(everyByteAndEveryLength)
{
  const char* s   = "(/A/#;/B/+)|/C1,/D";
  int         len = strlen(s);

  testRequest("/");
  for (int cut = 1; cut < len; cut++)
  {
    char* p = testExact(s);
    p[cut]  = 0;
    COR_CHECK_INT(parse(p) != NULL, (cut == 11) || (cut == 14) || (cut == 15));
    COR_CHECK_INT(corRest.out.problemType == NULL, (cut == 11) || (cut == 14) || (cut == 15));
    testProblemClear();
    free(p);
  }
  for (int stored = 0; stored < 2; stored++)
  {
    for (int ix = 0; ix < len; ix++)
    {
      for (int c = 1; c < 256; c++)
      {
        char* p = testExact(s);
        p[ix]   = (char) c;
        LdScopeExpr* exprP = (stored == 1) ? ldScopeExprParseStored(p, &corRest.kalloc) : ldScopeExprParse(p, &corRest.kalloc);
        COR_CHECK_INT(exprP == NULL, corRest.out.problemType != NULL);
        testProblemClear();
        free(p);
      }
    }
  }
}


static void* longAndDeep(void* arg)
{
  int   size = 60000;
  char* s    = malloc(size + 1);

  testStateUsed = 0;
  testRequest("/");
  memset(s, '(', size);
  s[size] = 0;
  COR_CHECK(ldScopeExprParse(s, &corRest.kalloc) == NULL);
  testBad("unbalanced");

  for (int ix = 0; ix < size; ix += 3)
    memcpy(&s[ix], "/A,", 3);
  s[size - 1] = 0;
  LdScopeExpr* exprP = ldScopeExprParse(s, &corRest.kalloc);
  COR_CHECK((exprP != NULL) && (exprP->groupCount == size / 3));
  testAccepted();
  free(s);
  corRestStateRelease();
  return NULL;
}

COR_TEST(longAndDeepOnASmallStack)
{
  testSmallStack(longAndDeep, NULL);
}
