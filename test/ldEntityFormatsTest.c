//
// FILE            ldEntityFormatsTest.c
//
// AUTHOR          Ken Zangelin
//
// Copyright 2026 Seamware
// SPDX-License-Identifier: Apache-2.0
// An entity between the API, the database's form and the output formats (TS 104-175 § 5.3.2): ldNormalizeInput, ldApiEntityToDbModel, ldEntityToApi, ldRender
#include "testNgsild.B.h"               // bEntity, bDb, bSorted, bText, bError

#include "corJsonld/corLdExpand.h"      // KJF_ATTR_TERM
#include "corNgsild/ldEntityAttrsSet.h" // ldEntityAttrsSet
#include "corNgsild/ldEntityMerge.h"    // ldEntityMerge
#include "corNgsild/ldEntityToApi.h"    // ldEntityToApi, ldEntityToApiTimesKept
#include "corNgsild/ldRender.h"         // ldToConcise, ldToSimplified, ldAttrValueNode
#include "corNgsild/ldServiceDescription.h"  // ldServiceDescriptionAccepted
#include "corNgsild/ldStripSysAttrs.h"  // ldStripSysAttrs

#define ID    "'id':'urn:E1','type':'T'"
#define XID   "'id':'urn:E1','type':'^T'}"
#define TIME  "'2026-01-02T03:04:05Z'"



#if defined(__linux__)    // mocks
static CorNode* api(const char* text)                   // stored, and read again, without the system attributes
{
  CorNode* entityP = bDb(text);
  if (entityP == NULL)
    return NULL;
  ldEntityToApi(entityP, &corRest.kalloc);
  ldStripSysAttrs(entityP);
  return entityP;
}
#endif  // mocks


static const char* normalized(const char* attrs)        // what the API makes of the attributes, or its error
{
  char* text = (char*) malloc(strlen(attrs) + 64);
  sprintf(text, "{" ID "%s%s}", (attrs[0] == 0) ? "" : ",", attrs);
  CorNode* entityP = bEntity(text);
  free(text);
  return (entityP == NULL) ? bError() : bSorted(entityP);
}

#if defined(__linux__)    // mocks
static const char* concise(const char* attrs)
{
  char text[1024];
  snprintf(text, sizeof(text), "{" ID ",%s}", attrs);
  CorNode* entityP = api(text);
  COR_CHECK(ldToConcise(entityP, &corRest.kalloc));
  return bSorted(entityP);
}

static const char* simplified(const char* attrs)
{
  char text[1024];
  snprintf(text, sizeof(text), "{" ID ",%s}", attrs);
  CorNode* entityP = api(text);
  COR_CHECK(ldToSimplified(entityP, &corRest.kalloc));
  return bSorted(entityP);
}
#endif  // mocks


// -----------------------------------------------------------------------------
//
// Concise to normalized - § 5.3.2.3, step by step
//
COR_TEST(expansion)
{
#define NORM(attrs, expected)  COR_CHECK_STR(normalized(attrs), "{" expected "," XID)
#define POINT  "{'coordinates':[1,2],'type':'Point'}"
  NORM("'P':7",                                       "'^P':{'type':'Property','value':7}");
  NORM("'P':1.5",                                     "'^P':{'type':'Property','value':1.5}");
  NORM("'P':'x'",                                     "'^P':{'type':'Property','value':'x'}");
  NORM("'P':true",                                    "'^P':{'type':'Property','value':true}");
  NORM("'P':[1,2]",                                   "'^P':{'type':'Property','value':[1,2]}");
  NORM("'P':" POINT,                                  "'^P':{'type':'GeoProperty','value':" POINT "}");
  NORM("'P':{'value':" POINT ",'observedAt':" TIME "}",
       "'^P':{'observedAt':" TIME ",'type':'GeoProperty','value':" POINT "}");
  NORM("'P':{'value':0,'unitCode':'MMT','Q':3}",      "'^P':{'^Q':{'type':'Property','value':3},'type':'Property','unitCode':'MMT','value':0}");
  NORM("'P':{'value':{'city':'B'}}",                  "'^P':{'type':'Property','value':{'^city':'B'}}");
  NORM("'P':{'object':'urn:a:b','Q':{'object':'urn:c:d'}}",
       "'^P':{'^Q':{'object':'urn:c:d','type':'Relationship'},'object':'urn:a:b','type':'Relationship'}");
  NORM("'P':{'languageMap':{'en':'yes'}}",            "'^P':{'languageMap':{'en':'yes'},'type':'LanguageProperty'}");
  NORM("'P':{'vocab':'Active'}",                      "'^P':{'type':'VocabProperty','vocab':'^Active'}");
  NORM("'P':{'valueList':[9,14]}",                    "'^P':{'type':'ListProperty','valueList':[9,14]}");
  NORM("'P':{'objectList':['urn:a:b']}",              "'^P':{'objectList':['urn:a:b'],'type':'ListRelationship'}");
  NORM("'P':{'json':{'id':'x','value':'y'}}",         "'^P':{'json':{'id':'x','value':'y'},'type':'JsonProperty'}");
  NORM("'P':{'dateValue':'2026-01-02'}",              "'^P':{'dateValue':'2026-01-02','type':'TemporalProperty'}");
  NORM("'P':{'timeValue':'01:02:03Z'}",               "'^P':{'timeValue':'01:02:03Z','type':'TemporalProperty'}");
  NORM("'P':[{'value':1},{'object':'urn:a:b','datasetId':'urn:d:1'},7]",
       "'^P':[{'type':'Property','value':1},{'datasetId':'urn:d:1','object':'urn:a:b','type':'Relationship'},{'type':'Property','value':7}]");
  NORM("'P':{'a':1}",                                 "'^P':{'type':'Property','value':{'^a':1}}");
  NORM("'P':{'type':'Property','value':1,'Q':'x'}",   "'^P':{'^Q':{'type':'Property','value':'x'},'type':'Property','value':1}");
  NORM("'P':{'type':'https://uri.etsi.org/ngsi-ld/Property','value':1}", "'^P':{'type':'Property','value':1}");
  NORM("'P':[]",                                      "'^P':[]");
  NORM("'P':'urn:ngsi-ld:null'",                      "'^P':'urn:ngsi-ld:null'");
}

