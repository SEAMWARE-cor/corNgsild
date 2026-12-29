//
// FILE            ldCheckAttributeTest.c
//
// AUTHOR          Ken Zangelin
//
// Copyright 2026 Seamware
// SPDX-License-Identifier: Apache-2.0
//
// Attributes: TS 104-175 § 5.2.6.4.3 - § 5.2.6.4.10, § 8.2.3 (the NGSI-LD Null), § 8.4 (update and merge)
//
#include "corTree/corTreeLookup.h"      // corTreeLookup

#include "corNgsild/LdNormalizeInput.h" // ldNormalizeInput
#include "corNgsild/ldCheckAttribute.h" // ldCheckAttribute

#include "testNgsild.A.h"               // test*



// -----------------------------------------------------------------------------
//
// attrP - the attribute the last check was about, as the check left it
//
static CorNode* attrP;


// -----------------------------------------------------------------------------
//
// check - an attribute as a client sends it: expanded, normalized and checked
//
// NULL if it is accepted, else the detail of the 400
//
static const char* check(LdOp op, const char* name, const char* json)
{
  static char detail[sizeof(corRest.out.problemDetail)];
  char        entity[4096];

  snprintf(entity, sizeof(entity), "{'id': 'urn:e:1', 'type': 'Room', '%s': %s}", name, json);
  testRequest("/");

  CorNode* entityP = testExpanded(entity);
  bool     merge   = (op == LdOpMergeEntity) || (op == LdOpBatchMerge);

  COR_CHECK_INT(ldNormalizeInput(entityP, &corRest.kalloc, merge, false), true);
  testAccepted();

  attrP = entityP->value.tail;
  if (ldCheckAttribute(attrP, op, LdAttrNone, &corRest.kalloc) == true)
  {
    testAccepted();
    return NULL;
  }

  COR_CHECK_INT(corRest.out.httpStatusCode, 400);
  COR_CHECK_STR(corRest.out.problemType, LD_ERROR_BAD_REQUEST_DATA);
  snprintf(detail, sizeof(detail), "%s", corRest.out.problemDetail);
  testProblemClear();
  return detail;
}

#define CREATE(json)  check(LdOpCreateEntity, "p", json)
#define MERGE(json)   check(LdOpMergeEntity,  "p", json)
#define UPDATE(json)  check(LdOpUpdateEntity, "p", json)

#define P "Attribute '" VOCAB "p'"


COR_TEST(accepted)
{
  static const char* okV[] =
  {
    "21",
    "{'type': 'Property', 'value': 21, 'unitCode': 'anything at all', 'observedAt': '2026-01-02T03:04:05.678Z', 'datasetId': 'urn:d:1'}",
    "{'type': 'Property', 'value': {'a': [1, {'b': false}]}, 'valueType': 'Reading', 'expiresAt': '2036-01-02T03:04:05Z'}",
    "{'value': 21, 'accuracy': {'value': 0.5, 'by': {'object': 'urn:sensor:1'}}}",
    "{'value': 1, 'accuracy': [{'value': 0.5}, {'value': 0.6, 'datasetId': 'urn:d:1'}]}",
    "{'type': 'Relationship', 'object': 'urn:e:2', 'objectType': 'Floor'}",
    "{'type': 'Relationship', 'object': ['urn:e:2', 'urn:e:3'], 'objectType': ['Floor', 'Storey']}",
    "{'type': 'GeoProperty', 'value': {'type': 'Point', 'coordinates': [1, 2]}}",
    "{'type': 'LanguageProperty', 'languageMap': {'en': 'room', 'fr-CH': ['salle', 'piece'], '@none': 'x'}, 'valueType': 'langString'}",
    "{'type': 'VocabProperty', 'vocab': 'open'}",
    "{'type': 'VocabProperty', 'vocab': ['open', 'shut']}",
    "{'type': 'ListProperty', 'valueList': [1, 'a', {'b': 2}], 'unitCode': 'CEL'}",
    "{'type': 'ListProperty', 'valueList': []}",
    "{'type': 'ListRelationship', 'objectList': ['urn:e:2', 'urn:e:3']}",
    "{'type': 'JsonProperty', 'json': null}",
    "{'type': 'JsonProperty', 'json': 'urn:ngsi-ld:null'}",
    "{'type': 'JsonProperty', 'json': {'a': null, 'b': 'urn:ngsi-ld:null'}}",
    "{'value': {'@type': 'DateTime', '@value': '2026-01-02T03:04:05Z'}}",
    "{'value': {'@type': 'https://uri.etsi.org/ngsi-ld/DateTime', '@value': '2026-01-02T03:04:05Z'}}"
  };

  for (unsigned int ix = 0; ix < sizeof(okV) / sizeof(okV[0]); ix++)
  {
    const char* detail = CREATE(okV[ix]);

    if (detail != NULL)
      printf("  %s\n", okV[ix]);
    COR_CHECK_STR(detail, NULL);
  }

  testRequest("/");
  COR_CHECK_INT(ldCheckAttribute(testTree("5"), LdOpCreateEntity, LdAttrNone, NULL), true);  // simplified: nothing to check
  COR_CHECK_INT(ldCheckAttribute(NULL, LdOpCreateEntity, LdAttrNone, NULL), false);
  testBad("Attribute is NULL");
}


