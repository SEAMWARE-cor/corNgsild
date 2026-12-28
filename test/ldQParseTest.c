//
// FILE            ldQParseTest.c
//
// AUTHOR          Ken Zangelin
//
// Copyright 2026 Seamware
// SPDX-License-Identifier: Apache-2.0
//
// q: TS 104-175 § 7.2.3
//
#include "testNgsild.A.h"               // test*
#include "testNgsildQ.A.h"              // treeText

#include "corNgsild/LdQ.h"              // LdQNode
#include "corNgsild/ldQParse.h"         // Own interface



// -----------------------------------------------------------------------------
//
// parse - from a copy with not one byte to spare
//
static const char* parse(const char* q)
{
  char*    p     = testExact(q);
  LdQNode* nodeP = ldQParse(p, &corRest.kalloc);

  free(p);
  return treeText(nodeP);
}

static const char* parseStored(const char* q)
{
  char*    p     = testExact(q);
  LdQNode* nodeP = ldQParseStored(p, &corRest.kalloc);

  free(p);
  return treeText(nodeP);
}


// -----------------------------------------------------------------------------
//
// refused - a 400 that says so, and no tree
//
static void refusedAt(const char* q, const char* detail, int line)
{
  const char* tree = parse(q);

  if (tree != NULL)
    printf("  q '%s' is '%s'\n", q, tree);
  corUnitTestCheckStr(tree, NULL, q, __FILE__, line);
  if (testRejectedAt(400, LD_ERROR_BAD_REQUEST_DATA, detail, __FILE__, line) == false)
    printf("  q '%s'\n", q);
}
#define refused(q, detail)  refusedAt(q, detail, __LINE__)


COR_TEST(theSpecificationsExamples)
{
  testRequest("/");
  COR_CHECK_STR(parse("temperature"), "temperature");
  COR_CHECK_STR(parse("temperature==20"), "temperature==N:20");
  COR_CHECK_STR(parse("brandName!=\"Mercedes\""), "brandName!=S:Mercedes");
  COR_CHECK_STR(parse("isParked==\"urn:ngsi-ld:OffStreetParking:Downtown1\""), "isParked==S:urn:ngsi-ld:OffStreetParking:Downtown1");
  COR_CHECK_STR(parse("speed>50;brandName!=\"Vauxhall Viva\""), "(speed>N:50 AND brandName!=S:Vauxhall Viva)");
  COR_CHECK_STR(parse("!isMonitoredBy"), "!isMonitoredBy");
  COR_CHECK_STR(parse("((speed>50|rpm>3000);brandName==\"Mercedes\")"), "((speed>N:50 OR rpm>N:3000) AND brandName==S:Mercedes)");
  COR_CHECK_STR(parse("(temperature>=20;temperature<=25)|capacity<=10"), "((temperature>=N:20 AND temperature<=N:25) OR capacity<=N:10)");
  COR_CHECK_STR(parse("temperature.observedAt>=2017-12-24T12:00:00Z"), "temperature.observedAt>=T:1514116800000000000");
  COR_CHECK_STR(parse("address[city]==\"Berlin\""), "address[city]==S:Berlin");
  COR_CHECK_STR(parse("sensor.rawdata[airquality.particulate]==40"), "sensor.rawdata[airquality.particulate]==N:40");
  testAccepted();
}


