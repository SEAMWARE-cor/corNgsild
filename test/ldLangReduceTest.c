//
// FILE            ldLangReduceTest.c
//
// AUTHOR          Ken Zangelin
//
// Copyright 2026 Seamware
// SPDX-License-Identifier: Apache-2.0
//
// The language filter: TS 104-175 § 7.2.7
//
#include "corTree/corTreeLookup.h"      // corTreeLookup
#include "corJson/corJsonRender.h"      // corJsonFastRender

#include "corNgsild/ldLangReduce.h"     // ldLangReduce

#include "testNgsild.A.h"               // test*



// -----------------------------------------------------------------------------
//
// text - a tree as JSON, with ' for "
//
static const char* text(CorNode* nodeP)
{
  static char buf[4096];

  corJsonFastRender(nodeP, buf);
  for (char* p = buf; *p != 0; p++)
  {
    if (*p == '"')
      *p = '\'';
  }
  return buf;
}


// -----------------------------------------------------------------------------
//
// picked - "<lang>:<value>", what 'lang' makes of a languageMap
//
static const char* picked(const char* map, const char* lang)
{
  static char out[256];
  char        json[1024];

  snprintf(json, sizeof(json), "{'id': 'urn:e:1', 'type': 'Room', 'p': {'type': 'LanguageProperty', 'languageMap': %s, 'observedAt': 'x'}}", map);

  CorNode* entityP = testTree(json);
  ldLangReduce(entityP, lang, &corRest.kalloc);

  CorNode* attrP  = corTreeLookup(entityP, "p");
  CorNode* langP  = corTreeLookup(attrP, "lang");
  CorNode* valueP = corTreeLookup(attrP, "value");

  COR_CHECK_STR(corTreeLookup(attrP, "type")->value.s, "Property");
  COR_CHECK(corTreeLookup(attrP, "languageMap") == NULL);
  COR_CHECK(corTreeLookup(attrP, "observedAt")  != NULL);
  if ((langP == NULL) || (valueP == NULL))
    return NULL;
  snprintf(out, sizeof(out), "%s:%s", langP->value.s, (valueP->type == CorString) ? valueP->value.s : "-");
  return out;
}


COR_TEST(examples)
{
  static const char* map = "{'nl': 'N', 'en': 'E', 'fr': 'F', 'fr-CH': 'S'}";

  COR_CHECK_STR(picked(map, "en"),                                 "en:E");      // 1
  COR_CHECK_STR(picked(map, "fr-CH,fr"),                           "fr-CH:S");   // 2
  COR_CHECK_STR(picked(map, "fr,fr-CH"),                           "fr:F");
  COR_CHECK_STR(picked(map, "*"),                                  "en:E");      // 3: any
  COR_CHECK_STR(picked(map, "fr-CH,fr;q=0.9,en;q=0.8,*;q=0.5"),    "fr-CH:S");   // 4
  COR_CHECK_STR(picked("{'nl': 'N', 'en': 'E'}", "fr-CH,fr;q=0.9,en;q=0.8,*;q=0.5"), "en:E");
  COR_CHECK_STR(picked("{'nl': 'N', 'de': 'D'}", "fr-CH,fr;q=0.9,en;q=0.8,*;q=0.5"), "nl:N");
  COR_CHECK_STR(picked(map, "sv"),                                 "en:E");      // no match: "any supported language"
  COR_CHECK_STR(picked("{'nl': 'N', '@none': 'X'}", "sv"),         "@none:X");
  COR_CHECK_STR(picked("{'nl': 'N', 'de': 'D'}", "sv"),            "nl:N");
}


COR_TEST(ranges)
{
  static const char* map = "{'nl': 'N', 'EN-gb': 'E', 'fr-BE': 'B', 'fr-CH': 'S'}";

  COR_CHECK_STR(picked(map, "en-GB"),                    "EN-gb:E");             // tags are case-insensitive
  COR_CHECK_STR(picked(map, "FR"),                       "fr-BE:B");             // a prefix: the first one it covers
  COR_CHECK_STR(picked(map, "f"),                        "nl:N");                // ... of whole subtags only
  COR_CHECK_STR(picked(map, "nl;q=0.2 , fr-ch ; q=0.4"), "fr-CH:S");
  COR_CHECK_STR(picked(map, "nl;q=0.2,\ten;Q=0.3"),      "EN-gb:E");
  COR_CHECK_STR(picked(map, "nl;level=1;q=0.5,en;q=0.6"), "EN-gb:E");
  COR_CHECK_STR(picked(map, "nl;xq=0.5,en;q=0.6"),       "nl:N");                // no such parameter: q is 1
  COR_CHECK_STR(picked(map, ""),                         "nl:N");
  COR_CHECK_STR(picked(map, " ,, "),                     "nl:N");
  COR_CHECK_STR(picked(map, ";q=1,fr"),                  "fr-BE:B");
}