COR_TEST(values)
{
  COR_CHECK_STR(CREATE("{'type': 'Property'}"),                          P " of type Property must have 'value'");
  COR_CHECK_STR(CREATE("{'type': 'Relationship'}"),                      P " of type Relationship must have 'object'");
  COR_CHECK_STR(CREATE("{'type': 'GeoProperty'}"),                       P " of type GeoProperty must have 'value'");
  COR_CHECK_STR(CREATE("{'type': 'LanguageProperty'}"),                  P " of type LanguageProperty must have 'languageMap'");
  COR_CHECK_STR(CREATE("{'type': 'VocabProperty'}"),                     P " of type VocabProperty must have 'vocab'");
  COR_CHECK_STR(CREATE("{'type': 'ListProperty'}"),                      P " of type ListProperty must have 'valueList'");
  COR_CHECK_STR(CREATE("{'type': 'ListRelationship'}"),                  P " of type ListRelationship must have 'objectList'");
  COR_CHECK_STR(CREATE("{'type': 'JsonProperty'}"),                      P " of type JsonProperty must have 'json'");
  COR_CHECK_STR(CREATE("{'type': 'Relationship', 'value': 'urn:e:2'}"),  P " of type Relationship carries its value in 'object', not 'value'");
  COR_CHECK_STR(MERGE("{'type': 'Relationship', 'value': 'urn:e:2'}"),   P " of type Relationship carries its value in 'object', not 'value'");
  COR_CHECK_STR(CREATE("{'type': 'Property', 'value': 1, 'object': 'urn:e:2'}"), P " has 2 value keys (only one allowed)");
  COR_CHECK_STR(CREATE("{'type': 'Property', 'value': null}"),           "JSON null is not allowed in NGSI-LD (attribute '" VOCAB "p', field 'value')");
  COR_CHECK_STR(CREATE("{'value': 1, 'sub': null}"),                       "JSON null is not allowed in NGSI-LD (attribute '" VOCAB "sub', field 'value')");

  COR_CHECK_STR(CREATE("{'type': 'Relationship', 'object': 5}"),         "Relationship '" VOCAB "p': 'object' must be a URI string or an array of URI strings");
  COR_CHECK_STR(CREATE("{'type': 'Relationship', 'object': ['urn:e:1', 5]}"), "Relationship '" VOCAB "p': 'object' array items must be URI strings");
  COR_CHECK(CREATE("{'type': 'Relationship', 'object': 'no uri'}") != NULL);
  COR_CHECK(CREATE("{'type': 'Relationship', 'object': ['urn:e:1', 'no uri']}") != NULL);
  COR_CHECK_STR(CREATE("{'type': 'GeoProperty', 'value': 'here'}"),      "GeoJSON value must be an object");
  COR_CHECK_STR(CREATE("{'type': 'ListProperty', 'valueList': 5}"),      "ListProperty '" VOCAB "p': 'valueList' must be an array");
  COR_CHECK_STR(CREATE("{'type': 'ListRelationship', 'objectList': 5}"), "'objectList' must be a JSON array");
  COR_CHECK_STR(CREATE("{'type': 'ListRelationship', 'objectList': [5]}"), "'objectList' items must be URIs or {\"object\": <URI>}");
  COR_CHECK(CREATE("{'type': 'ListRelationship', 'objectList': ['no uri']}") != NULL);
  COR_CHECK(CREATE("{'value': {'@type': 'DateTime', '@value': 'yesterday'}}") != NULL);
  COR_CHECK(CREATE("{'value': {'@value': 1, 'a': 2}}") != NULL);
}


