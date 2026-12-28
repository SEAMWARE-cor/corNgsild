//
// FILE            ldOrderSortTest.c
//
// AUTHOR          Ken Zangelin
//
// Copyright 2026 Seamware
// SPDX-License-Identifier: Apache-2.0
//
// The order of Entities: TS 104-175 § 7.6.2
//
#include <stdlib.h>                     // malloc

#include "corTree/corTreeLookup.h"      // corTreeLookup

#include "corNgsild/ldOrderSort.h"      // ldOrderSort

#include "testNgsild.A.h"               // test*
#include "mocks.h"                      // mallocMock



// -----------------------------------------------------------------------------
//
// path - "a/b" as the segments of a path; "" is none
//
static int path(char* s, char** segV)
{
  int n = 0;

  for (char* p = strtok(s, "/"); p != NULL; p = strtok(NULL, "/"))
    segV[n++] = p;
  segV[n] = NULL;
  return n;
}


// -----------------------------------------------------------------------------
//
// sorted - the ids of the entities, sorted by one term: "name", "name;desc", "a/b[c/d]", "location;dist-asc"
//
static const char* sorted2(const char* json, const char* term1, const char* term2, const char* collation)
{
  static char ids[256];
  char        text[2][128];
  char*       segV[2][8];
  char*       memberV[2][8];
  LdOrderTerm termV[2];
  const char* inV[2] = { term1, term2 };
  int         terms  = (term2 != NULL) ? 2 : 1;

  memset(termV, 0, sizeof(termV));
  for (int ix = 0; ix < terms; ix++)
  {
    snprintf(text[ix], sizeof(text[ix]), "%s", inV[ix]);

    char* dir = strchr(text[ix], ';');
    if (dir != NULL)
      *dir++ = 0;
    char* bracket = strchr(text[ix], '[');
    if (bracket != NULL)
    {
      *bracket++ = 0;
      *strchr(bracket, ']') = 0;
      termV[ix].valuePathN  = path(bracket, memberV[ix]);
      termV[ix].valuePathV  = memberV[ix];
    }
    termV[ix].dir        = ((dir != NULL) && (strstr(dir, "desc") != NULL)) ? LdOrderDesc : LdOrderAsc;
    termV[ix].byDistance = (dir != NULL) && (strncmp(dir, "dist", 4) == 0);
    termV[ix].pathSegN   = path(text[ix], segV[ix]);
    termV[ix].pathSegV   = segV[ix];
  }

  CorNode* arrayP = testTree(json);

  ldOrderSort(arrayP, termV, terms, collation);

  ids[0] = 0;
  CorNode* lastP = NULL;
  for (CorNode* eP = arrayP->value.head; eP != NULL; eP = eP->next)
  {
    strcat(ids, corTreeLookup(eP, "id")->value.s);
    lastP = eP;
  }
  COR_CHECK(arrayP->value.tail == lastP);

  return ids;
}

#define SORTED(json, term)  sorted2(json, term, NULL, NULL)

#define E(id, value)    "{'id': '" id "', 'p': {'@none': {'type': 'Property', 'value': " value "}}}"


COR_TEST(oneType)
{
  COR_CHECK_STR(SORTED("[" E("a", "3") "," E("b", "1") "," E("c", "2") "," E("d", "-5") "]", "p"),      "dbca");
  COR_CHECK_STR(SORTED("[" E("a", "3") "," E("b", "1") "," E("c", "2") "," E("d", "-5") "]", "p;desc"), "acbd");
  COR_CHECK_STR(SORTED("[" E("a", "2.5") "," E("b", "1.5") "," E("c", "2") "," E("d", "19.25") "]", "p"), "bcad");
  COR_CHECK_STR(SORTED("[" E("a", "2") "," E("b", "2.0") "," E("c", "1.5") "]", "p"), "cab");
  COR_CHECK_STR(SORTED("[" E("a", "2.5") "," E("b", "2.5") "," E("c", "1.5") "]", "p"), "cab");
  COR_CHECK_STR(SORTED("[" E("a", "2") "," E("b", "2") "," E("c", "1") "]", "p"), "cab");
  COR_CHECK_STR(SORTED("[" E("a", "'b'") "," E("b", "'B'") "," E("c", "'a'") "," E("d", "'z'") "," E("e", "'\xc3\xa4'") "]", "p"), "ceabd");
  COR_CHECK_STR(SORTED("[" E("a", "true") "," E("b", "false") "," E("c", "true") "," E("d", "false") "]", "p"), "bdac");
  COR_CHECK_STR(SORTED("[" E("a", "[2]") "," E("b", "[1]") "]", "p"), "ab");
  COR_CHECK_STR(SORTED("[" E("a", "1") "]", "p"), "a");
  COR_CHECK_STR(SORTED("[]", "p"), "");
}