COR_TEST(operators)
{
  static const char* opV[] = { "==", "!=", ">", "<", ">=", "<=" };

  testRequest("/");
  for (unsigned int ix = 0; ix < sizeof(opV) / sizeof(opV[0]); ix++)
  {
    char q[32], tree[32];

    snprintf(q, sizeof(q), "a%s-1.5e2", opV[ix]);
    snprintf(tree, sizeof(tree), "a%sN:-150", opV[ix]);
    COR_CHECK_STR(parse(q), tree);
  }
  COR_CHECK_STR(parse("a~=^b.*$"), "a~=S:^b.*$");
  COR_CHECK_STR(parse("a!~=\"(b|c);d\""), "a!~=S:(b|c);d");
  COR_CHECK_STR(parse("a==true"), "a==true");
  COR_CHECK_STR(parse("(a!=false)|b"), "(a!=false OR b)");
  COR_CHECK_STR(parse("a==false;b==true|c"), "((a==false AND b==true) OR c)");
  COR_CHECK_STR(parse("a==true)") , NULL);
  testBad("unexpected characters");
  COR_CHECK_STR(parse(" a == 5"), "a==N:5");
  testAccepted();

  refused("a=5",    "unrecognized operator");
  refused("a!5",    "unrecognized operator");
  refused("a~5",    "unrecognized operator");
  refused("a!~5",   "unrecognized operator");
  refused("a b",    "unrecognized operator");
  refused("a===5",  "not a valid value");
  refused("a==",    "unfinished statement");
  refused("a>",     "unfinished statement");
  refused("a==;b",  "unfinished statement");
  refused("(a==)",  "unfinished statement");
  refused("a~=",    "unfinished statement");
  refused("==5",    "empty attribute name");
  refused("a;",     "empty attribute name");
  refused("a|",     "empty attribute name");
  refused("()",     "empty attribute name");
  refused("!",      "empty attribute name");
  refused("(a",     "missing ')'");
  refused("a)",     "unexpected characters");
  refused("a}",     "unexpected characters");
  refused("(a)b",   "unexpected characters");
  refused("!a==5",  "cannot be combined with a comparison");
  refused("a~=[",   "not a POSIX extended regular expression");
  refused("a~=\"(?i)x\"", "not a POSIX extended regular expression");
  COR_CHECK(ldQParse(NULL, &corRest.kalloc) == NULL);
  COR_CHECK(ldQParse("", &corRest.kalloc) == NULL);
  testAccepted();
}


// -----------------------------------------------------------------------------
//
// "Attribute patternOp RegExp": whatever it looks like, it is a regular expression
//
COR_TEST(aPatternIsAPattern)
{
  testRequest("/");
  COR_CHECK_STR(parse("a~=true"), "a~=S:true");
  COR_CHECK_STR(parse("a!~=false;b"), "(a!~=S:false AND b)");
  COR_CHECK_STR(parse("a~=5"), "a~=S:5");
  COR_CHECK_STR(parse("a~=2021-01-01"), "a~=S:2021-01-01");
  COR_CHECK_STR(parse("a~=\"2021-01-01\""), "a~=S:2021-01-01");
  COR_CHECK_STR(parse("a~=x,\"y"), "a~=S:x,\"y");
  testAccepted();
}


// -----------------------------------------------------------------------------
//
// "a number as mandated by the JSON Specification, ... section 6 of IETF RFC 8259"
//
COR_TEST(numbers)
{
  static const char* goodV[] = { "0", "-0", "1", "-1", "10", "3.14", "0.5", "1e3", "1E+3", "1.25e-3", "123456789012", "1e-999" };
  static const char* badV[]  = { "+1", ".5", "5.", "01", "-", "-01", "1e", "1e+", "0x10", "0X1p3", "1.e3", "12B", "1 2", "1e999", "-1e999", "1_000", "5-", "--5" };
  char               q[64];

  testRequest("/");
  for (unsigned int ix = 0; ix < sizeof(goodV) / sizeof(goodV[0]); ix++)
  {
    snprintf(q, sizeof(q), "a==%s", goodV[ix]);
    LdQNode* nodeP = ldQParse(q, &corRest.kalloc);
    COR_CHECK((nodeP != NULL) && (nodeP->term.valueType == LdQNumber) && (nodeP->term.value.n == strtod(goodV[ix], NULL)));
    testAccepted();
  }
  for (unsigned int ix = 0; ix < sizeof(badV) / sizeof(badV[0]); ix++)
  {
    snprintf(q, sizeof(q), "a==%s", badV[ix]);
    refused(q, "is not a valid ");
    snprintf(q, sizeof(q), "a==1,%s", badV[ix]);
    refused(q, "value list item '");
    snprintf(q, sizeof(q), "a==1..%s", badV[ix]);
    refused(q, "needs two numbers or two date-times");
  }
  refused("a==nan",       "not a valid value");
  refused("a==inf",       "not a valid value");
  refused("a==INFINITY",  "not a valid value");
  refused("a==-inf",      "not a valid number");
  refused("a==nan..5",    "needs two numbers");
}