COR_TEST(geometries)                                    // valid or not: ldCheckGeo says what is wrong with one
{
  const char* geometryV[] =
  {
    "Point", "LineString", "Polygon", "MultiPoint", "MultiLineString", "MultiPolygon", "GeometryCollection", "Piont"
  };
  for (int i = 0; i < 8; i++)
  {
    char text[128];
    snprintf(text, sizeof(text), "'P':{'type':'%s','coordinates':[1,2]}", geometryV[i]);
    COR_CHECK(strstr(normalized(text), "'type':'GeoProperty'") != NULL);
  }
  COR_CHECK(strstr(normalized("'P':{'type':'GeometryCollection','geometries':[]}"), "'type':'GeoProperty'") != NULL);
  COR_CHECK(strstr(normalized("'P':{'type':'Point','coodrinates':[1,2]}"),          "'type':'GeoProperty'") != NULL);
  COR_CHECK(strstr(normalized("'P':{'value':{'type':'Piont','coordinates':[1,2]}}"), "'type':'GeoProperty'") != NULL);
}

COR_TEST(notAttributes)
{
#define BAD_TYPE "400 Invalid Attribute Type"
  COR_CHECK_STR(normalized("'P':{'type':'Banana','value':1}"),                              BAD_TYPE);
  COR_CHECK_STR(normalized("'P':{'type':7,'value':1}"),                                     BAD_TYPE);
  COR_CHECK_STR(normalized("'P':[{'type':'Banana','value':1}]"),                            BAD_TYPE);
  COR_CHECK_STR(normalized("'P':{'type':'Property','value':1,'Q':{'type':'x','value':1}}"), BAD_TYPE);
  COR_CHECK_STR(normalized("'P':{'value':1,'Q':{'type':'x','value':1}}"),                   BAD_TYPE);
  COR_CHECK_STR(normalized("'P':{'type':'Banana','a':1,'coordinates':[1]}"),                BAD_TYPE);
  bInit();
  COR_CHECK(bFragment("{'P':{'Q':{'type':'x','value':1}}}") == NULL);
  COR_CHECK_STR(bError(), BAD_TYPE);
  COR_CHECK(ldNormalizeInput(bTree("{'^P':[{'value':1},{'type':'Banana','value':1}]}"), &corRest.kalloc, false, false) == false);
  COR_CHECK_STR(bError(), BAD_TYPE);
  COR_CHECK(ldNormalizeInput(NULL, &corRest.kalloc, false, false));
  COR_CHECK(ldNormalizeInput(bTree("[]"), &corRest.kalloc, false, false));
}

COR_TEST(jsonLiterals)                                  // {"@type": "@json", "@value": ...}: one value, whatever is in it
{
  CorNode* entityP = bTree("{'^P':{'@type':'@json','@value':{'value':1}}}");
  COR_CHECK(ldNormalizeInput(entityP, &corRest.kalloc, true, false));
  COR_CHECK_STR(bSorted(entityP), "{'^P':{'type':'Property','value':{'@type':'@json','@value':{'value':1}}}}");
}

