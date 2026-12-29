//
// FILE            ldTypesTest.c
//
// AUTHOR          Ken Zangelin
//
// Copyright 2026 Seamware
// SPDX-License-Identifier: Apache-2.0
//
// The names of the attribute types, operations (TS 104-175 § 9.2) and formats
//
#include "testNgsild.A.h"               // test*

#include "corNgsild/LdOp.h"             // LdOp*
#include "corNgsild/LdVocab.h"          // LD_VOCAB_*
#include "corNgsild/ldTypes.h"          // Own interface



COR_TEST(attributeTypes)
{
  static const struct { int type; const char* name; const char* key; } typeV[] =
  {
    { LdAttrProperty,         "Property",         LD_VOCAB_HAS_VALUE },
    { LdAttrRelationship,     "Relationship",     LD_VOCAB_HAS_OBJECT },
    { LdAttrGeoProperty,      "GeoProperty",      LD_VOCAB_HAS_VALUE },
    { LdAttrLanguageProperty, "LanguageProperty", LD_VOCAB_HAS_LANGUAGE_MAP },
    { LdAttrVocabProperty,    "VocabProperty",    LD_VOCAB_HAS_VOCAB },
    { LdAttrListProperty,     "ListProperty",     LD_VOCAB_HAS_VALUE_LIST },
    { LdAttrListRelationship, "ListRelationship", LD_VOCAB_HAS_OBJECT_LIST },
    { LdAttrJsonProperty,     "JsonProperty",     LD_VOCAB_HAS_JSON },
    { LdAttrTemporalProperty, "TemporalProperty", "dateTimeValue" }
  };

  ldTemporalProperty = true;
  for (unsigned int ix = 0; ix < sizeof(typeV) / sizeof(typeV[0]); ix++)
  {
    char iri[64];

    snprintf(iri, sizeof(iri), CORE "%s", typeV[ix].name);
    COR_CHECK_INT(ldAttrTypeFromString(typeV[ix].name), typeV[ix].type);
    COR_CHECK_INT(ldAttrTypeFromString(iri), typeV[ix].type);
    COR_CHECK_STR(ldAttrTypeToString((LdAttrType) typeV[ix].type), typeV[ix].name);
    COR_CHECK_STR(ldValueKeyForType((LdAttrType) typeV[ix].type), typeV[ix].key);
  }

  ldTemporalProperty = false;                                                    // the feature off: no such type
  COR_CHECK_INT(ldAttrTypeFromString("TemporalProperty"), LdAttrNone);
  COR_CHECK_INT(ldAttrTypeFromString(CORE "TemporalProperty"), LdAttrNone);

  COR_CHECK_INT(ldAttrTypeFromString(NULL), LdAttrNone);
  COR_CHECK_INT(ldAttrTypeFromString(""), LdAttrNone);
  COR_CHECK_INT(ldAttrTypeFromString("property"), LdAttrNone);
  COR_CHECK_STR(ldAttrTypeToString(LdAttrNone), "None");
  COR_CHECK_STR(ldAttrTypeToString((LdAttrType) 99), "Unknown");
  COR_CHECK_STR(ldValueKeyForType(LdAttrNone), NULL);
}