COR_TEST(strings)
{
  testRequest("/");
  COR_CHECK_STR(parse("a==\"\""), "a==S:");
  COR_CHECK_STR(parse("a==\"b;c|d)e}f,g\";h"), "(a==S:b;c|d)e}f,g AND h)");
  COR_CHECK_STR(parse("a==\"50%25 off\""), "a==S:50%25 off");
  COR_CHECK_STR(parse("a==\"true\""), "a==S:true");
  COR_CHECK_STR(parse("a==\"5\""), "a==S:5");
  COR_CHECK_STR(parse("a>\"caf\xc3\xa9\""), "a>S:caf\xc3\xa9");
  testAccepted();

  refused("a==Building", "a string must be quoted: \"Building\"");
  refused("a==%22x%22",  "is not URL-encoded");
  refused("a==1b:c",     "is not a valid time");
  refused("a==b_c:d",    "is not a valid URI");
  refused("a==\"b\"c",   "unexpected characters");
}


COR_TEST(aStringEndsWithAQuote)
{
  testRequest("/");
  refused("a==\"b",             "quote");
  refused("a==\"",              "quote");
  refused("a==\"b;c",           "quote");
  refused("(a==\"b)",           "quote");
  refused("a>\"b",              "quote");
  refused("a~=\"b",             "quote");
  refused("a==\"b\",\"c",       "quote");
  refused("a==5,\"c",           "quote");
}


COR_TEST(uris)
{
  testRequest("/");
  COR_CHECK_STR(parse("locatedIn==urn:ngsi-ld:City:Pisa"), "locatedIn==S:urn:ngsi-ld:City:Pisa");
  COR_CHECK_STR(parse("a!=http://a.b/c?d=e#f"), "a!=S:http://a.b/c?d=e#f");
  COR_CHECK_STR(parse("a==http://a.b/c/../d"), "a==S:http://a.b/c/../d");            // two dots do not make it a range
  testAccepted();
}


COR_TEST(times)
{
  testRequest("/");
  COR_CHECK_STR(parse("a==1970-01-02"), "a==T:86400000000000");
  COR_CHECK_STR(parse("a==1970-01-01T00:00:01Z"), "a==T:1000000000");
  COR_CHECK_STR(parse("a>1970-01-01T01:00:00.5+01:00;b"), "(a>T:500000000 AND b)");
  COR_CHECK_STR(parse("a<1969-12-31T23:59:59Z"), "a<T:-1000000000");
  COR_CHECK_STR(parse("a==10:00:00Z"), "a==S:10:00:00Z/D:36000000000000");
  COR_CHECK_STR(parse("a==10:00:00.25"), "a==S:10:00:00.25/D:36000250000000");
  COR_CHECK_STR(parse("a==\"10:00:00+01:00\""), "a==S:10:00:00+01:00/D:32400000000000");
  COR_CHECK_STR(parse("a==10:30"), "a==S:10:30");                                    // no seconds: a string, no time of day
  COR_CHECK_STR(parse("a==\"1970-01-02\""), "a==S:1970-01-02/T:86400000000000");
  COR_CHECK_STR(parse("a>=\"1970-01-01T00:00:01Z\""), "a>=S:1970-01-01T00:00:01Z/T:1000000000");
  COR_CHECK_STR(parse("a==\"1970-01-02x\""), "a==S:1970-01-02x");
  COR_CHECK_STR(parse("a==\"1970-01-02T10h\""), "a==S:1970-01-02T10h");
  testAccepted();

  refused("a==2021-13-01",                  "'2021-13-01' is not a valid date-time");
  refused("a==2021-02-29",                  "is not a valid date-time");
  refused("a==2021-00-10",                  "is not a valid date-time");
  refused("a==2021-01-00",                  "is not a valid date-time");
  refused("a==2021-01-01T25:00:00Z",        "is not a valid date-time");
  refused("a==25:00:00",                    "is not a valid time");
  refused("a==10:61:00",                    "is not a valid time");
  refused("a==10:00:61",                    "is not a valid time");
}