#if defined(__linux__)    // mocks
COR_TEST(serviceDescriptions)                           // no value, and its members are no sub-attributes
{
#define SERVICE "{'endpoint':'http://a.b','inputSchema':{'properties':{'type':'object','value':7}},'type':'ServiceDescription'}"
  ldServiceDescriptionAccepted = true;
  COR_CHECK_STR(bSorted(api("{" ID ",'S':" SERVICE "}")), "{'^S':" SERVICE "," XID);
  COR_CHECK_STR(bSorted(corTreeLookup(bDb("{" ID ",'S':" SERVICE "}"), B_PREFIX "S")),
                "{'@none':{'createdAt':T0,'endpoint':'http://a.b','inputSchema':{'properties':{'type':'object','value':7}},'modifiedAt':T0,'type':'ServiceDescription'}}");
}

COR_TEST(fragments)                                     // of a Merge Entity
{
  COR_CHECK_STR(bText(corTreeLookup(bEntityAs("{'P':{'Q':1,'unitCode':'MTR'}}", true, false), B_PREFIX "P")), "{'^Q':{'type':'Property','value':1},'unitCode':'MTR'}");
  COR_CHECK_STR(bText(bEntityAs("{'P':1,'Q':[1,2],'R':'x','S':[{'value':1},7],'U':[]}", true, true)),
                "{'^P':1,'^Q':[1,2],'^R':'x','^S':[{'type':'Property','value':1},7],'^U':[]}");
  COR_CHECK_STR(bSorted(bFragmentAs("{'P':[{'value':1},7]}", true)), "{'^P':{'@none':{'createdAt':T1,'modifiedAt':T1,'type':'Property','value':1},'@none':7},'createdAt':T1,'modifiedAt':T1}");
  COR_CHECK_STR(bText(bFragmentAs("{'P':1,'Q':[1,2]}", true)), "{'^P':1,'^Q':[1,2],'createdAt':T1,'modifiedAt':T1}");
}



// -----------------------------------------------------------------------------
//
// The database's form
//
COR_TEST(databaseForm)
{
#define TIMES "'createdAt':T0,'modifiedAt':T0"
  COR_CHECK_STR(bText(bDb("{" ID ",'P':{'type':'Relationship','object':'urn:a:b','datasetId':'urn:d:1','Q':{'type':'Property','value':1}}}")),
                "{'id':'urn:E1','type':'^T','^P':{'urn:d:1':{'type':'Relationship','value':'urn:a:b','^Q':{'type':'Property','value':1," TIMES "}," TIMES "}}," TIMES "}");
  COR_CHECK_STR(bSorted(bDb("{" ID ",'expiresAt':'2023-11-14T22:13:20Z','P':{'type':'Property','value':1,'observedAt':'2023-11-14T22:13:20.5Z','expiresAt':'2023-11-14T22:13:20Z'}}")),
                "{'^P':{'@none':{'createdAt':T0,'expiresAt':T0,'modifiedAt':T0,'observedAt':1700000000500000000,'type':'Property','value':1}},"
                "'createdAt':T0,'expiresAt':T0,'id':'urn:E1','modifiedAt':T0,'type':'^T'}");
  COR_CHECK_STR(bSorted(bDb("{" ID ",'P':{'type':'TemporalProperty','timeValue':'00:00:01Z'}}")),
                "{'^P':{'@none':{'@form':'Time','createdAt':T0,'modifiedAt':T0,'type':'TemporalProperty','value':1000000000}},'createdAt':T0,'id':'urn:E1','modifiedAt':T0,'type':'^T'}");
  COR_CHECK_STR(bSorted(bFragment("{'expiresAt':'urn:ngsi-ld:null','P':{'type':'Property','value':1,'observedAt':'urn:ngsi-ld:null'},'Q':{'type':'TemporalProperty','dateValue':'urn:ngsi-ld:null'}}")),
                "{'^P':{'@none':{'createdAt':T1,'modifiedAt':T1,'observedAt':'urn:ngsi-ld:null','type':'Property','value':1}},"
                "'^Q':{'@none':{'createdAt':T1,'dateValue':'urn:ngsi-ld:null','modifiedAt':T1,'type':'TemporalProperty'}},"
                "'createdAt':T1,'expiresAt':'urn:ngsi-ld:null','modifiedAt':T1}");
}

COR_TEST(nullGeometry)
{
  COR_CHECK_STR(bSorted(corTreeLookup(bFragment("{'P':{'type':'GeoProperty','value':'urn:ngsi-ld:null'}}"), B_PREFIX "P")),
                "{'@none':{'createdAt':T1,'modifiedAt':T1,'type':'GeoProperty','value':'urn:ngsi-ld:null'}}");
}