// -----------------------------------------------------------------------------
//
// The operations of the table "Operation names" of § 9.2 that an operation of the broker implements
//
COR_TEST(operationNames)
{
  static const struct { const char* name; uint64_t op; } opV[] =
  {
    { "createEntity",                  LdOpCreateEntity },
    { "updateEntity",                  LdOpUpdateEntity },
    { "appendAttrs",                   LdOpAppendAttrs },
    { "updateAttrs",                   LdOpUpdateAttrs },
    { "deleteAttrs",                   LdOpDeleteAttr },
    { "deleteEntity",                  LdOpDeleteEntity },
    { "mergeEntity",                   LdOpMergeEntity },
    { "replaceEntity",                 LdOpReplaceEntity },
    { "replaceAttrs",                  LdOpReplaceAttr },
    { "purgeEntity",                   LdOpPurgeEntity },
    { "createBatch",                   LdOpBatchCreate },
    { "upsertBatch",                   LdOpBatchUpsert },
    { "updateBatch",                   LdOpBatchUpdate },
    { "mergeBatch",                    LdOpBatchMerge },
    { "deleteBatch",                   LdOpBatchDelete },
    { "upsertTemporal",                LdOpUpsertTemporal },
    { "appendAttrsTemporal",           LdOpAppendAttrsTemporal },
    { "deleteAttrsTemporal",           LdOpDeleteAttrsTemporal },
    { "updateAttrInstanceTemporal",    LdOpUpdateAttrInstanceTemporal },
    { "deleteAttrInstanceTemporal",    LdOpDeleteAttrInstanceTemporal },
    { "deleteTemporal",                LdOpDeleteTemporal },
    { "retrieveEntity",                LdOpRetrieveEntity },
    { "queryEntity",                   LdOpQueryEntities },
    { "queryBatch",                    LdOpBatchQuery },
    { "retrieveEntityTypes",           LdOpRetrieveEntityTypes },
    { "retrieveEntityTypeDetails",     LdOpRetrieveEntityTypeDetails },
    { "retrieveEntityTypeInfo",        LdOpRetrieveEntityTypeInfo },
    { "retrieveAttrTypes",             LdOpRetrieveAttrTypes },
    { "retrieveAttrTypeDetails",       LdOpRetrieveAttrTypeDetails },
    { "retrieveAttrTypeInfo",          LdOpRetrieveAttrTypeInfo },
    { "retrieveTemporal",              LdOpRetrieveTemporal },
    { "queryTemporal",                 LdOpQueryTemporal },
    { "createSubscription",            LdOpCreateSubscription },
    { "updateSubscription",            LdOpUpdateSubscription },
    { "retrieveSubscription",          LdOpRetrieveSubscription },
    { "querySubscription",             LdOpQuerySubscription },
    { "deleteSubscription",            LdOpDeleteSubscription },
    { "createEntityMapQueryTemporal",  LdOpCreateEntityMapQueryTemporal },
    { "deleteAttr",                    LdOpDeleteAttr },                         // the singular: more than the table has
    { "replaceAttr",                   LdOpReplaceAttr },
    { "retrieveEntityTimepoint",       LdOpRetrieveEntityTimepoint },            // coraine's own
    { "queryEntityTimepoint",          LdOpQueryEntityTimepoint }
  };

  for (unsigned int ix = 0; ix < sizeof(opV) / sizeof(opV[0]); ix++)
    COR_CHECK_INT(ldOpFromName(opV[ix].name), opV[ix].op);

  COR_CHECK_INT(ldOpFromName(NULL), LdOpNone);
  COR_CHECK_INT(ldOpFromName(""), LdOpNone);
  COR_CHECK_INT(ldOpFromName("CreateEntity"), LdOpNone);
  COR_CHECK_INT(ldOpFromName("federationOps"), LdOpNone);
}


COR_TEST(operationGroups)
{
  uint64_t retrieve = LdOpRetrieveEntity | LdOpQueryEntities;
  uint64_t update   = LdOpUpdateEntity | LdOpUpdateAttrs | LdOpReplaceEntity | LdOpReplaceAttr;
  uint64_t types    = LdOpRetrieveEntityTypes | LdOpRetrieveEntityTypeDetails | LdOpRetrieveEntityTypeInfo |
                      LdOpRetrieveAttrTypes | LdOpRetrieveAttrTypeDetails | LdOpRetrieveAttrTypeInfo;
  uint64_t subs     = LdOpCreateSubscription | LdOpUpdateSubscription | LdOpRetrieveSubscription | LdOpQuerySubscription | LdOpDeleteSubscription;

  COR_CHECK_INT(ldOpGroupMaskFromName("retrieveOps"), retrieve);
  COR_CHECK_INT(ldOpGroupMaskFromName("updateOps"), update);
  COR_CHECK_INT(ldOpGroupMaskFromName("federationOps"), retrieve | LdOpBatchQuery | types | subs);
  COR_CHECK_INT(ldOpGroupMaskFromName("associationOps"), retrieve | LdOpBatchQuery | types | subs);
  COR_CHECK_INT(ldOpGroupMaskFromName("redirectionOps"), retrieve | update | types | LdOpCreateEntity | LdOpAppendAttrs | LdOpDeleteAttr |
                                                         LdOpDeleteEntity | LdOpMergeEntity | LdOpPurgeEntity);
  COR_CHECK_INT(ldOpGroupMaskFromName("createEntity"), 0);
  COR_CHECK_INT(ldOpGroupMaskFromName(NULL), 0);
}