//
// § 7.6.2.2: Numbers, Strings, Object, Array, Boolean, Null, no such Attribute
//
COR_TEST(mixedTypes)
{
  static const char* mixed = "[ {'id': 'z'}," E("n", "null") "," E("b", "false") "," E("a", "[1]") "," E("o", "{'x': 1}") "," E("s", "'text'") "," E("i", "7") "," E("f", "6.5") "]";

  COR_CHECK_STR(SORTED(mixed, "p"),      "fisoabzn");      // null and missing: both last, as they came
  COR_CHECK_STR(SORTED(mixed, "p;desc"), "baosifzn");
}


COR_TEST(severalTerms)
{
#define E2(id, p, q)  "{'id': '" id "', 'p': {'@none': {'value': " p "}}, 'r': {'@none': {'value': " q "}}}"
  static const char* json = "[" E2("a", "1", "1") "," E2("b", "1", "2") "," E2("c", "0", "1") "," E2("d", "null", "2") "," E2("e", "null", "1") "]";

  COR_CHECK_STR(sorted2(json, "p", "r;desc", NULL), "cbade");
  COR_CHECK_STR(sorted2(json, "p;desc", "r", NULL), "abced");
}


COR_TEST(entityMembers)
{
  static const char* json = "[{'id': 'b', 'type': 'X', 'scope': '/2', 'createdAt': 1, 'modifiedAt': 3, 'expiresAt': 8},"
                             "{'id': 'c', 'type': 'Y', 'scope': '/1', 'createdAt': 3, 'modifiedAt': 1},"
                             "{'id': 'a', 'type': 'Z', 'scope': '/3', 'createdAt': 2, 'modifiedAt': 2, 'expiresAt': 7}]";

  COR_CHECK_STR(SORTED(json, "id"),         "abc");
  COR_CHECK_STR(SORTED(json, "type;desc"),  "acb");
  COR_CHECK_STR(SORTED(json, "scope"),      "cba");
  COR_CHECK_STR(SORTED(json, "createdAt"),  "bac");
  COR_CHECK_STR(SORTED(json, "modifiedAt"), "cab");
  COR_CHECK_STR(SORTED(json, "expiresAt"),  "abc");
}


COR_TEST(attributePaths)
{
  static const char* json =
    "[{'id': 'a', 'p': {'@none': {'value': 1, 'createdAt': 5, 's': {'type': 'Property', 'value': 3, 't': {'type': 'Property', 'value': 1}}, 'to': {'type': 'Relationship', 'object': 'urn:c'}}}},"
     "{'id': 'b', 'p': {'@none': {'value': 1, 'createdAt': 4, 's': {'type': 'Property', 'value': 2, 't': {'type': 'Property', 'value': 3}}, 'to': {'type': 'Relationship', 'object': 'urn:a'}}}},"
     "{'id': 'c', 'p': {'@none': {'value': 1, 'createdAt': 3, 's': {'@none': {'type': 'Property', 'value': 1, 't': {'type': 'Property', 'value': 2}}}, 'to': {'type': 'Relationship', 'object': 'urn:b'}}}},"
     "{'id': 'd', 'p': {'@none': {'value': 1}}},"
     "{'id': 'e', 'p': {'urn:d:1': {'value': 1}}},"
     "{'id': 'f', 'p': 5}, {'id': 'g'}]";

  COR_CHECK_STR(SORTED(json, "p/createdAt"), "cbadefg");
  COR_CHECK_STR(SORTED(json, "p/s/t"),       "acbdefg");
  COR_CHECK_STR(SORTED(json, "p/to"),        "bcadefg");          // § 7.6.2.1: "target value or target object"
  COR_CHECK_STR(SORTED(json, "p/s/value/x"), "abcdefg");
}


