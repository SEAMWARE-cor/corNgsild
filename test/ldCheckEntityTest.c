//
// FILE            ldCheckEntityTest.c
//
// AUTHOR          Ken Zangelin
//
// Copyright 2026 Seamware
// SPDX-License-Identifier: Apache-2.0
//
// Entities: TS 104-175 § 5.2.6.4.1, § 5.2.7 (scope), § 5.4 (fragments), § 8.2.3
//
#include "corTree/corTreeLookup.h"      // corTreeLookup

#include "corNgsild/LdNormalizeInput.h" // ldNormalizeInput
#include "corNgsild/ldCheckEntity.h"    // ldCheckEntity

#include "testNgsild.A.h"               // test*



static CorNode* entityP;                // the entity of the last check, as the check left it


// -----------------------------------------------------------------------------
//
// checkIn - an entity as a client sends it, with the entity of the URL and what the database has
//
static const char* checkIn(LdOp op, const char* json, const char* urlId, const char* dbJson)
{
  static char detail[sizeof(corRest.out.problemDetail)];

  testRequest("/");
  corRest.in.wildcard[0] = (char*) urlId;

  CorNode* dbP = (dbJson != NULL) ? testTree(dbJson) : NULL;

  entityP = testExpanded(json);
  testAccepted();
  ldNormalizeInput(entityP, &corRest.kalloc, op == LdOpMergeEntity, false);

  if (ldCheckEntity(entityP, op, dbP, &corRest.kalloc) == true)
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

#define CREATE(json)  checkIn(LdOpCreateEntity, json, NULL, NULL)
#define MERGE(json)   checkIn(LdOpMergeEntity,  json, "urn:e:1", NULL)
#define E             "{'id': 'urn:e:1', 'type': 'Room'"


COR_TEST(accepted)
{
  COR_CHECK_STR(CREATE(E "}"), NULL);
  COR_CHECK_STR(CREATE("{'type': ['Room', 'https://a.b/Hall'], 'id': 'urn:e:1', 'scope': ['/a/b', '/c'], 'expiresAt': '2036-01-01T00:00:00Z', 'p': 1}"), NULL);
  COR_CHECK_STR(CREATE(E ", 'p': [{'value': 1}, {'value': 2, 'datasetId': 'urn:d:1'}, {'value': 3, 'datasetId': 'urn:d:2'}]}"), NULL);
  COR_CHECK_STR(MERGE("{'p': 1}"), NULL);
  COR_CHECK_STR(MERGE("{'id': 'urn:e:1', 'p': 'urn:ngsi-ld:null', 'scope': 'urn:ngsi-ld:null', 'expiresAt': 'urn:ngsi-ld:null'}"), NULL);
  COR_CHECK_STR(checkIn(LdOpAppendAttrs, "{'type': 'Hall', 'p': 1}", "urn:e:1", NULL), NULL);
  COR_CHECK_STR(checkIn(LdOpMergeEntity, "{'p': 1}", NULL, NULL), NULL);
}


COR_TEST(keywordsAndTimestamps)
{
  testRequest("/");
  entityP = testTree("{'@id': 'urn:e:1', '@type': 'Room', 'createdAt': 'x', 'modifiedAt': 5}");
  COR_CHECK_INT(ldCheckEntity(entityP, LdOpCreateEntity, NULL, NULL), true);
  testAccepted();
  COR_CHECK_STR(corTreeLookup(entityP, "id")->value.s,   "urn:e:1");
  COR_CHECK_STR(corTreeLookup(entityP, "type")->value.s, "Room");
  COR_CHECK(corTreeLookup(entityP, "createdAt")  == NULL);
  COR_CHECK(corTreeLookup(entityP, "modifiedAt") == NULL);

  static const char* twiceV[] = { "{'id': 'urn:e:1', '@id': 'urn:e:1', 'type': 'T'}", "{'@id': 'urn:e:1', 'id': 'urn:e:1', 'type': 'T'}" };
  static const char* typeV[]  = { "{'type': 'T', '@type': 'T', 'id': 'urn:e:1'}",     "{'@type': 'T', 'type': 'T', 'id': 'urn:e:1'}" };
  for (int ix = 0; ix < 2; ix++)
  {
    COR_CHECK_INT(ldCheckEntity(testTree(twiceV[ix]), LdOpCreateEntity, NULL, NULL), false);
    testBad("Duplicate 'id' / '@id' in entity");
    COR_CHECK_INT(ldCheckEntity(testTree(typeV[ix]), LdOpCreateEntity, NULL, NULL), false);
    testBad("Duplicate 'type' / '@type' in entity");
  }

  // A container with an "@value" keeps its "@id" and "@type" through the parse (ldParse.h)
  COR_CHECK_STR(CREATE("{'@id': 'urn:e:1', '@type': 'Room', '@value': 1}"), "the JSON-LD keyword '@value' cannot be the name of an Attribute");
  COR_CHECK_STR(CREATE(E ", '@graph': [{'value': 1}]}"), "the JSON-LD keyword '@graph' cannot be the name of an Attribute");
  COR_CHECK_STR(MERGE("{'@language': 'en'}"), "the JSON-LD keyword '@language' cannot be the name of an Attribute");
  COR_CHECK_STR(CREATE(E ", 'p': {'value': 1, '@value': 1}}"), "Attribute '" VOCAB "p': the JSON-LD keyword '@value' cannot be the name of a sub-attribute");

  static const char* noV[] = { "[]", "5" };
  for (int ix = 0; ix < 2; ix++)
  {
    COR_CHECK_INT(ldCheckEntity(testTree(noV[ix]), LdOpCreateEntity, NULL, NULL), false);
    testRejected(400, LD_ERROR_INVALID_REQUEST, "Entity payload must be a JSON object");
  }
}


COR_TEST(idAndType)
{
  static const LdOp createV[] = { LdOpCreateEntity, LdOpBatchCreate, LdOpBatchUpsert, LdOpReplaceEntity };

  for (int ix = 0; ix < 4; ix++)
  {
    COR_CHECK(strstr(checkIn(createV[ix], "{'type': 'Room'}", NULL, NULL), "Entity 'id' is mandatory for ")   != NULL);
    COR_CHECK(strstr(checkIn(createV[ix], "{'id': 'urn:e:1'}", NULL, NULL), "Entity 'type' is mandatory for ") != NULL);
  }

  COR_CHECK_STR(CREATE("{'id': 5, 'type': 'Room'}"), "Entity 'id' must be a string");
  COR_CHECK(CREATE("{'id': 'no uri', 'type': 'Room'}") != NULL);
  COR_CHECK(CREATE("{'id': '', 'type': 'Room'}") != NULL);
  COR_CHECK_STR(CREATE("{'id': 'urn:e:1', 'type': 5}"), "Entity 'type' must be a string or array of strings");
  COR_CHECK_STR(CREATE("{'id': 'urn:e:1', 'type': []}"), "Entity 'type' array must not be empty");
  COR_CHECK_STR(CREATE("{'id': 'urn:e:1', 'type': ['T', 5]}"), "Entity 'type' array elements must be strings");
  COR_CHECK_STR(CREATE("{'id': 'urn:e:1', 'type': ['T', 'type']}"), "Entity 'type' must not be a JSON-LD keyword ('@type')");
  COR_CHECK_STR(CREATE("{'id': 'urn:e:1', 'type': 'type'}"), "Entity 'type' must not be a JSON-LD keyword ('@type')");
  COR_CHECK_STR(MERGE("{'type': 'urn:ngsi-ld:null'}"), "Entity 'type' is mandatory and cannot be deleted with the NGSI-LD Null");
  COR_CHECK_STR(MERGE("{'type': ['T', 'urn:ngsi-ld:null']}"), "the NGSI-LD Null is not an Entity type");

  // Not expanded yet (a caller without a @context)
  testRequest("/");
  COR_CHECK_INT(ldCheckEntity(testTree("{'id': 'urn:e:1', 'type': ''}"), LdOpCreateEntity, NULL, NULL), false);
  testBad("Entity 'type' must not be an empty string");
  COR_CHECK_INT(ldCheckEntity(testTree("{'id': 'urn:e:1', 'type': ['T', '']}"), LdOpCreateEntity, NULL, NULL), false);
  testBad("Entity 'type' array elements must not be empty strings");
}


COR_TEST(theIdOfTheUrl)
{
  static const LdOp opV[] = { LdOpUpdateEntity, LdOpAppendAttrs, LdOpMergeEntity };

  for (int ix = 0; ix < 3; ix++)
  {
    COR_CHECK_STR(checkIn(opV[ix], "{'id': 'urn:e:1', 'p': 1}", "urn:e:1", NULL), NULL);
    COR_CHECK_STR(checkIn(opV[ix], "{'id': 'urn:e:2', 'p': 1}", "urn:e:1", NULL), "Entity 'id' in body ('urn:e:2') does not match URL ('urn:e:1')");
  }
}


COR_TEST(nulls)
{
  COR_CHECK_STR(MERGE("{'scope': null}"), "JSON null is not allowed in NGSI-LD (field: 'scope')");
  COR_CHECK(strstr(CREATE(E ", 'p': null}"), "JSON null is not allowed in NGSI-LD") != NULL);
  COR_CHECK_STR(CREATE(E ", 'p': 'urn:ngsi-ld:null'}"), "'urn:ngsi-ld:null' is not allowed as a first-level value in Create Entity (field: '" VOCAB "p')");
  COR_CHECK_STR(CREATE(E ", 'expiresAt': 'urn:ngsi-ld:null'}"), "'urn:ngsi-ld:null' is not allowed as a first-level value in Create Entity (field: 'expiresAt')");
}


COR_TEST(scopes)
{
  COR_CHECK_STR(CREATE(E ", 'scope': 5}"),            "Entity 'scope' must be a string or array of strings");
  COR_CHECK_STR(CREATE(E ", 'scope': ''}"),           "Entity 'scope' must not be an empty string");
  COR_CHECK_STR(CREATE(E ", 'scope': []}"),           "Entity 'scope' array must not be empty");
  COR_CHECK_STR(CREATE(E ", 'scope': ['/a', 5]}"),    "Entity 'scope' array elements must be strings");
  COR_CHECK_STR(CREATE(E ", 'scope': ['/a', '']}"),   "Entity 'scope' array elements must not be empty strings");
  COR_CHECK(CREATE(E ", 'scope': '/a//b'}")        != NULL);
  COR_CHECK(CREATE(E ", 'scope': ['/a', '/b/#']}") != NULL);
  COR_CHECK(strstr(MERGE("{'scope': ['/a', 'urn:ngsi-ld:null']}"), "the NGSI-LD Null is not a Scope") != NULL);
}


COR_TEST(expiresAt)
{
  COR_CHECK_STR(CREATE(E ", 'expiresAt': 5}"),          "Entity 'expiresAt' must be a DateTime string");
  COR_CHECK_STR(CREATE(E ", 'expiresAt': 'tomorrow'}"), "Entity 'expiresAt' is not a valid DateTime ('tomorrow')");
}


COR_TEST(instances)
{
  COR_CHECK_STR(CREATE(E ", 'p': []}"), "Multi-attribute '" VOCAB "p' must not be an empty array");
  COR_CHECK_STR(MERGE("{'p': []}"),     "Multi-attribute '" VOCAB "p' must not be an empty array");
  COR_CHECK_STR(CREATE(E ", 'p': [{'value': 1}, {'value': 2}]}"), "Attribute '" VOCAB "p': more than one instance without a datasetId");
  COR_CHECK_STR(CREATE(E ", 'p': [{'value': 1, 'datasetId': 'urn:d:1'}, {'value': 2}, {'value': 2, 'datasetId': 'urn:d:1'}]}"),
                "Attribute '" VOCAB "p': duplicate datasetId 'urn:d:1'");
  COR_CHECK_STR(CREATE(E ", 'p': [{'value': 1}, {'value': 2, 'datasetId': 5}]}"), "Attribute '" VOCAB "p': 'datasetId' must be a URI string");
  COR_CHECK_STR(CREATE(E ", 'p': {'type': 'Relationship', 'object': 5}}"),
                "Relationship '" VOCAB "p': 'object' must be a URI string or an array of URI strings");

  // A simplified merge: the array is the value of what the entity already has
  testRequest("/");
  COR_CHECK_INT(ldCheckEntity(testTree("{'p': [1, 2]}"), LdOpMergeEntity, NULL, NULL), true);
  testAccepted();
  COR_CHECK_INT(ldCheckEntity(testTree("{'p': [1, 2]}"), LdOpAppendAttrs, NULL, NULL), false);
  testBad("Multi-attribute 'p': each instance must be a JSON object");
}


COR_TEST(typeInTheDatabase)
{
  static const char* dbEntity = "{'id': 'urn:e:1', '" VOCAB "p': {'type': 'Property', 'value': 1}}";

  COR_CHECK_STR(checkIn(LdOpUpdateEntity, "{'p': 2, 'r': {'object': 'urn:e:2'}}", "urn:e:1", dbEntity), NULL);
  COR_CHECK_STR(checkIn(LdOpUpdateEntity, "{'p': {'object': 'urn:e:2'}}", "urn:e:1", dbEntity),
                "Cannot change attribute '" VOCAB "p' type from Property to Relationship");
  COR_CHECK_STR(checkIn(LdOpUpdateEntity, "{'p': [{'object': 'urn:e:2'}]}", "urn:e:1", dbEntity),
                "Cannot change attribute '" VOCAB "p' type from Property to Relationship");
}