COR_TEST(databaseFormOfExpandedValues)                  // {"@value": ..., "@type": "DateTime"}, and expanded names
{
  CorNode* entityP = bTree("{'id':'urn:E1','expiresAt':{'@type':'DateTime','@value':'2023-11-14T22:13:20Z'},"
                           "'^P':{'type':'Property','value':1,'observedAt':{'@type':'DateTime','@value':'2023-11-14T22:13:20Z'}},"
                           "'^G':{'type':'GeoProperty','value':{'type':'https://purl.org/geojson/vocab#GeometryCollection','geometries':[7,{'type':'https://purl.org/geojson/vocab#Point',"
                           "'https://purl.org/geojson/vocab#coordinates':[1,2,3]}],'x':{'type':7}}}}");
  COR_CHECK(ldNormalizeInput(entityP, &corRest.kalloc, false, false));
  corTreeLookup(corTreeLookup(entityP, B_PREFIX "G"), "value")->flags |= KJF_ATTR_TERM;                    // as the expansion marks it
  corRest.requestStartTime = B_NOW + 1;
  ldApiEntityToDbModel(entityP, &corRest.kalloc, B_NOW);
  COR_CHECK_STR(bSorted(entityP),
                "{'^G':{'@none':{'createdAt':T1,'modifiedAt':T1,'type':'GeoProperty','value':{'geometries':[7,{'coordinates':[1,2,3],'type':'Point'}],'type':'GeometryCollection','x':{'type':7}}}},"
                "'^P':{'@none':{'createdAt':T1,'modifiedAt':T1,'observedAt':T0,'type':'Property','value':1}},'createdAt':T0,'expiresAt':T0,'id':'urn:E1','modifiedAt':T1}");
  ldApiEntityToDbModel(NULL, &corRest.kalloc, 0);
  ldApiEntityToDbModel(bTree("[]"), &corRest.kalloc, 0);

  entityP = bTree("{'expiresAt':{'@type':'DateTime'},'^P':{'type':'Property','value':1,'observedAt':{'x':1}}}");
  ldApiEntityToDbModel(entityP, &corRest.kalloc, B_NOW);
  COR_CHECK_STR(bText(corTreeLookup(entityP, "expiresAt")), "{'@type':'DateTime'}");
}

COR_TEST(keptTimes)                                     // of an object the broker carries over into the write
{
  bInit();
  CorNode* entityP = bTree("{'^P':{'type':'Property','value':1,'createdAt':5,'^Q':{'type':'Property','value':1,'modifiedAt':6},'^R':{'type':'Property','value':1,'createdAt':7,'modifiedAt':8}}}");
  ldApiEntityToDbModel(entityP, &corRest.kalloc, 9);
  COR_CHECK_STR(bSorted(entityP),
                "{'^P':{'@none':{'^Q':{'createdAt':T0,'modifiedAt':6,'type':'Property','value':1},'^R':{'createdAt':7,'modifiedAt':8,'type':'Property','value':1},"
                "'createdAt':5,'modifiedAt':T0,'type':'Property','value':1}},'createdAt':9,'modifiedAt':T0}");
}



// -----------------------------------------------------------------------------
//
// ldEntityToApi
//
COR_TEST(apiForm)
{
  CorNode* entityP = bDb("{" ID ",'expiresAt':" TIME ",'P':[{'type':'Property','value':1,'observedAt':" TIME ",'Q':{'type':'Property','value':{'observedAt':5,'type':'Property','value':3}}},"
                         "{'type':'Property','value':2,'datasetId':'urn:d:1'}],'R':{'type':'Relationship','object':'urn:a:b','datasetId':'urn:d:2'}}");
  CorNode* keptP   = corTreeClone(&corRest.kalloc, entityP);

  ldEntityToApi(entityP, &corRest.kalloc);
#define ISO_T0 "'createdAt':'2023-11-14T22:13:20Z'"
#define ISO_M0 "'modifiedAt':'2023-11-14T22:13:20Z'"
  COR_CHECK_STR(bSorted(entityP),
                "{'^P':[{'^Q':{" ISO_T0 "," ISO_M0 ",'type':'Property','value':{'observedAt':5,'type':'Property','value':3}}," ISO_T0 "," ISO_M0 ",'observedAt':" TIME ",'type':'Property','value':1},"
                "{" ISO_T0 ",'datasetId':'urn:d:1'," ISO_M0 ",'type':'Property','value':2}],"
                "'^R':{" ISO_T0 ",'datasetId':'urn:d:2'," ISO_M0 ",'object':'urn:a:b','type':'Relationship'},"
                ISO_T0 ",'expiresAt':" TIME ",'id':'urn:E1'," ISO_M0 ",'type':'^T'}");

  ldEntityToApiTimesKept(keptP, &corRest.kalloc);
  COR_CHECK_STR(bSorted(corTreeLookup(keptP, B_PREFIX "R")), "{'createdAt':T0,'datasetId':'urn:d:2','modifiedAt':T0,'object':'urn:a:b','type':'Relationship'}");

  ldEntityToApi(NULL, &corRest.kalloc);
  ldEntityToApi(bTree("[]"), &corRest.kalloc);
  ldEntityToApiTimesKept(NULL, &corRest.kalloc);
  ldEntityToApiTimesKept(bTree("[]"), &corRest.kalloc);
}