// -----------------------------------------------------------------------------
//
// § 5.2.2.4: "all the referred components shall appear" - and nothing after them
//
COR_TEST(aTimeIsAllOfTheToken)
{
  testRequest("/");
  refused("a==2021-01-01xyz",               "is not a valid date-time");
  refused("a==2021-01-01T",                 "is not a valid date-time");
  refused("a==2021-01-01T10:00",            "is not a valid date-time");
  refused("a==2021-01-01T10:00Z",           "is not a valid date-time");
  refused("a==2021-01-01 10:00:00",         "is not a valid date-time");
  refused("a==2021-01-01T10:00:00+Z-:",     "is not a valid date-time");
  refused("a==10:00:00+Z-:",                "is not a valid time");
  refused("a==10:00:0",                     "is not a valid time");
  refused("a==10:00:",                      "is not a valid time");
  refused("a==10:00:00.",                   "is not a valid time");
  refused("a==10:00:00ZZ",                  "is not a valid time");
  refused("a==10:00:00+1:00",               "is not a valid time");
  refused("a==10:00:00+25:00",              "is not a valid time");
  refused("a==1000-01-01",                  "is not a valid date-time");           // more than 64 bits of nanoseconds away
  refused("a==9999-12-31T00:00:00Z",        "is not a valid date-time");
  refused("a==5,2021-01-01xyz",             "value list item '2021-01-01xyz'");
  refused("a==2021-01-01..2021-01-02xyz",   "mixes a date-time");
}


COR_TEST(ranges)
{
  testRequest("/");
  COR_CHECK_STR(parse("a==1..5"), "a==N:1..5");
  COR_CHECK_STR(parse("a!=-1.5..2.5e3;b"), "(a!=N:-1.5..2500 AND b)");
  COR_CHECK_STR(parse("a==1970-01-01..1970-01-02"), "a==T:0..86400000000000");
  COR_CHECK_STR(parse("a==1970-01-01T00:00:01Z..1970-01-01T00:00:02Z"), "a==T:1000000000..2000000000");
  testAccepted();

  LdQNode* nodeP = ldQParse("a==1970-01-01..1970-01-02", &corRest.kalloc);
  COR_CHECK_STR(nodeP->term.value.dateRange.lo, "1970-01-01");
  COR_CHECK_STR(nodeP->term.value.dateRange.hi, "1970-01-02");

  refused("a==1..",              "needs two numbers");
  refused("a==..5",              "needs two numbers");
  refused("a==..",               "needs two numbers");
  refused("a==x..y",             "needs two numbers");
  refused("a==2..8x",            "needs two numbers");
  refused("a==1..2021-01-01",    "needs two numbers");
  refused("a==2021-01-01..5",    "mixes a date-time");
  refused("a>1..5",              "a range cannot be compared");
  refused("a<2021-01-01..2021-01-02", "a range cannot be compared");
}


