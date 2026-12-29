//
// FILE            ldQRenderTest.c
//
// AUTHOR          Ken Zangelin
//
// Copyright 2026 Seamware
// SPDX-License-Identifier: Apache-2.0
//
// A parsed q as text again: to the client (compacted), to a Context Source (in a URL) and to the database (ldQRenderStored)
//
#include "testNgsild.A.h"               // test*
#include "testNgsildQ.A.h"              // treeText
#include "mocks.h"                      // callocMock

#include "corNgsild/LdQ.h"              // LdQNode
#include "corNgsild/ldQParse.h"         // ldQParse
#include "corNgsild/ldQRender.h"        // Own interface



// -----------------------------------------------------------------------------
//
// rendered - q, parsed and rendered for a client
//
static const char* rendered(const char* q)
{
  return ldQRender(ldQParse(q, &corRest.kalloc), corLdCoreContext(), &corRest.kalloc, true);
}


// -----------------------------------------------------------------------------
//
// roundTrip - the q means the same after each way it is rendered and read back
//
static void roundTripAt(const char* q, int line)
{
  LdQNode* nodeP = ldQParse(q, &corRest.kalloc);

  corUnitTestCheck(nodeP != NULL, q, __FILE__, line);
  if (nodeP == NULL)
    return;

  char tree[8192];
  strcpy(tree, treeText(nodeP));

  const char* client = ldQRender(nodeP, corLdCoreContext(), &corRest.kalloc, true);
  corUnitTestCheckStr(treeText(ldQParse(client, &corRest.kalloc)), tree, client, __FILE__, line);

  const char* url = ldQRender(nodeP, corLdCoreContext(), &corRest.kalloc, false);
  corUnitTestCheckStr(treeText(ldQParse(url, &corRest.kalloc)), tree, url, __FILE__, line);

  const char* stored = ldQRenderStored(nodeP, &corRest.kalloc);
  corUnitTestCheckStr(treeText(ldQParseStored(stored, &corRest.kalloc)), tree, stored, __FILE__, line);
  testAccepted();
}
#define roundTrip(q)  roundTripAt(q, __LINE__)


COR_TEST(everyOperatorAndValue)
{
  static const char* qV[] =
  {
    "a", "!a", "a==5", "a!=5", "a>5", "a<5", "a>=5", "a<=5", "a==\"b c\"", "a==true", "a!=false", "a~=\"^b.*\"", "a!~=\"b|c\"",
    "a==1..5", "a==1,2,\"x\",true,2021-01-01", "a.b.c==5", "a[b.*.c]==5", "a.b[c]", "a;b;c", "a|b|c", "(a;b)|c", "a{b==5}", "a{b;c{d}}"
  };

  testRequest("/");
  for (unsigned int ix = 0; ix < sizeof(qV) / sizeof(qV[0]); ix++)
  {
    COR_CHECK_STR(rendered(qV[ix]), qV[ix]);
    roundTrip(qV[ix]);
  }
  COR_CHECK(ldQRender(NULL, corLdCoreContext(), &corRest.kalloc, true) == NULL);
  COR_CHECK(ldQRenderCompactValues(NULL, corLdCoreContext(), &corRest.kalloc, true, NULL) == NULL);
  COR_CHECK(ldQRenderStored(NULL, &corRest.kalloc) == NULL);
}


COR_TEST(numbersKeepTheirDigits)
{
  testRequest("/");
  COR_CHECK_STR(rendered("a>1234567"), "a>1234567");
  COR_CHECK_STR(rendered("a>0.1"), "a>0.1");
  COR_CHECK_STR(rendered("a==1234567.25..9007199254740991"), "a==1234567.25..9007199254740991");
  roundTrip("a>1234567");
  roundTrip("a==0.1234567890123");
  roundTrip("a==3.141592653589793");
  roundTrip("a==1.7976931348623157e308");
  roundTrip("a==5e-324");
  roundTrip("a==0.30000000000000004..1e21");
}