COR_TEST(apiFormOfTemporalEntities)                     // each attribute an array of instances, in the store's form
{
  CorNode* entityP = bTree("{'id':'urn:E1','^P':[{'type':'JsonProperty','value':[1],'createdAt':1700000000000000000},7],'^Q':7,'^R':{'@none':7},'^S':{},'^U':[{'type':'Property','value':[1]}],"
                           "'^V':{'@none':7,'urn:d:1':8}}");
  ldEntityToApi(entityP, &corRest.kalloc);
  COR_CHECK_STR(bText(entityP), "{'id':'urn:E1','^P':[{'type':'JsonProperty','json':[1]," ISO_T0 "},7],'^Q':7,'^R':{'@none':7},'^S':{},'^U':[{'type':'Property','value':[1]}],'^V':[7,8]}");
}

COR_TEST(oneElementArrays)                              // compaction of JSON-LD: a Property's value, a Relationship's object - not what @type @json, @list, @language hold
{
  COR_CHECK_STR(bSorted(api("{" ID ",'P':{'type':'Property','value':[7]}}")),              "{'^P':{'type':'Property','value':7}," XID);
  COR_CHECK_STR(bSorted(api("{" ID ",'P':{'type':'Property','value':[{'a':[1,2]}]}}")),    "{'^P':{'type':'Property','value':{'^a':[1,2]}}," XID);
  COR_CHECK_STR(bSorted(api("{" ID ",'P':{'type':'Property','value':[]}}")),               "{'^P':{'type':'Property','value':[]}," XID);
  CorNode* entityP = bTree("{'^P':{'@none':{'type':'Property','value':[[1,2]]}},'^R':{'@none':{'type':'Relationship','value':['urn:a:b']}},'^Q':{'@none':{'type':'Property','value':[{'a':1}]}}}");      // as an older broker stored them
  ldEntityToApi(entityP, &corRest.kalloc);
  COR_CHECK_STR(bText(entityP), "{'^P':{'type':'Property','value':[1,2]},'^R':{'type':'Relationship','object':'urn:a:b'},'^Q':{'type':'Property','value':{'a':1}}}");
  COR_CHECK_STR(bSorted(api("{" ID ",'P':{'type':'ListProperty','valueList':[7]}}")),      "{'^P':{'type':'ListProperty','valueList':[7]}," XID);
  COR_CHECK_STR(bSorted(api("{" ID ",'P':{'type':'JsonProperty','json':[7]}}")),           "{'^P':{'json':[7],'type':'JsonProperty'}," XID);
}

COR_TEST(apiFormOutOfMemory)                            // a time that cannot be text stays the number it is
{
  CorNode* entityP = bDb("{" ID ",'P':{'type':'TemporalProperty','dateTimeValue':" TIME "}}");
  ldEntityToApi(entityP, bOomMock(0));
  COR_CHECK(bOomDoneMock());
  COR_CHECK_STR(bSorted(entityP), "{'^P':{'createdAt':T0,'dateTimeValue':1767323045000000000,'modifiedAt':T0,'type':'TemporalProperty'},'createdAt':T0,'id':'urn:E1','modifiedAt':T0,'type':'^T'}");
}