//
// RFC 9110 § 12.4.2: q=0 is "not acceptable"
//
COR_TEST(excluded)
{
  static const char* map = "{'nl-BE': 'N', 'en': 'E', 'fr': 'F'}";

  COR_CHECK_STR(picked(map, "nl;q=0"),                  "en:E");
  COR_CHECK_STR(picked(map, "nl;q=0,en;q=0"),           "fr:F");
  COR_CHECK_STR(picked(map, "nl;q=0,en;q=0,fr;q=-1"),   "nl-BE:N");              // nothing left: rather that than none
  COR_CHECK_STR(picked(map, "*;q=0"),                   "en:E");
  COR_CHECK_STR(picked(map, "sv,en;q=0,fr;q=0"),        "nl-BE:N");
}


COR_TEST(moreThanSixteen)
{
  COR_CHECK_STR(picked("{'nl': 'N', 'en': 'E'}", "a1,a2,a3,a4,a5,a6,a7,a8,b1,b2,b3,b4,b5,b6,b7,b8,nl"), "en:E");      // sixteen better or equal ones count
  COR_CHECK_STR(picked("{'nl': 'N', 'en': 'E'}", "a1;q=0.1,a2;q=0.1,a3;q=0.1,a4;q=0.1,a5;q=0.1,a6;q=0.1,a7;q=0.1,a8;q=0.1,"
                                                 "b1;q=0.1,b2;q=0.1,b3;q=0.1,b4;q=0.1,b5;q=0.1,b6;q=0.1,b7;q=0.1,b8;q=0.1,nl"), "nl:N");
}


COR_TEST(listOfStrings)
{
  CorNode* entityP = testTree("{'p': {'type': 'LanguageProperty', 'languageMap': {'en': ['one', 'two']}}}");

  ldLangReduce(entityP, "en", &corRest.kalloc);
  COR_CHECK_STR(text(entityP), "{'p':{'type':'Property','value':['one','two'],'lang':'en'}}");
}


COR_TEST(instancesAndSubAttributes)
{
#define LP(v)  "{'type': 'LanguageProperty', 'languageMap': {'fr': 'x', 'en': '" v "'}}"
#define PP(v)  "{'type':'Property','value':'" v "','lang':'en'}"
  CorNode* entityP = testTree("{'id': 'urn:e:1', 'p': [" LP("1") "," LP("2") ", 5], 's': {'type': 'Property', 'value': {'languageMap': {'en': 'data'}}, 'sub': " LP("3") ", 'subs': [" LP("4") "]}, 'n': 5}");

  ldLangReduce(entityP, "en", &corRest.kalloc);
  COR_CHECK_STR(text(entityP),
                "{'id':'urn:e:1','p':[" PP("1") "," PP("2") ",5],'s':{'type':'Property','value':{'languageMap':{'en':'data'}},'sub':" PP("3") ",'subs':[" PP("4") "]},'n':5}");
}


//
// The Linked Entities inside the response (join=inline) are Entities too
//
COR_TEST(linkedEntities)
{
  CorNode* entityP = testTree("{'r': {'type': 'Relationship', 'object': 'urn:e:2', 'entity': {'id': 'urn:e:2', 'p': " LP("1") "}},"
                              " 'l': {'type': 'ListRelationship', 'entityList': [{'id': 'urn:e:3', 'p': " LP("2") "}]}}");

  ldLangReduce(entityP, "en", &corRest.kalloc);
  COR_CHECK_STR(text(entityP),
                "{'r':{'type':'Relationship','object':'urn:e:2','entity':{'id':'urn:e:2','p':" PP("1") "}},'l':{'type':'ListRelationship','entityList':[{'id':'urn:e:3','p':" PP("2") "}]}}");
}


COR_TEST(nothingToReduce)
{
  ldLangReduce(NULL, "en", NULL);
  testRequest("/");
  ldLangReduce(testTree("[]"), "en", &corRest.kalloc);
  ldLangReduce(testTree("[5, 'x']"), "en", &corRest.kalloc);

  CorNode* entityP = testTree("{'p': {'type': 'LanguageProperty', 'languageMap': {}}, 'q1': {'languageMap': 5}, 'u': {'languageMap': {'en': 'x'}}}");
  ldLangReduce(entityP, "en", &corRest.kalloc);
  COR_CHECK_STR(text(entityP), "{'p':{'type':'LanguageProperty','languageMap':{}},'q1':{'languageMap':5},'u':{'value':'x','lang':'en'}}");
}