COR_TEST(vocabIsStrings)
{
  static const char* detail = "VocabProperty '" VOCAB "p': 'vocab' must be a string or array of strings";

  COR_CHECK_STR(CREATE("{'type': 'VocabProperty', 'vocab': 5}"), detail);
  COR_CHECK_STR(CREATE("{'type': 'VocabProperty', 'vocab': ['open', 5]}"), detail);
  COR_CHECK_STR(CREATE("{'type': 'VocabProperty', 'vocab': [{'a': 1}, 'open']}"), detail);
}


COR_TEST(languageMaps)
{
#define LM(map) CREATE("{'type': 'LanguageProperty', 'languageMap': " map "}")
  COR_CHECK_STR(LM("'room'"),                "'languageMap' must be a JSON object");
  COR_CHECK_STR(LM("{'': 'room'}"),          "'languageMap' has an empty language key");
  COR_CHECK_STR(LM("{'not_a_tag': 'room'}"), "'languageMap' key is not an RFC 5646 language tag: 'not_a_tag'");
  COR_CHECK_STR(LM("{'en': 5}"),             "languageMap values must be strings or arrays of strings (key 'en')");
  COR_CHECK_STR(LM("{'en': ''}"),            "languageMap value for 'en' is an empty string");
  COR_CHECK_STR(LM("{'en': []}"),            "languageMap value for 'en' is an empty array");
  COR_CHECK_STR(LM("{'en': ['a', '']}"),     "languageMap value for 'en' must be a non-empty string");
  COR_CHECK_STR(LM("{'en': ['a', 5]}"),      "languageMap value for 'en' must be a non-empty string");
  COR_CHECK_STR(CREATE("{'type': 'LanguageProperty', 'languageMap': {'en': 'x'}, 'valueType': 'xsd:string'}") != NULL ? "refused" : NULL, "refused");
}


COR_TEST(members)
{
  static const char* memberV[][2] =
  {
    { "'observedAt': 5",               P ": 'observedAt' must be a string" },
    { "'observedAt': 'yesterday'",     P ": 'observedAt' is not a valid ISO 8601 DateTime: 'yesterday'" },
    { "'expiresAt': 5",                P ": 'expiresAt' must be a string" },
    { "'expiresAt': 'tomorrow'",       P ": 'expiresAt' is not a valid ISO 8601 DateTime: 'tomorrow'" },
    { "'unitCode': 5",                 P ": 'unitCode' must be a string" },
    { "'datasetId': 5",                P ": 'datasetId' must be a URI string" }
  };

  //
  // The same whether the type of the attribute is known, or the fragment of a merge says nothing about it
  //
  for (unsigned int ix = 0; ix < sizeof(memberV) / sizeof(memberV[0]); ix++)
  {
    char json[256];

    snprintf(json, sizeof(json), "{'type': 'Property', 'value': 1, %s}", memberV[ix][0]);
    COR_CHECK_STR(CREATE(json), memberV[ix][1]);
    snprintf(json, sizeof(json), "{%s}", memberV[ix][0]);
    COR_CHECK_STR(MERGE(json), memberV[ix][1]);
  }
  COR_CHECK(CREATE("{'value': 1, 'datasetId': 'no uri'}") != NULL);
  COR_CHECK(MERGE("{'datasetId': 'no uri'}") != NULL);
  COR_CHECK(strstr(CREATE("{'value': 1, 'datasetId': 'urn:ngsi-ld:null'}"), "cannot be set to the NGSI-LD Null") != NULL);
  COR_CHECK(strstr(MERGE("{'datasetId': 'urn:ngsi-ld:null'}"), "cannot be set to the NGSI-LD Null") != NULL);

  COR_CHECK_STR(CREATE("{'type': 'Property', 'value': 1, 'valueType': 5}"), P ": 'valueType' must be a string");
  COR_CHECK_STR(CREATE("{'type': 'Relationship', 'object': 'urn:e:1', 'objectType': 5}"), P ": 'objectType' must be a string or an array of strings");
  COR_CHECK_STR(CREATE("{'type': 'Relationship', 'object': 'urn:e:1', 'objectType': ['a', 5]}"), P ": 'objectType' must be a string or an array of strings");
  COR_CHECK_STR(CREATE("{'type': 'Relationship', 'object': 'urn:e:1', 'unitCode': 'CEL'}"), P " of type Relationship has a forbidden NGSI-LD term: 'unitCode'");
  COR_CHECK_STR(CREATE("{'type': 'Property', 'value': 1, 'previousValue': 2}"), P " of type Property has a forbidden NGSI-LD term: 'previousValue'");
  COR_CHECK(strstr(CREATE("{'value': 1, 'id': 'urn:x:1'}"), "it cannot name a sub-attribute") != NULL);

  // Output only: ignored (§ 5.2.6.4.3)
  COR_CHECK_STR(CREATE("{'type': 'Property', 'createdAt': '2020-01-01T00:00:00Z', 'value': 1, 'modifiedAt': 'x'}"), NULL);
  COR_CHECK(corTreeLookup(attrP, "createdAt")  == NULL);
  COR_CHECK(corTreeLookup(attrP, "modifiedAt") == NULL);
  COR_CHECK(corTreeLookup(attrP, "value")      != NULL);
}