// -----------------------------------------------------------------------------
//
// Concise and simplified - § 5.3.2.3, § 5.3.2.4
//
COR_TEST(conciseFormat)
{
#define CONC(attrs, expected)  COR_CHECK_STR(concise(attrs), "{" expected "," XID)
  CONC("'P':{'type':'Property','value':1}",                                       "'^P':1");
  CONC("'P':{'type':'Property','value':1,'unitCode':'MTR'}",                      "'^P':{'unitCode':'MTR','value':1}");
  CONC("'P':{'type':'Property','value':1,'datasetId':'urn:d:1'}",                 "'^P':{'datasetId':'urn:d:1','value':1}");
  CONC("'P':{'type':'Property','value':1,'Q':{'type':'Property','value':2}}",     "'^P':{'^Q':2,'value':1}");
  CONC("'P':{'type':'GeoProperty','value':" POINT "}",                            "'^P':" POINT);
  CONC("'P':{'type':'Relationship','object':'urn:a:b'}",                          "'^P':{'object':'urn:a:b'}");
  CONC("'P':{'type':'LanguageProperty','languageMap':{'en':'x'}}",                "'^P':{'languageMap':{'en':'x'}}");
  CONC("'P':{'type':'VocabProperty','vocab':'x'}",                                "'^P':{'vocab':'^x'}");
  CONC("'P':{'type':'JsonProperty','json':{'type':'Property'}}",                  "'^P':{'json':{'type':'Property'}}");
  CONC("'P':{'type':'TemporalProperty','dateValue':'2026-01-02'}",                "'^P':{'dateValue':'2026-01-02'}");
  CONC("'P':[{'type':'Property','value':1},{'type':'Property','value':2,'datasetId':'urn:d:1'}]", "'^P':[{'value':1},{'datasetId':'urn:d:1','value':2}]");

  CorNode* entityP = bTree("{'^P':{'value':1,'type':'Property'},'^Q':{'a':1},'^R':7}");
  COR_CHECK(ldToConcise(entityP, NULL));
  COR_CHECK_STR(bText(entityP), "{'^P':1,'^Q':{'a':1},'^R':7}");
  entityP = bTree("{'^P':{'unitCode':'MTR','value':1,'type':'Property'}}");              // "type" the last member
  COR_CHECK(ldToConcise(entityP, NULL));
  COR_CHECK_STR(bText(entityP), "{'^P':{'unitCode':'MTR','value':1}}");
  COR_CHECK(ldToConcise(NULL, NULL) == false);
  COR_CHECK(ldToConcise(bTree("[]"), NULL) == false);
}

COR_TEST(simplifiedFormat)
{
#define SIMP(attrs, expected)  COR_CHECK_STR(simplified(attrs), "{" expected "," XID)
  SIMP("'P':{'type':'Property','value':1,'unitCode':'MTR','Q':{'type':'Property','value':2}}", "'^P':1");
  SIMP("'P':{'type':'GeoProperty','value':" POINT "}",                            "'^P':" POINT);
  SIMP("'P':{'type':'Relationship','object':'urn:a:b'}",                          "'^P':'urn:a:b'");
  SIMP("'P':{'type':'LanguageProperty','languageMap':{'en':'x'}}",                "'^P':{'languageMap':{'en':'x'}}");
  SIMP("'P':{'type':'VocabProperty','vocab':'x','observedAt':" TIME "}",          "'^P':{'vocab':'^x'}");
  SIMP("'P':{'type':'JsonProperty','json':[7]}",                                  "'^P':{'json':[7]}");
  SIMP("'P':{'type':'ListProperty','valueList':[1,2]}",                           "'^P':[1,2]");
  SIMP("'P':{'type':'ListRelationship','objectList':['urn:a:b','urn:c:d']}",      "'^P':['urn:a:b','urn:c:d']");
  SIMP("'P':{'type':'TemporalProperty','timeValue':'01:02:03Z'}",                 "'^P':{'timeValue':'01:02:03Z'}");
  SIMP("'P':[{'type':'Property','value':1},{'type':'LanguageProperty','languageMap':{'en':'x'},'datasetId':'urn:d:1'},{'type':'Relationship','object':'urn:a:b','datasetId':'urn:d:2'}]",
       "'^P':{'dataset':{'@none':1,'urn:d:1':{'languageMap':{'en':'x'}},'urn:d:2':'urn:a:b'}}");

  CorNode* entityP = bTree("{'^P':[7,{'type':'Property'},{'type':'Property','value':1}],'^Q':{'a':1}}");
  COR_CHECK(ldToSimplified(entityP, &corRest.kalloc));
  COR_CHECK_STR(bText(entityP), "{'^P':{'dataset':{'@none':1}},'^Q':{'a':1}}");
  COR_CHECK(ldToSimplified(NULL, NULL) == false);
  COR_CHECK(ldToSimplified(bTree("[]"), NULL) == false);
  COR_CHECK(ldAttrValueNode(bTree("7")) == NULL);
}

