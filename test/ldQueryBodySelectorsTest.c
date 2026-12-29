//
// FILE            ldQueryBodySelectorsTest.c
//
// AUTHOR          Ken Zangelin
//
// Copyright 2026 Seamware
// SPDX-License-Identifier: Apache-2.0
//
// The entities of a Query body that ldQueryBodyCheck has not seen (POST /entityMaps)
//
#include "testNgsild.A.h"               // test*

#include "corNgsild/ldQueryBody.h"      // Own interface



COR_TEST(entitiesNobodyChecked)
{
  static const char* badV[] =
  {
    "['x']", "[5]", "[[]]", "[{'id': 5}]", "[{'id': {'a': 1}}]", "[{'id': 1.5}]", "[{'id': true}]", "[{'id': [5]}]", "[{'id': ['urn:a:1', 5]}]", "[{'id': []}]"
  };

  for (unsigned int ix = 0; ix < sizeof(badV) / sizeof(badV[0]); ix++)
  {
    for (int more = 0; more < 2; more++)
    {
      char json[256];

      testRequest("/ngsi-ld/v1/entityMaps");
      snprintf(json, sizeof(json), "{'type': 'Query', 'entities': %.*s%s]}", (int) strlen(badV[ix]) - 1, badV[ix], (more == 1) ? ", {'idPattern': 'a'}" : "");
      COR_CHECK_INT(ldQueryBodyToParams(testTree(json)), false);
      if (testRejectedAt(400, LD_ERROR_BAD_REQUEST_DATA, "ntit", __FILE__, __LINE__) == false)
        printf("  %s\n", json);
      ldEntitySelectorsRequestRelease();
    }
  }

  testRequest("/ngsi-ld/v1/entityMaps");
  COR_CHECK_INT(ldQueryBodyToParams(testTree("{'type': 'Query', 'entities': [{'id': 'urn:a:1'}, {'id': ['urn:a:2']}, {'idPattern': 'a'}]}")), true);
  COR_CHECK_INT(corNgsild.selectorCount, 3);
  testAccepted();
  ldEntitySelectorsRequestRelease();
}