COR_TEST(memberTwice)
{
  testRequest("/");
  COR_CHECK_INT(ldCheckAttribute(testTree("{'type': 'Property', 'observedAt': '2026-01-02T03:04:05Z', 'value': 1, 'observedAt': '2026-01-02T03:04:05Z'}"),
                                 LdOpCreateEntity, LdAttrNone, NULL), false);
  testBad("has the member 'observedAt' twice");
}


COR_TEST(names)
{
  COR_CHECK_STR(check(LdOpCreateEntity, "location", "{'type': 'Property', 'value': 1}"),
                "Attribute 'location' is reserved by spec § 5.2.6.4.1 and must be of type GeoProperty (got Property)");
  COR_CHECK_STR(check(LdOpCreateEntity, "location", "{'type': 'Point', 'coordinates': [1, 2]}"), NULL);
  COR_CHECK_STR(check(LdOpCreateEntity, "unitCode", "{'type': 'Property', 'value': 1}"),
                "'unitCode' is a structural sub-attribute and cannot be used as an Attribute name");

  testRequest("/");
  COR_CHECK_INT(ldCheckAttribute(testTree("{'p': {'type': 'ServiceDescription'}}")->value.head, LdOpCreateEntity, LdAttrNone, NULL), false);
  testBad("attribute 'p': 'ServiceDescription' is not an NGSI-LD Attribute type");
}


//
// On a tree that is not expanded: the short forms
//
COR_TEST(langString)
{
  static const char* typeV[] = { "langString", "rdf:langString", "http://www.w3.org/1999/02/22-rdf-syntax-ns#langString" };

  testRequest("/");
  for (int ix = 0; ix < 3; ix++)
  {
    char json[256];

    snprintf(json, sizeof(json), "{'type': 'LanguageProperty', 'languageMap': {'en': 'x'}, 'valueType': '%s'}", typeV[ix]);
    COR_CHECK_INT(ldCheckAttribute(testTree(json), LdOpCreateEntity, LdAttrNone, NULL), true);
    testAccepted();
  }
}


COR_TEST(typeChange)
{
  testRequest("/");
  CorNode* nodeP = testTree("{'p': {'type': 'Relationship', 'object': 'urn:e:1'}}")->value.head;
  COR_CHECK_INT(ldCheckAttribute(nodeP, LdOpUpdateEntity, LdAttrRelationship, NULL), true);
  COR_CHECK_INT(ldCheckAttribute(nodeP, LdOpUpdateEntity, LdAttrProperty, NULL), false);
  testBad("Cannot change attribute 'p' type from Property to Relationship");
}