COR_TEST(lists)
{
  testRequest("/");
  COR_CHECK_STR(parse("a==1,2,3"), "a==L:N:1:N:2:N:3");
  COR_CHECK_STR(parse("a!=\"red\",\"blue\";b"), "(a!=L:S:red:S:blue AND b)");
  COR_CHECK_STR(parse("a==1,\"two\",true,2021-01-01,urn:a:b"), "a==L:N:1:S:two:B:true:T:2021-01-01:S:urn:a:b");
  COR_CHECK_STR(parse("a==\"two\",1"), "a==L:S:two:N:1");
  COR_CHECK_STR(parse("a==true,false"), "a==L:B:true:B:false");
  COR_CHECK_STR(parse("a==\"2021-01-01\",\"2021-01-01T00:00:00Z\",\"2021-01-01x\""), "a==L:St:2021-01-01:St:2021-01-01T00:00:00Z:S:2021-01-01x");
  COR_CHECK_STR(parse("a==\"b,c\",\"d\""), "a==L:S:b,c:S:d");
  COR_CHECK_STR(parse("a==1, 2"), "a==L:N:1:N:2");
  COR_CHECK_STR(parse("a==10:00:00Z,\"\""), "a==L:S:10:00:00Z:S:");
  testAccepted();

  refused("a==1,",           "value list item ''");                                  // ValueList = Value 1*(%x2C Value)
  refused("a==,1",           "value list item ''");
  refused("a==1,,2",         "value list item ''");
  refused("a==\"x\",",       "value list item ''");
  refused("a==1,two",        "value list item 'two'");
  refused("a==\"x\",12B",    "value list item '12B'");
  refused("a==\"x\",y",      "value list item 'y'");
  refused("a==\"x\"y,\"z\"", "unexpected characters");
  refused("a==1,\"x\"y,3",   "value list");
  refused("a>1,2",           "not a valid number");
  refused("a>\"x\",\"y\"",   "unexpected characters");
  refused("a>=true",         "a boolean cannot be compared");
}


COR_TEST(whatIsBetweenQuotesIsTheString)
{
  testRequest("/");
  COR_CHECK_STR(parse("a==\"red\",\"blue;green\""), "a==L:S:red:S:blue;green");
  COR_CHECK_STR(parse("a==\"red\",\"b|c)d}\";e"), "(a==L:S:red:S:b|c)d} AND e)");
  COR_CHECK_STR(parse("a==5,\"b;c\""), "a==L:N:5:S:b;c");
  COR_CHECK_STR(parse("(a==5,\"b)\")|c"), "(a==L:N:5:S:b) OR c)");
  COR_CHECK_STR(parse("a==\"x..y\",5"), "a==L:S:x..y:N:5");
  COR_CHECK_STR(parse("a==5,\"x..y\""), "a==L:N:5:S:x..y");
  testAccepted();
}


COR_TEST(paths)
{
  testRequest("/");
  COR_CHECK_STR(parse("a.b.c"), "a.b.c");
  COR_CHECK_STR(parse("a.unitCode==\"CEL\""), "a.unitCode(member)==S:CEL");
  COR_CHECK_STR(parse("a.valueType"), "a.valueType(member)");
  COR_CHECK_STR(parse("a.objectType"), "a.objectType(member)");
  COR_CHECK_STR(parse("a[b.*.c]>5"), "a[b.*.c]>N:5");
  COR_CHECK_STR(parse("a[b%2Ec]"), "a[b.c]");
  COR_CHECK_STR(parse("a[b]"), "a[b]");
  COR_CHECK_STR(parse("https://a%2Eb/c==5"), "https://a.b/c==N:5");
  COR_CHECK_STR(parse("https://a%2eb/c.d"), "https://a.b/c.d");
  COR_CHECK_STR(parse("https://a%2Eb/%zz%4"), "https://a.b/%zz%4");
  testAccepted();

  LdQNode* nodeP = ldQParse("a[my key.es-419]", &corRest.kalloc);
  COR_CHECK(nodeP != NULL);
  COR_CHECK_STR(nodeP->term.valuePathRawV[0], "my key");                             // as sent, for jsonKeys and langProperties
  COR_CHECK_STR(nodeP->term.valuePathRawV[1], "es-419");
  testAccepted();

  refused("a[b",       "expected ']'");
  refused("a[b][c]",   "unrecognized operator");
}


