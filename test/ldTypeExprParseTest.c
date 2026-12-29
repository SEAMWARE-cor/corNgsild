//
// FILE            ldTypeExprParseTest.c
//
// AUTHOR          Ken Zangelin
//
// Copyright 2026 Seamware
// SPDX-License-Identifier: Apache-2.0
//
// The Entity Type selection language: TS 104-175 § 7.2.2
//
#include "testNgsild.A.h"               // test*

#include "corNgsild/LdTypeExpr.h"       // Own interface



// -----------------------------------------------------------------------------
//
// text - an expression as groups, the default @context's prefix left out: "a;b|c"
//
static char text[1024];

static const char* exprText(LdTypeExpr* exprP)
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
      const char* type = exprP->groupV[gIx].typeV[ix];

      if (ix > 0)
        strcat(text, ";");
      strcat(text, (strncmp(type, VOCAB, sizeof(VOCAB) - 1) == 0) ? &type[sizeof(VOCAB) - 1] : type);
    }
    COR_CHECK(exprP->groupV[gIx].typeV[exprP->groupV[gIx].count] == NULL);
    if (exprP->groupV[gIx].count > 1)
      simple = false;
  }
  COR_CHECK_INT(exprP->isSimple, simple);
  return text;
}

static const char* parse(const char* type)
{
  char*       p     = testExact(type);
  LdTypeExpr* exprP = ldTypeExprParse(p, &corRest.kalloc);
  LdTypeExpr* heapP = ldTypeExprParse(p, NULL);                                  // on the heap: a subscription's

  free(p);
  exprText(heapP);
  char heapText[sizeof(text)];
  strcpy(heapText, text);

  const char* s = exprText(exprP);
  COR_CHECK_INT(exprP == NULL, heapP == NULL);
  if (exprP != NULL)
    COR_CHECK_STR(heapText, s);
  ldTypeExprFree(heapP);

  return s;
}


COR_TEST(theSpecificationsExamples)
{
  testRequest("/");
  COR_CHECK_STR(parse("Building|House"), "Building|House");
  COR_CHECK_STR(parse("Building,House"), "Building|House");
  COR_CHECK_STR(parse("(Home;Vehicle)"), "Home;Vehicle");
  COR_CHECK_STR(parse("(Home;Vehicle)|Motorhome"), "Home;Vehicle|Motorhome");
  COR_CHECK_STR(parse("(Home;Vehicle),Motorhome"), "Home;Vehicle|Motorhome");
  testAccepted();
}


COR_TEST(accepted)
{
  testRequest("/");
  COR_CHECK_STR(parse("A"), "A");
  COR_CHECK_STR(parse("(A)"), "A");
  COR_CHECK_STR(parse("(A|B)"), "A|B");
  COR_CHECK_STR(parse("((A|B))"), "A|B");
  COR_CHECK_STR(parse("((A;B)|C)"), "A;B|C");
  COR_CHECK_STR(parse("(A;B)|(C;D)"), "A;B|C;D");
  COR_CHECK_STR(parse("A|(B)"), "A|B");
  COR_CHECK_STR(parse("https://example.org/Building|A"), "https://example.org/Building|A");
  testAccepted();
  COR_CHECK(ldTypeExprParse(NULL, &corRest.kalloc) == NULL);
  COR_CHECK(ldTypeExprParse("", &corRest.kalloc) == NULL);
  ldTypeExprFree(NULL);
}


COR_TEST(refused)
{
  static const struct { const char* type; const char* detail; } badV[] =
  {
    { "|",           "empty type name" },
    { "A|",          "empty type name" },
    { ",A",          "empty type name" },
    { "A||B",        "empty type name" },
    { "(A;)",        "empty type name" },
    { "(;A)|B",      "empty type name" },
    { "()",          "empty type name" },
    { "A|()",        "empty type name" },
    { "(A",          "unclosed parenthesis" },
    { "(",           "unclosed parenthesis" },
    { "A|(B;C",      "unclosed parenthesis" },
    { ")",           "misplaced parenthesis" },
    { "A)",          "misplaced parenthesis" },
    { "(A;(B;C))|D", "misplaced parenthesis" },
    { "A(B)",        "misplaced parenthesis" },
    { "(A)B",        "misplaced parenthesis" },
    { "(A)(B)",      "misplaced parenthesis" }
  };

  testRequest("/");
  for (unsigned int ix = 0; ix < sizeof(badV) / sizeof(badV[0]); ix++)
  {
    COR_CHECK_STR(parse(badV[ix].type), NULL);
    if (testBad(badV[ix].detail) == false)
      printf("  type '%s'\n", badV[ix].type);
  }
}


// -----------------------------------------------------------------------------
//
// "EntityType is either a valid name as specified in clause 5.2.2.3 or a URI"
//
COR_TEST(notAName)
{
  static const char* badV[] = { "1Building", "Buil ding", "A|B=C", "(A;B-C)", "Buil.ding" };

  testRequest("/");
  for (unsigned int ix = 0; ix < sizeof(badV) / sizeof(badV[0]); ix++)
  {
    ldTypeExprParse(badV[ix], &corRest.kalloc);
    testBad("§ 5.2.2.3");
  }
}


COR_TEST(everyByteAndEveryLength)
{
  const char* s   = "((Ab;Cd)|Ef,Gh)";
  int         len = strlen(s);

  testRequest("/");
  for (int cut = 1; cut < len; cut++)
  {
    char* p = testExact(s);
    p[cut]  = 0;
    COR_CHECK_STR(parse(p), NULL);
    testBad("parenthesis");
    free(p);
  }
  for (int ix = 0; ix < len; ix++)
  {
    for (int c = 1; c < 256; c++)
    {
      char* p = testExact(s);
      p[ix]   = (char) c;
      const char* parsed = parse(p);
      if (parsed == NULL)
        COR_CHECK(corRest.out.problemType != NULL);
      testProblemClear();
      free(p);
    }
  }
}


static void* longAndDeep(void* arg)
{
  int   size = 200000;
  char* s    = malloc(size + 1);

  testStateUsed = 0;
  testRequest("/");

  // parentheses around parentheses: read in one go, not once per pair
  memset(s, '(', size / 2);
  memset(&s[size / 2], ')', size / 2);
  s[size / 2 - 1] = 'A';
  s[size - 1]     = 0;
  s[size]         = 0;
  LdTypeExpr* exprP = ldTypeExprParse(s, NULL);
  COR_CHECK_STR(exprText(exprP), "A");
  ldTypeExprFree(exprP);
  testAccepted();

  for (int ix = 0; ix < 60000; ix += 2)
    memcpy(&s[ix], "A,", 2);
  s[59999] = 0;
  exprP = ldTypeExprParse(s, NULL);
  COR_CHECK((exprP != NULL) && (exprP->groupCount == 30000));
  ldTypeExprFree(exprP);
  testAccepted();

  free(s);
  corRestStateRelease();
  return NULL;
}

COR_TEST(longAndDeepOnASmallStack)
{
  testSmallStack(longAndDeep, NULL);
}