COR_TEST(parenthesesThatMatter)
{
  testRequest("/");
  COR_CHECK_STR(rendered("a;(b|c)"), "a;(b|c)");
  COR_CHECK_STR(rendered("((speed>50|rpm>3000);brandName==\"Mercedes\")"), "(speed>50|rpm>3000);brandName==\"Mercedes\"");
  COR_CHECK_STR(rendered("(a;b);c"), "a;b;c");
  COR_CHECK_STR(rendered("a|(b|(c;(d;e)))"), "a|b|(c;d;e)");
  roundTrip("a;(b|c)");
  roundTrip("(a|b);(c|d;e)");
  roundTrip("a{b;(c|d)};e");
}


COR_TEST(times)
{
  testRequest("/");
  COR_CHECK_STR(rendered("a>=2021-01-01T10:00:00Z"), "a>=2021-01-01T10:00:00Z");
  COR_CHECK_STR(rendered("a>=2021-01-01T10:00:00.5+01:00"), "a>=2021-01-01T09:00:00.5Z");
  COR_CHECK_STR(rendered("a==2021-01-01..2021-02-01T00:00:00Z"), "a==2021-01-01..2021-02-01T00:00:00Z");
  roundTrip("a==2021-01-01..2021-02-01T00:00:00Z");
  roundTrip("a==10:00:00Z");
  roundTrip("a==\"2021-01-01\"");

  // stored to the nanosecond
  LdQNode* nodeP = ldQParse("a==1970-01-01T00:00:00.123456789Z", &corRest.kalloc);
  nodeP = ldQParseStored(ldQRenderStored(nodeP, &corRest.kalloc), &corRest.kalloc);
  COR_CHECK_INT(nodeP->term.value.ns, 123456789);
}


COR_TEST(names)
{
  testRequest("/");
  COR_CHECK_STR(rendered("https://a%2Eb/c==5"), "https://a%2Eb/c==5");
  COR_CHECK_STR(ldQRender(ldQParse("https://a%2Eb/c==5", &corRest.kalloc), corLdCoreContext(), &corRest.kalloc, false), "https%3A%2F%2Fa%2Eb%2Fc==5");
  COR_CHECK_STR(ldQRender(ldQParse("https://a%2Eb/c==5", &corRest.kalloc), NULL, &corRest.kalloc, true), "https://a.b/c==5");
  COR_CHECK_STR(ldQRenderStored(ldQParse("https://a%2Eb/c==5", &corRest.kalloc), &corRest.kalloc), "https://a^b/c==5");
  COR_CHECK_STR(ldQRenderStored(ldQParse("https://a%2Eb/c%3D%3B==5", &corRest.kalloc), &corRest.kalloc), "https://a^b/c%3D%3B==5");
  roundTrip("https://a%2Eb/c%3D%3B%2C%28.https://d%2Ee/f[https://g%2Eh/i.j]==5");
  roundTrip("https://a%2Eb/isIn{https://c%2Ed/e==5}");
  roundTrip("urn:a{urn:b:c}");
  roundTrip("caf\xc3\xa9.\xc3\xa9t\xc3\xa9==5");
}


COR_TEST(namesWithTheGrammarsCharacters)
{
  testRequest("/");
  roundTrip("https://a%2Eb/caf%25C3%25A9==5");                                       // the IRI has %C3%A9 in it
  roundTrip("https://a%2Eb/100%25==5");
  COR_CHECK_STR(rendered("a[b%2Ec.d%5De]"), "a[b%2Ec.d%5De]");
  roundTrip("a[b%2Ec.d%5De]==5");                                                    // members "b.c" and "d]e"

  // as sent (jsonKeys, langProperties)
  LdQNode* nodeP = ldQParse("a[b%2Ec.es-419]==5", &corRest.kalloc);
  nodeP->term.valuePathV = nodeP->term.valuePathRawV;
  nodeP = ldQParseStored(ldQRenderStored(nodeP, &corRest.kalloc), &corRest.kalloc);
  COR_CHECK_STR(nodeP->term.valuePathV[0], "b.c");
  COR_CHECK_STR(nodeP->term.valuePathV[1], "es-419");
}


COR_TEST(aQuoteInAValue)
{
  testRequest("/");
  COR_CHECK_STR(rendered("a~=x\"y"), "a~=x\"y");
  roundTrip("a~=x\"y;b");
  roundTrip("a==urn:x\"y");
  roundTrip("a==1,urn:x\"y,\"z\"");
}