COR_TEST(simplifiedLinkedEntities)                      // join=inline: the entity in place of its URI - § 5.3.2.4 "Representations of Linked Entities"
{
#define LINKED(n)  "{'id':'urn:L" n "','type':'^L','^A':{'type':'Property','value':" n "}}"
#define PLAIN(n)   "{'id':'urn:L" n "','type':'^L','^A':" n "}"
  CorNode* entityP = bTree("{'^P':{'type':'Relationship','object':'urn:L1','entity':" LINKED("1") "},"
                           "'^Q':{'type':'Relationship','object':['urn:L1','urn:L2'],'entity':[" LINKED("1") "," LINKED("2") "]},"
                           "'^R':{'type':'ListRelationship','objectList':['urn:L1','urn:L2'],'entityList':[" LINKED("1") "," LINKED("2") "]}}");
  ldToSimplified(entityP, &corRest.kalloc);
  COR_CHECK_STR(bText(entityP), "{'^P':" PLAIN("1") ",'^Q':[" PLAIN("1") "," PLAIN("2") "],'^R':[" PLAIN("1") "," PLAIN("2") "]}");

  entityP = bTree("{'^P':[{'type':'Relationship','object':'urn:L1','entity':" LINKED("1") "},"
                  "{'type':'Relationship','object':['urn:L1','urn:L2'],'datasetId':'urn:d:1','entity':[" LINKED("1") "," LINKED("2") "]},"
                  "{'type':'Relationship','object':'urn:L3','datasetId':'urn:d:2'}]}");
  ldToSimplified(entityP, &corRest.kalloc);
  COR_CHECK_STR(bText(entityP), "{'^P':{'dataset':{'@none':" PLAIN("1") ",'urn:d:1':[" PLAIN("1") "," PLAIN("2") "],'urn:d:2':'urn:L3'}}}");
}



// -----------------------------------------------------------------------------
//
// Generated entities: every attribute type, several instances, sub-attributes to a depth of four
//
static unsigned int seed;

static unsigned int rnd(unsigned int n)
{
  seed = seed * 1103515245 + 12345;
  return (seed >> 16) % n;
}

static int scalar(char* out)
{
  static const char* scalarV[] = { "0", "-7", "9007199254740993", "1.5", "-2.5e-7", "true", "false", "'x'", "''", "'a b'", "'2026-01-02T03:04:05Z'", "'\xc3\xa5'", "'urn:a:b'" };
  return sprintf(out, "%s", scalarV[rnd(13)]);
}

static int attribute(char* out, int depth, const char* datasetId, bool compound)
{
  static const char* valueV[] =
  {
    "'type':'GeoProperty','value':{'type':'Point','coordinates':[1.5,2,3]}",
    "'type':'GeoProperty','value':{'type':'Polygon','coordinates':[[[1,2],[3,4],[5,6],[1,2]]]}",
    "'type':'Relationship','object':'urn:a:b'",
    "'type':'Relationship','object':['urn:a:b','urn:c:d']",
    "'type':'LanguageProperty','languageMap':{'en':'x','fr':['y','z'],'@none':'w'}",
    "'type':'VocabProperty','vocab':'^A'",
    "'type':'VocabProperty','vocab':['^A','^B']",
    "'type':'ListProperty','valueList':[1,'x',{'^a':[2,3]}]",
    "'type':'ListRelationship','objectList':['urn:a:b','urn:a:b']",
    "'type':'JsonProperty','json':{'type':'Property','value':{'object':[1]}}",
    "'type':'JsonProperty','json':null",
    "'type':'TemporalProperty','dateTimeValue':'2026-01-02T03:04:05.25Z'",
    "'type':'TemporalProperty','dateValue':'1969-01-02'",
    "'type':'TemporalProperty','timeValue':'23:59:59.999Z'"
  };
  static const char* compoundV[] =
  {
    "[1,2]", "[]", "{'^a':1}", "{'type':'^Property','value':{'object':1}}", "[{'^a':1},{'^b':[[],2]}]", "{'observedAt':7,'createdAt':'x'}", "{}"
  };
  int len = sprintf(out, "{");
  int ix  = rnd(20);

  if (ix < 14)
    len += sprintf(&out[len], "%s", valueV[ix]);
  else if (compound && (ix < 17))
    len += sprintf(&out[len], "'type':'Property','value':%s", compoundV[rnd(7)]);
  else
  {
    len += sprintf(&out[len], "'type':'Property','value':");
    len += scalar(&out[len]);
    if (rnd(2) == 0)
      len += sprintf(&out[len], ",'unitCode':'MTR'");
  }
  if (rnd(3) == 0)
    len += sprintf(&out[len], ",'observedAt':" TIME);
  if (datasetId != NULL)
    len += sprintf(&out[len], ",'datasetId':'%s'", datasetId);
  for (int i = 0; (depth > 0) && (i < 3); i++)
  {
    if (rnd(2) == 0)
    {
      len += sprintf(&out[len], ",'^s%d':", i);
      len += attribute(&out[len], depth - 1, NULL, compound);
    }
  }
  return len + sprintf(&out[len], "}");
}

