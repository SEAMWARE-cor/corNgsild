//
// FILE            ldAttrTypeDetectTest.c
//
// AUTHOR          Ken Zangelin
//
// Copyright 2026 Seamware
// SPDX-License-Identifier: Apache-2.0
//
// The type of an Attribute, inferred: TS 104-175 § 5.3.2.3
//
#include "corNgsild/ldAttrTypeDetect.h" // ldAttrTypeDetect

#include "testNgsild.A.h"               // test*



COR_TEST(fromTheMembers)
{
  static const struct { const char* json; LdAttrType type; } aV[] =
  {
    { "{'value': 1}",                                   LdAttrProperty         },
    { "{'object': 'urn:e:1'}",                          LdAttrRelationship     },
    { "{'languageMap': {}}",                            LdAttrLanguageProperty },
    { "{'vocab': 'x'}",                                 LdAttrVocabProperty    },
    { "{'valueList': []}",                              LdAttrListProperty     },
    { "{'objectList': []}",                             LdAttrListRelationship },
    { "{'json': null}",                                 LdAttrJsonProperty     },
    { "{'observedAt': 'x', 'object': 'urn:e:1'}",       LdAttrRelationship     },
    { "{'value': 1, 'type': 'GeoProperty'}",            LdAttrGeoProperty      },
    { "{'type': 'Relationship', 'value': 1}",           LdAttrRelationship     },
    { "{'type': 'Place', 'value': 1}",                  LdAttrProperty         },
    { "{'type': 5, 'vocab': 1}",                        LdAttrVocabProperty    },
    { "{'dateValue': '2026-01-01'}",                    LdAttrNone             },      // TemporalProperty is off
    { "{'unitCode': 'CEL'}",                            LdAttrNone             },
    { "{}",                                             LdAttrNone             },
    { "[{'value': 1}]",                                 LdAttrNone             },
    { "5",                                              LdAttrNone             }
  };

  testRequest("/");
  ldTemporalProperty = false;
  for (unsigned int ix = 0; ix < sizeof(aV) / sizeof(aV[0]); ix++)
  {
    LdAttrType type = ldAttrTypeDetect(testTree(aV[ix].json));

    if (type != aV[ix].type)
      printf("  %s\n", aV[ix].json);
    COR_CHECK_INT(type, aV[ix].type);
  }
  COR_CHECK_INT(ldAttrTypeDetect(NULL), LdAttrNone);

  ldTemporalProperty = true;
  COR_CHECK_INT(ldAttrTypeDetect(testTree("{'dateTimeValue': 'x'}")), LdAttrTemporalProperty);
  COR_CHECK_INT(ldAttrTypeDetect(testTree("{'dateValue': 'x'}")),     LdAttrTemporalProperty);
  COR_CHECK_INT(ldAttrTypeDetect(testTree("{'timeValue': 'x'}")),     LdAttrTemporalProperty);
}


COR_TEST(fromTheNode)
{
  testRequest("/");
  CorNode* attrP = testTree("{'value': 1}");

  attrP->kind = LdAttrGeoProperty;
  COR_CHECK_INT(ldAttrTypeDetect(attrP), LdAttrGeoProperty);
  attrP->kind = LdAttrTemporalProperty;
  COR_CHECK_INT(ldAttrTypeDetect(attrP), LdAttrTemporalProperty);
  attrP->kind = LdAttrTemporalProperty + 1;
  COR_CHECK_INT(ldAttrTypeDetect(attrP), LdAttrProperty);
}