COR_TEST(everyOperationHasANameOfItsOwn)
{
  const char* nameV[57];

  for (int bit = 0; bit < 57; bit++)
  {
    nameV[bit] = ldOpToString((LdOp) (1ULL << bit));
    COR_CHECK(strcmp(nameV[bit], "Unknown") != 0);
    for (int ix = 0; ix < bit; ix++)
      COR_CHECK(strcmp(nameV[bit], nameV[ix]) != 0);
  }
  COR_CHECK_STR(ldOpToString(LdOpNone), "None");
  COR_CHECK_STR(ldOpToString(LdOpCreateEntity), "CreateEntity");
  COR_CHECK_STR(ldOpToString(LdOpInvokeService), "InvokeService");
  COR_CHECK_STR(ldOpToString((LdOp) (1ULL << 63)), "Unknown");
}


COR_TEST(formats)
{
  COR_CHECK_INT(ldFormatFromString("normalized", false), LdFormatNormalized);
  COR_CHECK_INT(ldFormatFromString("concise", false), LdFormatConcise);
  COR_CHECK_INT(ldFormatFromString("simplified", false), LdFormatSimplified);
  COR_CHECK_INT(ldFormatFromString("keyValues", false), LdFormatSimplified);     // "or its synonym"
  COR_CHECK_INT(ldFormatFromString("temporalValues", true), LdFormatTemporalValues);
  COR_CHECK_INT(ldFormatFromString("aggregatedValues", true), LdFormatAggregatedValues);
  COR_CHECK_INT(ldFormatFromString("temporalValues", false), LdFormatNone);
  COR_CHECK_INT(ldFormatFromString("aggregatedValues", false), LdFormatNone);
  COR_CHECK_INT(ldFormatFromString("nonsense", true), LdFormatNone);
  COR_CHECK_INT(ldFormatFromString(NULL, true), LdFormatNone);
}


COR_TEST(formatNames)
{
  static const struct { int format; const char* name; bool v2; } formatV[] =
  {
    { LdFormatUnset,                  "Unset",                         false },
    { LdFormatNone,                   "None",                          false },
    { LdFormatNormalized,             "normalized",                    false },
    { LdFormatConcise,                "concise",                       false },
    { LdFormatSimplified,             "simplified",                    false },
    { LdFormatTemporalValues,         "temporalValues",                false },
    { LdFormatAggregatedValues,       "aggregatedValues",              false },
    { LdFormatV2Normalized,           "x-ngsiv2-normalized",           true },
    { LdFormatV2SimplifiedNormalized, "x-ngsiv2-simplifiedNormalized", true },
    { LdFormatV2KeyValues,            "x-ngsiv2-keyValues",            true },
    { LdFormatV2SimplifiedKeyValues,  "x-ngsiv2-simplifiedKeyValues",  true },
    { LdFormatV2Values,               "x-ngsiv2-values",               true }
  };

  for (unsigned int ix = 0; ix < sizeof(formatV) / sizeof(formatV[0]); ix++)
  {
    COR_CHECK_STR(ldFormatToString((LdFormat) formatV[ix].format), formatV[ix].name);
    COR_CHECK_INT(ldFormatIsV2((LdFormat) formatV[ix].format), formatV[ix].v2);
    if (formatV[ix].v2 == true)
      COR_CHECK_INT(ldNotificationFormatFromString(formatV[ix].name), formatV[ix].format);
  }
  COR_CHECK_STR(ldFormatToString((LdFormat) 99), "Unknown");
  COR_CHECK_INT(ldNotificationFormatFromString("concise"), LdFormatConcise);
  COR_CHECK_INT(ldNotificationFormatFromString("temporalValues"), LdFormatNone);
  COR_CHECK_INT(ldNotificationFormatFromString("x-ngsiv2-"), LdFormatNone);
  COR_CHECK_INT(ldNotificationFormatFromString("x-ngsiv2-nonsense"), LdFormatNone);
  COR_CHECK_INT(ldNotificationFormatFromString(NULL), LdFormatNone);
}