COR_TEST(noName)
{
  testRequest("/");
  refused("1abc==2",   "must start with a letter");
  refused("a-b==2",    "forbidden character");
  refused("a.1b",      "must start with a letter");
  refused("a&b",       "a&b");
  refused("a,b==1",    "a,b");
  refused("a..b",      "empty name");
  refused(".a",        "empty name");
  refused("a.",        "empty name");
  refused("a[]",       "empty name");
  refused("a[b..c]",   "empty name");
  refused("a[b.]",     "empty name");
}


COR_TEST(linkedEntities)
{
  testRequest("/");
  COR_CHECK_STR(parse("isIn{name==\"x\"}"), "isIn{name==S:x}");
  COR_CHECK_STR(parse("a;isIn{b|partOf{c>5}};d"), "(a AND isIn{(b OR partOf{c>N:5})} AND d)");
  COR_CHECK_STR(parse("isIn {a==true}"), "isIn{a==true}");
  COR_CHECK_STR(parse("https://a%2Eb/isIn{a}"), "https://a.b/isIn{a}");
  testAccepted();

  COR_CHECK_INT(ldQParse("a", &corRest.kalloc)->linkedDepth, 0);
  COR_CHECK_INT(ldQParse("a{b}", &corRest.kalloc)->linkedDepth, 1);
  COR_CHECK_INT(ldQParse("a;b{c}|d{e{f};g}", &corRest.kalloc)->linkedDepth, 2);

  refused("isIn{",         "empty attribute name");
  refused("isIn{}",        "empty attribute name");
  refused("isIn{a",        "expected '}'");
  refused("isIn{a)",       "expected '}'");
  refused("isIn{a}b",      "unexpected characters");
  refused("isIn{a==\"b}",  "quote");
  refused("1x{a}",         "must start with a letter");
  refused("a.b{c}",        "a.b");
  refused("!isIn{a}",      "'!'");                                                   // not the same as isIn{a}
}


COR_TEST(stored)
{
  testRequest("/");
  COR_CHECK_STR(parseStored("https://a^b/c==5"), "https://a.b/c==N:5");
  COR_CHECK_STR(parseStored("https://a^b/c.https://d^e/f[https://g^h/i.en]>\"x\""), "https://a.b/c.https://d.e/f[https://g.h/i.en]>S:x");
  COR_CHECK_STR(parseStored("https://a^b/c{https://d^e/f}"), "https://a.b/c{https://d.e/f}");
  testAccepted();

  // what the checks refuse in a request, a subscription may have since before them: no filter at all would be worse
  COR_CHECK_STR(parseStored("https://a^b/c==007"), "https://a.b/c==N:7");
  COR_CHECK_STR(parseStored("https://a^b/c==1,+2"), "https://a.b/c==L:N:1:N:+2");
  COR_CHECK_STR(parseStored("https://a^b/c==1,2021-01-01xyz"), "https://a.b/c==L:N:1:S:2021-01-01xyz");
  COR_CHECK_STR(parseStored("https://a^b/c~=\"(?i)x\""), "https://a.b/c~=S:(?i)x");
  testAccepted();
}


COR_TEST(stripLinked)
{
  static const struct { const char* q; const char* stripped; } sV[] =
  {
    { "a==5",           "a==N:5" },
    { "a{b}",           NULL },
    { "a;b{c}",         "a" },
    { "a;b{c};d",       "(a AND d)" },
    { "b{c};d{e}",      NULL },
    { "a|b{c}",         NULL },
    { "a|b",            "(a OR b)" },
    { "a;(b|c{d})",     "a" },
    { "(a;b{c})|d",     "(a OR d)" }
  };

  testRequest("/");
  COR_CHECK(ldQStripLinked(NULL, &corRest.kalloc) == NULL);
  for (unsigned int ix = 0; ix < sizeof(sV) / sizeof(sV[0]); ix++)
  {
    LdQNode* nodeP = ldQParse(sV[ix].q, &corRest.kalloc);
    char     before[256];

    strcpy(before, treeText(nodeP));
    COR_CHECK_STR(treeText(ldQStripLinked(nodeP, &corRest.kalloc)), sV[ix].stripped);
    COR_CHECK_STR(treeText(nodeP), before);                                          // the original is as it was
  }
}