static const char* generated(int n, bool compound)
{
  static char text[256 * 1024];
  int         len = sprintf(text, "{'id':'urn:E%d','type':'^T','scope':['/a','/b']", n);

  seed = n * 7919 + 1;
  for (int a = rnd(5); a >= 0; a--)
  {
    int instances = rnd(4);
    len += sprintf(&text[len], ",'^P%d':", a);
    if (instances < 2)
      len += attribute(&text[len], 4, (instances == 0) ? NULL : "urn:d:1", compound);
    else
    {
      len += sprintf(&text[len], "[");
      for (int i = 0; i < instances; i++)
      {
        char datasetId[32];
        snprintf(datasetId, sizeof(datasetId), "urn:d:%d", i);
        len += sprintf(&text[len], "%s", (i == 0) ? "" : ",");
        len += attribute(&text[len], 3, (i == 0) ? NULL : datasetId, compound);
      }
      len += sprintf(&text[len], "]");
    }
  }
  sprintf(&text[len], "}");
  return text;
}

static void same(int n, const char* got, const char* expected)       // the rest of both texts, from a bit before where they part
{
  int ix = 0;

  while ((got[ix] != 0) && (got[ix] == expected[ix]))
    ++ix;
  if (got[ix] == expected[ix])
    return;

  char part[2][120];
  ix = (ix > 50) ? ix - 50 : 0;
  snprintf(part[0], sizeof(part[0]), "%d: %s", n, &got[ix]);
  snprintf(part[1], sizeof(part[1]), "%d: %s", n, &expected[ix]);
  COR_CHECK_STR(part[0], part[1]);
}

COR_TEST(thereAndBack)                                  // stored, and read again: the entity that was sent
{
  bInit();
  for (int n = 0; n < 1000; n++)
  {
    const char* text = generated(n, true);
    same(n, bSorted(api(text)), bSorted(bTree(text)));
    corAllocBufferReset(&corRest.kalloc, true);
    corNgsild.contextP = NULL;
  }
}

COR_TEST(mergedAndSetTwice)                             // the same as once - and as the entity itself, when that is what is merged
{
  int merged = 0;

  bInit();
  for (int n = 0; n < 1000; n++)
  {
    CorNode* entityP = bDb(generated(n, true));
    CorNode* setP    = corTreeClone(&corRest.kalloc, entityP);
    CorNode* againP  = corTreeClone(&corRest.kalloc, entityP);

    COR_CHECK(ldEntityMerge(entityP, bFragment(generated(n, true)), NULL, B_NOW + 1, &corRest.kalloc));
    ldEntityToApi(entityP, &corRest.kalloc);
    ldStripSysAttrs(entityP);
    same(n, bSorted(entityP), bSorted(bTree(generated(n, true))));

    entityP = againP;
    if (ldEntityMerge(entityP, bFragment(generated(n + 1000, true)), NULL, B_NOW + 1, &corRest.kalloc) == true)
    {
      const char* once = bSorted(entityP);
      COR_CHECK(ldEntityMerge(entityP, bFragment(generated(n + 1000, true)), NULL, B_NOW + 1, &corRest.kalloc));
      same(n, bSorted(entityP), once);
      ++merged;
    }
    bError();                                                                             // an attribute of another type: refused

    ldEntityAttrsSet(setP, bFragment(generated(n + 1000, true)), true, B_NOW + 1, NULL, &corRest.kalloc);
    const char* once = bSorted(setP);
    ldEntityAttrsSet(setP, bFragment(generated(n + 1000, true)), true, B_NOW + 1, NULL, &corRest.kalloc);
    same(n, bSorted(setP), once);

    corAllocBufferReset(&corRest.kalloc, true);
    corNgsild.contextP = NULL;
  }
  COR_CHECK(merged > 50);
}

COR_TEST(conciseSaysTheSame)                            // ... read in the concise format, and sent again
{
  bInit();
  for (int n = 0; n < 1000; n++)
  {
    const char* text     = generated(n, false);
    CorNode*    conciseP = api(text);

    COR_CHECK(ldToConcise(conciseP, &corRest.kalloc));
    same(n, bSorted(api(bText(conciseP))), bSorted(bTree(text)));
    corAllocBufferReset(&corRest.kalloc, true);
    corNgsild.contextP = NULL;
  }
}

COR_TEST(normalizedOutOfMemory)                         // the value stays as it was sent
{
  bInit();
  CorNode* entityP = bTree("{'^P':1,'^G':{'type':'Point','coordinates':[1,2]}}");
  COR_CHECK(ldNormalizeInput(entityP, bOomMock(0), false, false));
  COR_CHECK(bOomDoneMock());
  corRest.kallocP = bOomMock(0);
  COR_CHECK(ldNormalizeInput(entityP, &corRest.kalloc, false, false));
  COR_CHECK(bOomDoneMock());
  corRest.kallocP = &corRest.kalloc;
  COR_CHECK_STR(bText(entityP), "{'^P':1,'^G':{'type':'Point','coordinates':[1,2]}}");
}
#endif  // mocks