//
// § 8.2.3: allowed in the fragments of an update or a merge, else BadRequestData
//
COR_TEST(ngsildNull)
{
  static const struct { const char* attr; const char* detail; } nV[] =
  {
    { "{'type': 'Property', 'value': 'urn:ngsi-ld:null'}",                         "'urn:ngsi-ld:null' is not allowed as the value of attribute '" VOCAB "p'" },
    { "{'type': 'Relationship', 'object': 'urn:ngsi-ld:null'}",                    "'urn:ngsi-ld:null' is not allowed as the value of attribute '" VOCAB "p'" },
    { "{'type': 'VocabProperty', 'vocab': 'urn:ngsi-ld:null'}",                    "'urn:ngsi-ld:null' is not allowed as the value of attribute '" VOCAB "p'" },
    { "{'type': 'LanguageProperty', 'languageMap': {'@none': 'urn:ngsi-ld:null'}}", "'urn:ngsi-ld:null' is not allowed as the languageMap of attribute '" VOCAB "p'" },
    { "{'type': 'GeoProperty', 'value': 'urn:ngsi-ld:null'}",                      "GeoJSON value must be an object" },
    { "{'value': 1, 'observedAt': 'urn:ngsi-ld:null'}",                            P ": 'observedAt' is not a valid ISO 8601 DateTime: 'urn:ngsi-ld:null'" },
    { "{'value': 1, 'expiresAt': 'urn:ngsi-ld:null'}",                             P ": 'expiresAt' is not a valid ISO 8601 DateTime: 'urn:ngsi-ld:null'" },
    { "{'value': 1, 'sub': 'urn:ngsi-ld:null'}",                                     "'urn:ngsi-ld:null' is not allowed as the value of attribute '" VOCAB "sub'" }
  };

  for (unsigned int ix = 0; ix < sizeof(nV) / sizeof(nV[0]); ix++)
  {
    COR_CHECK_STR(CREATE(nV[ix].attr), nV[ix].detail);
    COR_CHECK_STR(check(LdOpReplaceEntity, "p", nV[ix].attr), nV[ix].detail);
    COR_CHECK_STR(UPDATE(nV[ix].attr), NULL);
    COR_CHECK_STR(MERGE(nV[ix].attr), NULL);
    COR_CHECK_STR(check(LdOpBatchMerge, "p", nV[ix].attr), NULL);
    COR_CHECK_STR(check(LdOpUpdateAttrs, "p", nV[ix].attr), NULL);
  }

  // One item of a list is nothing to delete
  COR_CHECK_STR(MERGE("{'type': 'ListProperty', 'valueList': [1, 'urn:ngsi-ld:null']}"), "'urn:ngsi-ld:null' is not allowed as a list element of attribute '" VOCAB "p'");
  COR_CHECK_STR(MERGE("{'observedAt': 'urn:ngsi-ld:null', 'expiresAt': 'urn:ngsi-ld:null'}"), NULL);
}


//
// § 8.2.3: inside the JSON object that is a Property's value, only a merge may use it
//
COR_TEST(ngsildNullInsideAValue)
{
  static const char* inV[] =
  {
    "{'value': {'street': 'Main Street', 'country': 'urn:ngsi-ld:null'}}",
    "{'value': {'address': {'country': 'urn:ngsi-ld:null'}}}",
    "{'value': {'addresses': [1, {'country': 'urn:ngsi-ld:null'}]}}"
  };

  for (unsigned int ix = 0; ix < sizeof(inV) / sizeof(inV[0]); ix++)
  {
    COR_CHECK_STR(CREATE(inV[ix]), "'urn:ngsi-ld:null' is not allowed inside the value of attribute '" VOCAB "p' (member '" VOCAB "country')");
    COR_CHECK_STR(UPDATE(inV[ix]), "'urn:ngsi-ld:null' is not allowed inside the value of attribute '" VOCAB "p' (member '" VOCAB "country')");
    COR_CHECK_STR(MERGE(inV[ix]), NULL);
  }
  COR_CHECK_STR(CREATE("{'value': {'text': 'no urn:ngsi-ld:null', 'n': [1, 'a']}}"), NULL);
  COR_CHECK_STR(CREATE("{'value': {'a': {'@type': '@json', '@value': {'b': 'urn:ngsi-ld:null'}}}}"), NULL);
}


