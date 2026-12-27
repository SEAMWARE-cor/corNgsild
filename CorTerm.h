//
// FILE            CorTerm.h
//
// AUTHOR          Ken Zangelin
//
// Copyright 2026 Seamware
// SPDX-License-Identifier: Apache-2.0
//
#ifndef CORNGSILD_CORTERM_H_
#define CORNGSILD_CORTERM_H_



// -----------------------------------------------------------------------------
//
// CorTerm - the id of an NGSI-LD core term
//
// One entry per term of the core context (v1.9), in the core context's own order,
// then the terms of coraine's Bridge/Channel payloads. The id is what a CorNode
// carries in 'termId' and a CorLdItem in its own 'termId' (ldCoreTermIdsInit sets
// them at startup), so which core term a member is costs no string compare.
//
// ⚠ APPEND-ONLY. The ids are stored and sent on the binary wire - never reorder,
// never reuse, never remove; a term a later core context adds goes at the end.
// Every entry has its name in ldCoreTermNameV (ldCoreTermIds.c), at the same index.
//
// Naming: CorTerm + the term, first letter upper-cased, '-' dropped. Where a type
// and a member differ only in case (EntityMap / entityMap), the type gets 'Type'.
//
// 0 is "not a core term" - a user term, or a node no one classified.
//
typedef enum CorTerm
{
  CorTermNone,                             // 0 - not a core term

  // NGSI-LD core context v1.9
  CorTermNgsiLd,                           // ngsi-ld
  CorTermGeojson,                          // geojson
  CorTermId,                               // id
  CorTermType,                             // type
  CorTermAttribute,                        // Attribute
  CorTermAttributeListType,                // AttributeList
  CorTermContextSourceIdentity,            // ContextSourceIdentity
  CorTermContextSourceNotification,        // ContextSourceNotification
  CorTermContextSourceRegistration,        // ContextSourceRegistration
  CorTermDate,                             // Date
  CorTermDateTime,                         // DateTime
  CorTermEntityMapType,                    // EntityMap
  CorTermEntityType,                       // EntityType
  CorTermEntityTypeInfo,                   // EntityTypeInfo
  CorTermEntityTypeList,                   // EntityTypeList
  CorTermExecutionResultDetails,           // ExecutionResultDetails
  CorTermFeature,                          // Feature
  CorTermFeatureCollection,                // FeatureCollection
  CorTermGeoProperty,                  // GeoProperty
  CorTermGeometryCollection,               // GeometryCollection
  CorTermJsonProperty,                     // JsonProperty
  CorTermLanguageProperty,                 // LanguageProperty
  CorTermLineString,                       // LineString
  CorTermListProperty,                     // ListProperty
  CorTermListRelationship,                 // ListRelationship
  CorTermMultiLineString,                  // MultiLineString
  CorTermMultiPoint,                       // MultiPoint
  CorTermMultiPolygon,                     // MultiPolygon
  CorTermNotificationType,                 // Notification
  CorTermPoint,                            // Point
  CorTermPolygon,                          // Polygon
  CorTermProperty,                         // Property
  CorTermRelationship,                     // Relationship
  CorTermSnapshot,                         // Snapshot
  CorTermSnapshotNotification,             // SnapshotNotification
  CorTermSubscription,                     // Subscription
  CorTermTemporalProperty,                 // TemporalProperty
  CorTermTime,                             // Time
  CorTermVocabProperty,                    // VocabProperty
  CorTermAccept,                           // accept
  CorTermAggrParams,                       // aggrParams
  CorTermAggrMethods,                      // aggrMethods
  CorTermAggrPeriodDuration,               // aggrPeriodDuration
  CorTermAttributeCount,                   // attributeCount
  CorTermAttributeDetails,                 // attributeDetails
  CorTermAttributeList,                    // attributeList
  CorTermAttributeName,                    // attributeName
  CorTermAttributeNames,                   // attributeNames
  CorTermAttributeTypes,                   // attributeTypes
  CorTermAttributes,                       // attributes
  CorTermAttrs,                            // attrs
  CorTermAvg,                              // avg
  CorTermBbox,                             // bbox
  CorTermCacheDuration,                    // cacheDuration
  CorTermCollation,                        // collation
  CorTermContainedBy,                      // containedBy
  CorTermContextSourceAlias,               // contextSourceAlias
  CorTermContextSourceExtras,              // contextSourceExtras
  CorTermContextSourceInfo,                // contextSourceInfo
  CorTermContextSourceTimeAt,              // contextSourceTimeAt
  CorTermContextSourceUptime,              // contextSourceUptime
  CorTermCooldown,                         // cooldown
  CorTermCoordinates,                      // coordinates
  CorTermCreatedAt,                        // createdAt
  CorTermCsf,                              // csf
  CorTermData,                             // data
  CorTermDataset,                          // dataset
  CorTermDatasetId,                        // datasetId
  CorTermDeletedAt,                        // deletedAt
  CorTermDescription,                      // description
  CorTermDetail,                           // detail
  CorTermDistinctCount,                    // distinctCount
  CorTermEndAt,                            // endAt
  CorTermEndTimeAt,                        // endTimeAt
  CorTermEndpoint,                         // endpoint
  CorTermEntities,                         // entities
  CorTermEntity,                           // entity
  CorTermEntityCount,                      // entityCount
  CorTermEntityId,                         // entityId
  CorTermEntityList,                       // entityList
  CorTermEntityMap,                        // entityMap
  CorTermEntityMapLifetime,                // entityMapLifetime
  CorTermError,                            // error
  CorTermErrors,                           // errors
  CorTermExpandValues,                     // expandValues
  CorTermExpiresAt,                        // expiresAt
  CorTermFeatures,                         // features
  CorTermFormat,                           // format
  CorTermGeoQ,                             // geoQ
  CorTermGeometry,                         // geometry
  CorTermGeoproperty,                      // geoproperty
  CorTermGeorel,                           // georel
  CorTermIdPattern,                        // idPattern
  CorTermInformation,                      // information
  CorTermInstanceId,                       // instanceId
  CorTermIsActive,                         // isActive
  CorTermJoin,                             // join
  CorTermJoinLevel,                        // joinLevel
  CorTermJson,                             // json
  CorTermJsonKeys,                         // jsonKeys
  CorTermJsonldContext,                    // jsonldContext
  CorTermJsons,                            // jsons
  CorTermKey,                              // key
  CorTermLang,                             // lang
  CorTermLanguageMap,                      // languageMap
  CorTermLanguageMaps,                     // languageMaps
  CorTermLangString,                       // langString
  CorTermLastFailure,                      // lastFailure
  CorTermLastN,                            // lastN
  CorTermLastNotification,                 // lastNotification
  CorTermLastSuccess,                      // lastSuccess
  CorTermLastUsedAt,                       // lastUsedAt
  CorTermLinkedMaps,                       // linkedMaps
  CorTermLocalOnly,                        // localOnly
  CorTermLocation,                         // location
  CorTermManagement,                       // management
  CorTermManagementInterval,               // managementInterval
  CorTermMax,                              // max
  CorTermMin,                              // min
  CorTermMode,                             // mode
  CorTermModifiedAt,                       // modifiedAt
  CorTermNgsildproof,                      // ngsildproof
  CorTermNgsildConformance,                // ngsildConformance
  CorTermNotification,                     // notification
  CorTermNotificationTrigger,              // notificationTrigger
  CorTermNotifiedAt,                       // notifiedAt
  CorTermNotifierInfo,                     // notifierInfo
  CorTermNotUpdated,                       // notUpdated
  CorTermObject,                           // object
  CorTermObjectList,                       // objectList
  CorTermObjectLists,                      // objectLists
  CorTermObjects,                          // objects
  CorTermObjectType,                       // objectType
  CorTermObservationInterval,              // observationInterval
  CorTermObservationSpace,                 // observationSpace
  CorTermObservedAt,                       // observedAt
  CorTermOmit,                             // omit
  CorTermOperations,                       // operations
  CorTermOperationSpace,                   // operationSpace
  CorTermOrderBy,                          // orderBy
  CorTermOrdering,                         // ordering
  CorTermPick,                             // pick
  CorTermPreviousJson,                     // previousJson
  CorTermPreviousLanguageMap,              // previousLanguageMap
  CorTermPreviousObject,                   // previousObject
  CorTermPreviousObjectList,               // previousObjectList
  CorTermPreviousValue,                    // previousValue
  CorTermPreviousValueList,                // previousValueList
  CorTermPreviousVocab,                    // previousVocab
  CorTermProblemDetails,                   // problemDetails
  CorTermProperties,                       // properties
  CorTermPropertyNames,                    // propertyNames
  CorTermQ,                                // q
  CorTermReason,                           // reason
  CorTermReceiverInfo,                     // receiverInfo
  CorTermRefreshRate,                      // refreshRate
  CorTermRegistrationId,                   // registrationId
  CorTermRegistrationName,                 // registrationName
  CorTermRelationshipNames,                // relationshipNames
  CorTermResultStatus,                     // resultStatus
  CorTermScope,                            // scope
  CorTermScopeQ,                           // scopeQ
  CorTermShowChanges,                      // showChanges
  CorTermSnapshotId,                       // snapshotId
  CorTermSnapshotLifetime,                 // snapshotLifetime
  CorTermSnapshotPriority,                 // snapshotPriority
  CorTermSnapshotQueries,                  // snapshotQueries
  CorTermSnapshotQueriesDetails,           // snapshotQueriesDetails
  CorTermSnapshotStatus,                   // snapshotStatus
  CorTermSnapshotTemporalQueries,          // snapshotTemporalQueries
  CorTermSnapshotTemporalQueriesDetails,   // snapshotTemporalQueriesDetails
  CorTermSplitEntities,                    // splitEntities
  CorTermStartAt,                          // startAt
  CorTermStatus,                           // status
  CorTermStddev,                           // stddev
  CorTermSubscriptionId,                   // subscriptionId
  CorTermSubscriptionName,                 // subscriptionName
  CorTermSuccess,                          // success
  CorTermSum,                              // sum
  CorTermSumsq,                            // sumsq
  CorTermSysAttrs,                         // sysAttrs
  CorTermTemporalQ,                        // temporalQ
  CorTermTenant,                           // tenant
  CorTermThrottling,                       // throttling
  CorTermTimeAt,                           // timeAt
  CorTermTimeInterval,                     // timeInterval
  CorTermTimeout,                          // timeout
  CorTermTimeproperty,                     // timeproperty
  CorTermTimerel,                          // timerel
  CorTermTimesFailed,                      // timesFailed
  CorTermTimesSent,                        // timesSent
  CorTermTitle,                            // title
  CorTermTotalCount,                       // totalCount
  CorTermTriggerReason,                    // triggerReason
  CorTermTypeList,                         // typeList
  CorTermTypeName,                         // typeName
  CorTermTypeNames,                        // typeNames
  CorTermUnchanged,                        // unchanged
  CorTermUnitCode,                         // unitCode
  CorTermUpdated,                          // updated
  CorTermUri,                              // uri
  CorTermValue,                            // value
  CorTermValueList,                        // valueList
  CorTermValueLists,                       // valueLists
  CorTermValues,                           // values
  CorTermValueType,                        // valueType
  CorTermVocab,                            // vocab
  CorTermVocabs,                           // vocabs
  CorTermWatchedAttributes,                // watchedAttributes

  // coraine Bridge/Channel - PROVISIONAL: a proposal to ETSI, not (yet) in the core
  // context. The special case: corLdCoreTermsAdd makes them core terms at startup.
  CorTermContextBridge,                    // ContextBridge
  CorTermChannel,                          // Channel
  CorTermGoal,                             // Goal
  CorTermBridgeId,                         // bridgeId
  CorTermBridgeOptions,                    // bridgeOptions
  CorTermPlugin,                           // plugin
  CorTermChannelTarget,                    // channelTarget
  CorTermChannelKind,                      // channelKind
  CorTermChannelDirection,                 // channelDirection
  CorTermRetention,                        // retention
  CorTermCodec,                            // codec
  CorTermEntityAttribute,                  // entityAttribute
  CorTermStatusReason,                     // statusReason
  CorTermGoals,                            // goals
  CorTermGoalId,                           // goalId
  CorTermGoalRequest,                      // goalRequest
  CorTermGoalFeedback,                     // goalFeedback
  CorTermGoalResult,                       // goalResult

  // coraine NGSI-LD extensions - not in the core context either: corLdCoreTermsAdd makes them core
  // terms at startup (ldExtensionTermsAdd), so they stay short names in a Query body or a Subscription.
  CorTermLangProperties,                   // langProperties - spec-doubts #134

  // coraine Service Execution (GR CIM-055, to enter the API spec) - not in the core context yet:
  // corLdCoreTermsAdd makes them core terms at startup (coraine's seCoreTerms.c, COR_FEATURE_SERVICE_EXECUTION).
  CorTermServiceDescription,               // ServiceDescription
  CorTermServiceRegistration,              // ServiceRegistration
  CorTermServiceExecution,                 // ServiceExecution
  CorTermGroupedServiceExecution,          // GroupedServiceExecution
  CorTermCombinedServiceExecution,         // CombinedServiceExecution
  CorTermCombinedServiceTemplate,          // CombinedServiceTemplate
  CorTermAttributeSelectorType,            // AttributeSelector
  CorTermAttributeSelector,                // attributeSelector
  CorTermServiceName,                      // serviceName
  CorTermServiceInformation,               // serviceInformation
  CorTermServiceDescriptionInEntity,       // serviceDescriptionInEntity
  CorTermExecutionStatus,                  // executionStatus
  CorTermCombinationMethod,                // combinationMethod
  CorTermServiceExecutions,                // serviceExecutions
  CorTermServices,                         // services
  CorTermTemplateName,                     // templateName
  CorTermEntityTypeMember,                 // entityType
  CorTermInputSchema,                      // inputSchema
  CorTermOutputSchema,                     // outputSchema
  CorTermExecutionInput,                   // executionInput
  CorTermExecutionOutput,                  // executionOutput
  CorTermExecutionError,                   // executionError
  CorTermExecutionProgress,                // executionProgress
  CorTermExecutionStartedAt,               // executionStartedAt
  CorTermExecutionEndedAt,                 // executionEndedAt
  CorTermExecutionTimeout,                 // executionTimeout
  CorTermServiceTemplateId,                // serviceTemplateId

  // coraine's user-defined TemporalProperty (KZ 2026-12-09, agreed in ETSI TC DATA, to enter the API spec) -
  // not in the core context yet: corLdCoreTermsAdd makes them core terms at startup (ldTemporalTermsAdd,
  // coraine's COR_FEATURE_TEMPORAL_PROPERTY). Last: the ids are on corDB's disk.
  CorTermDateTimeValue,                    // dateTimeValue  - a TemporalProperty's DateTime value
  CorTermDateValue,                        // dateValue      - a TemporalProperty's Date value
  CorTermTimeValue,                        // timeValue      - a TemporalProperty's Time value
  CorTermDateTimeValues,                   // dateTimeValues - the temporal API's temporalValues form
  CorTermDateValues,                       // dateValues
  CorTermTimeValues,                       // timeValues
  CorTermPreviousDateTimeValue,            // previousDateTimeValue - showChanges
  CorTermPreviousDateValue,                // previousDateValue
  CorTermPreviousTimeValue,                // previousTimeValue

  // A Subscription's custom notification as NGSIv2 has it (notification.endpoint member, ldNotifyV2.h) - a core term
  // typed @json at startup (ldExtensionTermsAdd, COR_WITH_NGSIV2_FORMATS): its template is kept verbatim
  CorTermV2HttpCustom,                     // x-ngsiv2-httpCustom

  // An entities[] item's regular expression on the entity type, as NGSIv2 has it (ldEntityMatchTypePattern) - a core
  // term at startup (ldExtensionTermsAdd, COR_WITH_NGSIV2_FORMATS)
  CorTermV2TypePattern,                    // x-ngsiv2-typePattern

  // A Subscription's filter on its updates, as NGSIv2's alterationTypes entityChange has it (LdNotifyOn,
  // LdSubCache.h) - a core term at startup (ldExtensionTermsAdd, COR_WITH_NGSIV2_FORMATS)
  CorTermV2NotifyOn,                       // x-ngsiv2-notifyOn

  // A Subscription's notification: only the attributes the triggering update wrote, as NGSIv2's onlyChangedAttrs
  // (LdSubCache.h) - a core term at startup (ldExtensionTermsAdd, COR_WITH_NGSIV2_FORMATS)
  CorTermV2OnlyChangedAttrs,               // x-ngsiv2-onlyChangedAttrs

  // A Subscription's notification in an NGSIv2 format: the attributes of notification.attributes the entity has not
  // are shown, null, as NGSIv2's covered (LdSubCache.h) - a core term at startup (COR_WITH_NGSIV2_FORMATS)
  CorTermV2Covered,                        // x-ngsiv2-covered

  // A Subscription stopped by the broker after so many failed notifications in a row, as NGSIv2's maxFailsLimit
  // (LdSubCache.h, LdSubStatusStopped) - a core term at startup (COR_WITH_NGSIV2_FORMATS)
  CorTermV2MaxFailsLimit,                  // x-ngsiv2-maxFailsLimit

  // A Subscription that notifies once, then is paused (isActive false) until a PATCH sets isActive true, as NGSIv2's
  // status "oneshot" (LdSubCache.h) - a core term at startup (ldExtensionTermsAdd)
  CorTermOneshot,                          // oneshot

  // A Subscription's notification in an NGSIv2 format: the metadata shown, as NGSIv2's notification.metadata - the
  // builtin ones (dateCreated, dateModified, previousValue, actionType) by name only (LdSubCache.h) - a core term at
  // startup (ldExtensionTermsAdd, COR_WITH_NGSIV2_FORMATS)
  CorTermV2Metadata,                       // x-ngsiv2-metadata

  // A Subscription's custom notification over MQTT as NGSIv2 has it (an mqtt:// notification.endpoint's member,
  // ldNotifyV2.h): the topic and the payload templates - a core term typed @json at startup (ldExtensionTermsAdd,
  // COR_WITH_NGSIV2_FORMATS): kept verbatim
  CorTermV2MqttCustom,                     // x-ngsiv2-mqttCustom

  // The same over Kafka (a kafka:// notification.endpoint's member): the topic, the headers and the payload templates
  CorTermV2KafkaCustom,                    // x-ngsiv2-kafkaCustom

  // A Subscription's JEXL condition, as NGSIv2's subject.condition.jexlExpression: an entity notifies only if the
  // expression is true for it (ldSubV2JexlMatch, ldNotifyV2.h) - a core term at startup (ldExtensionTermsAdd,
  // COR_WITH_NGSIV2_FORMATS)
  CorTermV2JexlExpression,                 // x-ngsiv2-jexlExpression

  // coraine Bridge/Channel, PROVISIONAL as the ones above (CorTermChannelTarget ...): a Channel's channelInfo, the
  // transport's {"key", "value"} pairs - a core term typed @json at startup (coraine's bridgeCoreTerms.c), for a
  // Channel's body (POST/PATCH /ngsi-ld/ex/v1/channels)
  CorTermChannelInfo,                      // channelInfo

  // coraine DataChannel/AssetChannel CRUD (POST/PATCH /ngsi-ld/ex/v1/dataChannels, assetChannels), PROVISIONAL as
  // the ones above: the two types, and the members of their bodies - a mapping (recordEntities, assetEntities: @json,
  // the mapping's own vocabulary) and its options. Core terms made at startup by coraine's bridgeCoreTerms.c
  CorTermDataChannel,                      // DataChannel
  CorTermAssetChannel,                     // AssetChannel
  CorTermRecordEntities,                   // recordEntities
  CorTermIdEncoding,                       // idEncoding
  CorTermOtherColumns,                     // otherColumns
  CorTermAssetEntities,                    // assetEntities
  CorTermAttributeLayout,                  // attributeLayout

  CorTermLast                              // the number of ids - not a term
} CorTerm;

//
// Ids fit in 15 bits: the top bit of CorNode.termId stays free.
//
_Static_assert(CorTermLast <= 0x8000, "CorTerm ids must fit in 15 bits");

#endif  // CORNGSILD_CORTERM_H_