COR_TEST(insideAValue)
{
  static const char* json = "[" E("a", "{'x': {'y': 3}}") "," E("b", "{'x': {'y': 1}}") "," E("c", "{'x': {'z': 1}}") "," E("d", "{'x': {'y': 2}}") "," E("e", "5") "]";

  COR_CHECK_STR(SORTED(json, "p[x/y]"),      "bdace");
  COR_CHECK_STR(SORTED(json, "p[x/y];desc"), "adbce");
}


COR_TEST(distance)
{
  static const char* json = "[{'id': 'a'}, {'id': 'b', 'geoDistance': 100.5}, {'id': 'c', 'geoDistance': 7}, {'id': 'd'}, {'id': 'e', 'geoDistance': 100.5}, {'id': 'f', 'geoDistance': 50.0}]";

  COR_CHECK_STR(SORTED(json, "loc;dist-asc"),  "cfbead");
  COR_CHECK_STR(SORTED(json, "loc;dist-desc"), "befcad");
  COR_CHECK_STR(sorted2(json, "loc;dist-asc", "id;desc", NULL), "cfebda");
}


//
// The temporal representation: an array of instances per Attribute - the most recent one counts
//
COR_TEST(temporal)
{
#define T(id, key, instances)  "{'id': '" id "', 'p': [" instances "]}"
  COR_CHECK_STR(SORTED("[{'id': 'a', 'p': [{'value': 9, 'observedAt': '2026-01-01T00:00:01Z'}, {'value': 1, 'observedAt': '2026-01-01T00:00:03Z'}, {'value': 7, 'observedAt': '2026-01-01T00:00:02Z'}]},"
                        "{'id': 'b', 'p': [{'value': 0, 'observedAt': '2026-01-01T00:00:03Z'}]},"
                        "{'id': 'c', 'p': []}, {'id': 'd', 'p': [5]},"
                        "{'id': 'e', 'p': [{'value': 8, 'modifiedAt': '2026-01-01T00:00:03Z'}, {'value': 0.5, 'modifiedAt': '2026-01-01T00:00:04Z'}]}]", "p"), "beacd");

  // Fractions of a second, their trailing zeros not written
  static const char* laterV[][2] =
  {
    { "2026-01-01T00:00:05Z",   "2026-01-01T00:00:05.5Z" },
    { "2026-01-01T00:00:05.5Z", "2026-01-01T00:00:05.57Z" },
    { "2026-01-01T00:00:05.5Z", "2026-01-01T00:00:06Z" }
  };
  for (int ix = 0; ix < 3; ix++)
  {
    char json[512];

    for (int swap = 0; swap < 2; swap++)
    {
      snprintf(json, sizeof(json), "[{'id': 'a', 'p': [{'value': 5}]}, {'id': 'b', 'p': [{'value': %d, 'observedAt': '%s'}, {'value': %d, 'observedAt': '%s'}]}]",
               (swap == 0) ? 9 : 1, laterV[ix][swap], (swap == 0) ? 1 : 9, laterV[ix][1 - swap]);
      COR_CHECK_STR(SORTED(json, "p"), "ba");
    }
  }

  // What the value of the Attribute is called depends on its type
  static const char* keyV[] = { "value", "object", "vocab", "json" };
  for (int ix = 0; ix < 4; ix++)
  {
    char json[512];

    snprintf(json, sizeof(json), "[{'id': 'a', 'p': [{'%s': 'urn:c'}]}, {'id': 'b', 'p': [{'%s': 'urn:a'}]}, {'id': 'c', 'p': [{'%s': 'urn:b'}]}]", keyV[ix], keyV[ix], keyV[ix]);
    COR_CHECK_STR(SORTED(json, "p"), "bca");
  }

  // A path inside the most recent instance
  static const char* deep =
    "[{'id': 'a', 'p': [{'value': 1, 'observedAt': '2026-01-01T00:00:03Z', 's': {'value': 5, 't': {'value': 1}}}, {'value': 1, 'observedAt': '2026-01-01T00:00:01Z', 's': {'value': 0}}]},"
     "{'id': 'b', 'p': [{'value': 1, 'observedAt': '2026-01-01T00:00:02Z', 's': {'value': 4, 't': {'value': 2}}}]},"
     "{'id': 'c', 'p': [{'value': 1}]}, {'id': 'd', 'p': [5]}]";
  COR_CHECK_STR(SORTED(deep, "p/s"),            "bacd");
  COR_CHECK_STR(SORTED(deep, "p/s/t"),          "abcd");
  COR_CHECK_STR(SORTED(deep, "p/observedAt"),   "bacd");
}