//
// A merge carries what changes: no value is needed
//
COR_TEST(mergeFragments)
{
  COR_CHECK_STR(MERGE("{'type': 'Property', 'unitCode': 'CEL'}"), NULL);
  COR_CHECK_STR(MERGE("{'type': 'Property', 'unitCode': 5}"), P ": 'unitCode' must be a string");
  COR_CHECK_STR(UPDATE("{'type': 'Property', 'unitCode': 'CEL'}"), P " of type Property must have 'value'");
  COR_CHECK_STR(MERGE("{'unitCode': 'CEL', 'observedAt': '2026-01-02T03:04:05Z', 'datasetId': 'urn:d:1'}"), NULL);
  COR_CHECK_STR(MERGE("{'type': 'GeoProperty', 'value': {'coordinates': [1, 2]}}"), NULL);
  COR_CHECK_STR(CREATE("{'type': 'GeoProperty', 'value': {'coordinates': [1, 2]}}"), "GeoJSON must have a 'type' string field");
}


COR_TEST(subAttributes)
{
#define R "Relationship '" VOCAB "r': 'object' must be a URI string or an array of URI strings"
  COR_CHECK_STR(CREATE("{'value': 1, 'r': {'type': 'Relationship', 'object': 5}}"), R);
  COR_CHECK_STR(CREATE("{'value': 1, 'sub': {'value': 1, 'r': {'type': 'Relationship', 'object': 5}}}"), R);
  COR_CHECK_STR(MERGE("{'r': {'type': 'Relationship', 'object': 5}}"), R);
  COR_CHECK_STR(MERGE("{'type': 'Property', 'r': {'type': 'Relationship', 'object': 5}}"), R);

  // Several instances (NOTE 2 of § 5.2.6.4.3)
  COR_CHECK_STR(CREATE("{'value': 1, 'r': [{'object': 'urn:e:1'}, {'type': 'Relationship', 'object': 5, 'datasetId': 'urn:d:1'}]}"), R);
  COR_CHECK_STR(CREATE("{'value': 1, 'sub': [{'value': 1}, {'value': 2}]}"), "Attribute '" VOCAB "sub': more than one instance without a datasetId");
  COR_CHECK_STR(CREATE("{'value': 1, 'sub': [{'value': 1, 'datasetId': 'urn:d:1'}, {'value': 2, 'datasetId': 'urn:d:1'}]}"),
                "Attribute '" VOCAB "sub': duplicate datasetId 'urn:d:1'");
  COR_CHECK_STR(CREATE("{'value': 1, 'sub': []}"), "Multi-attribute '" VOCAB "sub' must not be an empty array");
}


COR_TEST(temporalProperties)
{
  testLibraries();
  ldTemporalProperty = true;

  COR_CHECK_STR(CREATE("{'type': 'TemporalProperty', 'dateTimeValue': '2026-01-02T03:04:05Z'}"), NULL);
  COR_CHECK_STR(CREATE("{'dateValue': '2026-01-02'}"), NULL);
  COR_CHECK_STR(CREATE("{'timeValue': '03:04:05'}"), NULL);
  COR_CHECK_STR(CREATE("{'dateValue': '2026-13-02'}"), "TemporalProperty '" VOCAB "p': 'dateValue' must be a Date (YYYY-MM-DD)");
  COR_CHECK_STR(CREATE("{'timeValue': 5}"), "TemporalProperty '" VOCAB "p': 'timeValue' must be a Time (hh:mm:ss[.f][Z|+-hh:mm])");
  COR_CHECK_STR(CREATE("{'dateTimeValue': 'urn:ngsi-ld:null'}"), "'urn:ngsi-ld:null' is not allowed as the value of attribute '" VOCAB "p'");
  COR_CHECK_STR(CREATE("{'type': 'TemporalProperty'}"), P " of type TemporalProperty must have 'dateTimeValue'");
}