COR_TEST(longerThanAnyBuffer)
{
  static char q[30000];
  int         len = 0;

  testRequest("/");
  for (int ix = 0; ix < 1500; ix++)
    len += snprintf(&q[len], sizeof(q) - len, "%sattribute%d==%d", (ix == 0) ? "" : ";", ix, ix);
  COR_CHECK_STR(rendered(q), q);

  // one name, one string, one list at every length around the first buffer's
  for (int size = 1000; size < 5000; size += 499)
  {
    memset(q, 'a', size);
    strcpy(&q[size], "==5");
    COR_CHECK_STR(rendered(q), q);
    memcpy(q, "a==\"", 4);
    strcpy(&q[size], "\",\"b\",5");
    COR_CHECK_STR(rendered(q), q);
  }
}


COR_TEST(compactValues)
{
  char* cvV[] = { (char*) VOCAB "category", NULL };

  testRequest("/");

  LdQNode* nodeP = ldQParse("category==\"" VOCAB "barn\";category==\"" VOCAB "farm\",5;other==\"" VOCAB "barn\"", &corRest.kalloc);
  COR_CHECK_STR(ldQRenderCompactValues(nodeP, corLdCoreContext(), &corRest.kalloc, true, cvV),
                "category==\"barn\";category==\"farm\",5;other==\"" VOCAB "barn\"");
  COR_CHECK_STR(ldQRenderCompactValues(nodeP, corLdCoreContext(), &corRest.kalloc, true, NULL),
                "category==\"" VOCAB "barn\";category==\"" VOCAB "farm\",5;other==\"" VOCAB "barn\"");
}


COR_TEST(compactOrEncode)
{
  testRequest("/");
  COR_CHECK_STR(ldCompactOrEncode(VOCAB "temperature", corLdCoreContext(), &corRest.kalloc, false), "temperature");
  COR_CHECK_STR(ldCompactOrEncode("https://a.b/c d", corLdCoreContext(), &corRest.kalloc, true), "https://a%2Eb/c%20d");
  COR_CHECK_STR(ldCompactOrEncode("https://a.b/c d", corLdCoreContext(), &corRest.kalloc, false), "https%3A%2F%2Fa%2Eb%2Fc%20d");
  COR_CHECK_STR(ldCompactOrEncode("https://a.b/c", NULL, &corRest.kalloc, false), "https://a.b/c");
}


#if defined(__linux__)    // mocks
static void* noCalloc(size_t n, size_t size)
{
  return NULL;
}


// -----------------------------------------------------------------------------
//
// No memory (what does not fit in a chunk of the allocator is a calloc of its own): no text, rather than a part of it
//
COR_TEST(noMemory)
{
  static char big[400000];
  LdQNode     term;
  char*       cvV[] = { (char*) VOCAB "a", NULL };

  testRequest("/");
  memset(big, 'x', sizeof(big) - 1);
  callocMock = noCalloc;

  LdQNode* nodeP = ldQParse("a==\"d\";b", &corRest.kalloc);
  nodeP->group.childV[0]->term.value.s = big;
  COR_CHECK(ldQRender(nodeP, corLdCoreContext(), &corRest.kalloc, true) == NULL);
  COR_CHECK(ldQRenderStored(nodeP, &corRest.kalloc) == NULL);

  // the name: too long to encode
  memcpy(big, "https://a.b/", 12);
  memset(&term, 0, sizeof(term));
  term.type      = LdQTermNode;
  term.term.attr = big;
  term.term.op   = LdQExists;
  COR_CHECK(ldQRender(&term, corLdCoreContext(), &corRest.kalloc, true) == NULL);
  COR_CHECK(ldQRender(&term, corLdCoreContext(), &corRest.kalloc, false) == NULL);
  COR_CHECK(ldQRenderCompactValues(&term, corLdCoreContext(), &corRest.kalloc, true, cvV) == NULL);
  COR_CHECK(ldQRenderStored(&term, &corRest.kalloc) == NULL);
}
#endif  // mocks