COR_TEST(collations)
{
  static const char* json = "[" E("a", "'z'") "," E("b", "'\xc3\xb6'") "," E("c", "'p'") "]";

  COR_CHECK_STR(sorted2(json, "p", NULL, NULL),         "bca");      // root: o with two dots is an o
  COR_CHECK_STR(sorted2(json, "p", NULL, "sv"),         "cab");      // Swedish: the last letter
  COR_CHECK_STR(sorted2(json, "p", NULL, "xx-unknown"), "bca");
  COR_CHECK_STR(sorted2("[" E("a", "'r10'") "," E("b", "'r9'") "]", "p", NULL, "en-u-kn-true"), "ba");
  COR_CHECK_STR(sorted2("[" E("a", "'r10'") "," E("b", "'r9'") "]", "p", NULL, NULL), "ab");
}


COR_TEST(nothingToSort)
{
  LdOrderTerm term;

  memset(&term, 0, sizeof(term));
  ldOrderSort(NULL, &term, 1, NULL);
  CorNode* arrayP = testTree("[{'id': 'b'}, {'id': 'a'}]");
  ldOrderSort(arrayP, NULL, 1, NULL);
  ldOrderSort(arrayP, &term, 0, NULL);
  ldOrderSort(testTree("{'a': 1, 'b': 2}"), &term, 1, NULL);
  ldOrderSort(arrayP, &term, 1, NULL);                             // a term without a path
  COR_CHECK_STR(corTreeLookup(arrayP->value.head, "id")->value.s, "b");
}


// An Attribute without a value goes last
COR_TEST(noValue)
{
  COR_CHECK_STR(SORTED("[{'id': 'a', 'p': {'@none': {'type': 'Property'}}}," E("b", "2") "," E("c", "1") "]", "p"), "cba");
}


#if defined(__linux__)    // mocks
static void* noMemory(size_t size)
{
  return NULL;
}


COR_TEST(outOfMemory)
{
  LdOrderTerm term;
  char*       segV[] = { (char*) "id", NULL };
  CorNode*    arrayP = testTree("[{'id': 'b'}, {'id': 'a'}]");

  memset(&term, 0, sizeof(term));
  term.pathSegV = segV;
  term.pathSegN = 1;
  mallocMock    = noMemory;
  ldOrderSort(arrayP, &term, 1, NULL);
  mallocMock    = NULL;
  COR_CHECK_STR(corTreeLookup(arrayP->value.head, "id")->value.s, "b");
}
#endif  // mocks


//
// Long lists, already in order, and in reverse
//
COR_TEST(many)
{
  char* json = malloc(5000 * 80);

  for (int up = 0; up < 2; up++)
  {
    size_t len = sprintf(json, "[");

    for (int ix = 0; ix < 5000; ix++)
      len += sprintf(&json[len], "%s{'id': '%d', 'p': {'@none': {'value': %d}}}", (ix == 0) ? "" : ",", ix, (up == 1) ? ix : 5000 - ix);
    strcpy(&json[len], "]");

    LdOrderTerm term;
    char*       segV[] = { (char*) "p", NULL };
    CorNode*    arrayP = testTree(json);

    memset(&term, 0, sizeof(term));
    term.pathSegV = segV;
    term.pathSegN = 1;
    ldOrderSort(arrayP, &term, 1, NULL);

    int count = 0;
    int bad   = 0;
    for (CorNode* eP = arrayP->value.head; eP != NULL; eP = eP->next, ++count)
      bad += (atoi(corTreeLookup(eP, "id")->value.s) != ((up == 1) ? count : 4999 - count));
    COR_CHECK_INT(count, 5000);
    COR_CHECK_INT(bad, 0);
  }
  free(json);
}
