//
// FILE            ldConformanceDowngradeTest.c
//
// AUTHOR          Ken Zangelin
//
// Copyright 2026 Seamware
// SPDX-License-Identifier: Apache-2.0
// Entities for a consumer of an older version of the specification (TS 104-175 § 9.5.3)
#include "testNgsild.B.h"               // bTree, bText

#include "corNgsild/ldConformanceDowngrade.h"  // ldConformanceParse, ldConformanceDowngrade



COR_TEST(versions)
{
  short major = 7;
  short minor = 7;

  COR_CHECK(ldConformanceParse("1.5", &major, &minor));
  COR_CHECK_INT(major, 1);
  COR_CHECK_INT(minor, 5);
  COR_CHECK(ldConformanceParse("32767.0", &major, &minor));
  COR_CHECK_INT(major, 32767);
  COR_CHECK_INT(minor, 0);
  COR_CHECK(ldConformanceParse("2.10", NULL, NULL));

  const char* badV[] = { "", "1", "1.", ".5", "1.5.0", "1.5 ", " 1.5", "+1.5", "1.+5", "1. 5", "-1.5", "1.-5", "a.b", "1,5", "32768.1", "1.32768", "4294967297.5", "1.99999999999999999999" };
  for (int i = 0; i < (int) (sizeof(badV) / sizeof(badV[0])); i++)
  {
    if (ldConformanceParse(badV[i], &major, &minor) == true)
      COR_CHECK_STR(badV[i], "refused");
  }
  COR_CHECK(ldConformanceParse(NULL, &major, &minor) == false);
}

static const char* to(short major, short minor, const char* text)
{
  CorNode* treeP = bTree(text);
  ldConformanceDowngrade(treeP, major, minor, &corRest.kalloc);
  return bText(treeP);
}

COR_TEST(entityMembers)
{
#define ENTITY  "{'@context':'x','id':'urn:E1','type':['T','U'],'scope':'/a','expiresAt':'x','createdAt':'x','modifiedAt':'x','P':1}"
  COR_CHECK_STR(to(0, 0, ENTITY),  ENTITY);
  COR_CHECK_STR(to(2, 0, ENTITY),  ENTITY);
  COR_CHECK_STR(to(1, 9, ENTITY),  ENTITY);
  COR_CHECK_STR(to(1, 8, ENTITY),  "{'@context':'x','id':'urn:E1','type':['T','U'],'scope':'/a','createdAt':'x','modifiedAt':'x','P':1}");
  COR_CHECK_STR(to(1, 3, ENTITY),  "{'@context':'x','id':'urn:E1','type':['T','U'],'createdAt':'x','modifiedAt':'x','P':1}");
  COR_CHECK_STR(to(1, 0, ENTITY),  "{'@context':'x','id':'urn:E1','type':'T','createdAt':'x','modifiedAt':'x','P':1}");
  COR_CHECK_STR(to(0, 9, "[" ENTITY ",7]"), "[{'@context':'x','id':'urn:E1','type':'T','createdAt':'x','modifiedAt':'x','P':1},7]");
  COR_CHECK_STR(to(1, 0, "{'type':[]}"),  "{'type':[]}");
  COR_CHECK_STR(to(1, 0, "{'type':[7]}"), "{'type':[7]}");
  COR_CHECK_STR(to(1, 0, "7"), "7");
  ldConformanceDowngrade(NULL, 1, 0, NULL);
}

COR_TEST(attributeKinds)
{
#define KIND(minor, from, expected)  COR_CHECK_STR(to(1, minor, "{'P':" from "}"), "{'P':" expected "}")
#define LANGUAGE  "{'type':'LanguageProperty','languageMap':{'en':'x'}}"
#define VOCAB     "{'type':'VocabProperty','vocab':'x'}"
  KIND(4, LANGUAGE, LANGUAGE);
  KIND(3, LANGUAGE, "{'type':'Property','value':{'en':'x'}}");
  KIND(8, VOCAB,    VOCAB);
  KIND(7, VOCAB,                                                             "{'type':'Property','value':'x'}");
  KIND(7, "{'type':'JsonProperty','json':[1]}",                              "{'type':'Property','value':[1]}");
  KIND(7, "{'type':'ListProperty','valueList':[1]}",                         "{'type':'Property','value':[1]}");
  KIND(7, "{'type':'ListRelationship','objectList':['urn:a:b']}",            "{'type':'Relationship','object':['urn:a:b']}");
  KIND(7, "{'type':'ListRelationship','objectList':[{'object':'urn:a:b'},{'object':'urn:c:d'}]}", "{'type':'Relationship','object':['urn:a:b','urn:c:d']}");
  KIND(7, "{'type':'ListRelationship'}",                                     "{'type':'Relationship'}");
  KIND(0, "{'type':7,'value':1}",                                            "{'type':7,'value':1}");
  KIND(0, "{'value':1}",                                                     "{'value':1}");
}

COR_TEST(attributeMembers)
{
#define FULL  "{'type':'Relationship','object':'urn:a:b','objectType':'T','datasetId':'urn:d:1','observedAt':'x','expiresAt':'x'}"
#define UNIT  "{'type':'Property','value':1,'unitCode':'MTR','valueType':'x'}"
  KIND(9, FULL, FULL);
  KIND(9, UNIT, UNIT);
  KIND(8, FULL, "{'type':'Relationship','object':'urn:a:b','objectType':'T','datasetId':'urn:d:1','observedAt':'x'}");
  KIND(8, UNIT, "{'type':'Property','value':1,'unitCode':'MTR'}");
  KIND(7, FULL, "{'type':'Relationship','object':'urn:a:b','datasetId':'urn:d:1','observedAt':'x'}");
  KIND(2, FULL, "{'type':'Relationship','object':'urn:a:b'}");
  KIND(2, UNIT, "{'type':'Property','value':1}");
}

COR_TEST(subAttributes)                                 // are Properties and Relationships too
{
  KIND(7, "{'type':'Property','value':{'type':'VocabProperty','vocab':1,'expiresAt':2},'Q':{'type':'VocabProperty','vocab':'x','expiresAt':'x','R':" VOCAB "}}",
          "{'type':'Property','value':{'type':'VocabProperty','vocab':1,'expiresAt':2},'Q':{'type':'Property','value':'x','R':{'type':'Property','value':'x'}}}");
  KIND(7, "{'type':'JsonProperty','json':" VOCAB "}", "{'type':'Property','value':" VOCAB "}");
}

COR_TEST(instances)                                     // "a single element of the Array with preference to the default instance"
{
#define I1  "{'type':'Property','value':1,'datasetId':'urn:d:1'}"
#define I2  "{'type':'Property','value':2}"
  COR_CHECK_STR(to(1, 3, "{'P':[" I1 "," I2 "],'Q':1}"),          "{'P':[" I1 "," I2 "],'Q':1}");
  COR_CHECK_STR(to(1, 2, "{'P':[" I1 "," I2 "],'Q':" VOCAB "}"),  "{'P':{'type':'Property','value':2},'Q':{'type':'Property','value':'x'}}");
  COR_CHECK_STR(to(1, 2, "{'Q':1,'P':[" I2 "," I1 "]}"),          "{'Q':1,'P':{'type':'Property','value':2}}");
  COR_CHECK_STR(to(1, 2, "{'P':[" I1 ",{'type':'Property','value':3,'datasetId':'urn:d:2'}]}"), "{'P':{'type':'Property','value':1}}");
  COR_CHECK_STR(to(1, 2, "{'P':[],'Q':[1,2]}"),                   "{'P':[],'Q':[1,2]}");
}