COR_TEST(manyTerms)
{
  char q[1024] = "a0";

  testRequest("/");
  for (int ix = 1; ix < 40; ix++)
    snprintf(&q[strlen(q)], sizeof(q) - strlen(q), ";a%d==%d", ix, ix);

  LdQNode* nodeP = ldQParse(q, &corRest.kalloc);
  COR_CHECK_INT(nodeP->type, LdQAndNode);
  COR_CHECK_INT(nodeP->group.count, 40);
  COR_CHECK(nodeP->group.childV[39]->term.value.n == 39);
}


COR_TEST(everyByteAndEveryLength)
{
  static const char* qV[] =
  {
    "(a.b[c.d]>=5.5e1;b!=\"x\",\"y\")|!c;d{e~=^f}",
    "a==1970-01-01T00:00:01.5+01:00..2021-01-01,10:00:00Z,true",
    "https://a%2Eb/c!~=\"g\";h==urn:a:b"
  };

  for (unsigned int qIx = 0; qIx < sizeof(qV) / sizeof(qV[0]); qIx++)
  {
    int len = strlen(qV[qIx]);

    for (int stored = 0; stored < 2; stored++)
    {
      testRequest("/");
      for (int cut = 1; cut <= len; cut++)
      {
        char* p = testExact(qV[qIx]);
        p[cut]  = 0;
        const char* tree = (stored == 1) ? parseStored(p) : parse(p);
        COR_CHECK_INT(tree == NULL, corRest.out.problemType != NULL);
        testProblemClear();
        free(p);
      }
      for (int ix = 0; ix < len; ix++)
      {
        for (int c = 1; c < 256; c++)
        {
          char* p = testExact(qV[qIx]);
          p[ix]   = (char) c;
          const char* tree = (stored == 1) ? parseStored(p) : parse(p);
          if ((tree == NULL) != (corRest.out.problemType != NULL))
            printf("  q '%s'\n", p);
          COR_CHECK_INT(tree == NULL, corRest.out.problemType != NULL);
          testProblemClear();
          free(p);
        }
      }
    }
  }
}


static void* deep(void* arg)
{
  int   size = 100000;
  char* s    = malloc(size + 1);

  testStateUsed = 0;
  testRequest("/");

  memset(s, '(', size);
  s[size] = 0;
  COR_CHECK(ldQParse(s, &corRest.kalloc) == NULL);
  testBad("nested deeper than");

  for (int ix = 0; ix < size; ix += 2)
    memcpy(&s[ix], "a{", 2);
  COR_CHECK(ldQParse(s, &corRest.kalloc) == NULL);
  testBad("nested deeper than");
  COR_CHECK(ldQParseStored(s, &corRest.kalloc) == NULL);
  testBad("nested deeper than");

  // 100 levels are fine
  memset(s, '(', 100);
  s[100] = 'a';
  memset(&s[101], ')', 100);
  s[201] = 0;
  COR_CHECK_STR(treeText(ldQParse(s, &corRest.kalloc)), "a");
  testAccepted();
  free(s);
  corRestStateRelease();
  return NULL;
}

COR_TEST(deepOnASmallStack)
{
  testSmallStack(deep, NULL);
}


// -----------------------------------------------------------------------------
//
// A long q is read once, not once per term
//
COR_TEST(longQ)
{
  int   terms = 60000;
  char* s     = malloc(terms * 6 + 1);

  testRequest("/");
  for (int ix = 0; ix < terms; ix++)
    memcpy(&s[ix * 6], "a==12;", 6);
  s[terms * 6 - 1] = 0;

  LdQNode* nodeP = ldQParse(s, &corRest.kalloc);
  testAccepted();
  COR_CHECK((nodeP != NULL) && (nodeP->group.count == terms));
  free(s);
}
