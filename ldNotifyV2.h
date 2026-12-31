#ifndef CORNGSILD_LDNOTIFYV2_H_
#define CORNGSILD_LDNOTIFYV2_H_
//
// FILE            ldNotifyV2.h
//
// AUTHOR          Ken Zangelin
//
// Copyright 2026 Seamware
// SPDX-License-Identifier: Apache-2.0
//
// A subscription's notifications as NGSIv2 notifies - notification.format x-ngsiv2-normalized,
// x-ngsiv2-simplifiedNormalized, x-ngsiv2-keyValues, x-ngsiv2-simplifiedKeyValues or x-ngsiv2-values (NGSIv2's
// attrsFormat of the same name) - and NGSIv2's custom notifications (the notification.endpoint member
// x-ngsiv2-httpCustom or x-ngsiv2-mqttCustom, with one of those formats). The NGSIv2 API plugin renders them: it installs the hooks. With
// no hook, a subscription with one of these is refused (400), and one already stored (the plugin not loaded this
// run) notifies nothing: each notification is a failure, as one no receiver took.
//
// The entities come as the notification has them before an NGSI-LD format is applied (normalized, the names
// expanded); the hook returns the bodies to send - one for x-ngsiv2-normalized, -keyValues and -values
// (subscriptionId + data), one per entity for the two simplified formats (the entity alone) and for a custom
// notification - with the headers each one carries (NGSIv2's Fiware-Service, Fiware-ServicePath,
// Ngsiv2-AttrsFormat; a custom notification's own) and, for a custom one, its URL, method, Content-Type and
// timeout. None of NGSI-LD's headers (Link, NGSILD-Tenant, Ngsild-Attribute-Format) go with them.
//
// Built with COR_WITH_NGSIV2_FORMATS=1 (the default); 0 leaves the code out: the formats are unknown (400), and
// a hook installed is never called.
//
#include "corAlloc/CorAlloc.h"                           // CorAlloc
#include "corTree/CorNode.h"                             // CorNode

#include "corNgsild/LdSubCacheStruct.h"                  // LdSubCacheItem



// -----------------------------------------------------------------------------
//
// LdNotifyBody - one notification to send: its body, the headers it carries - and, for a custom notification
// (x-ngsiv2-httpCustom, x-ngsiv2-mqttCustom, x-ngsiv2-kafkaCustom), where and how
//
typedef struct LdNotifyBody
{
  CorNode*      treeP;          // the body, rendered as JSON - when text is NULL
  const char*   text;           // the body as it is (a custom notification's payload); NULL: treeP
  bool          noBody;         // no body at all (a custom notification's payload null)
  const char*   contentType;    // NULL: application/json
  const char*   url;            // NULL: the endpoint's uri
  const char*   method;         // NULL: POST
  int           timeoutMs;      // 0: the endpoint's timeout
  const char**  headerNameV;
  const char**  headerValueV;
  int           headerN;
  const char*   key;            // Kafka: the message's key; NULL: the endpoint's Kafka-Key, or none
} LdNotifyBody;



// -----------------------------------------------------------------------------
//
// LdNotifyV2Hook - the notification's bodies, for a subscription with an NGSIv2 format; returns how many
//
// itemP    - the subscription (its format, subId, notifAttrsV)
// dataP    - the array of entities (normalized, expanded names); the hook may take them apart
// tenant   - the subscription's tenant (NULL or empty: the default one)
// bodyVP   - out: the array of bodies, allocated with allocP
//
typedef int (*LdNotifyV2Hook)(LdSubCacheItem* itemP, CorNode* dataP, const char* tenant, LdNotifyBody** bodyVP, CorAlloc* allocP);



// -----------------------------------------------------------------------------
//
// ldNotifyV2Hook - installed by the NGSIv2 API plugin (NULL: no NGSIv2 formats)
//
extern LdNotifyV2Hook ldNotifyV2Hook;




// -----------------------------------------------------------------------------
//
// LdNotifyV2CustomCheck - an endpoint's x-ngsiv2-httpCustom or x-ngsiv2-mqttCustom (its name tells), as sent: NULL when it is right, else what is wrong
//
// A custom notification (NGSIv2's httpCustom: url, headers, qs, method, payload, json, ngsi, timeout) is a template
// the NGSIv2 API plugin fills in for each entity notified; the plugin checks it too. The member is a core term typed
// @json: kept verbatim, its names never expanded. It needs one of NGSIv2's formats.
//
typedef const char* (*LdNotifyV2CustomCheck)(CorNode* httpCustomP);



// -----------------------------------------------------------------------------
//
// ldNotifyV2CustomCheck - installed by the NGSIv2 API plugin, with ldNotifyV2Hook
//
extern LdNotifyV2CustomCheck ldNotifyV2CustomCheck;



// -----------------------------------------------------------------------------
//
// LdSubV2JexlMatch - a subscription's x-ngsiv2-jexlExpression (itemP->v2JexlExpression), NGSIv2's
// subject.condition.jexlExpression: true when it is true for the entity - the entity as stored, after the change -
// in the notification's tenant. Asked where q is, after it: an entity it is not true for is not notified.
//
typedef bool (*LdSubV2JexlMatch)(LdSubCacheItem* itemP, CorNode* entityP, const char* tenant);



// -----------------------------------------------------------------------------
//
// ldSubV2JexlMatch - installed by the NGSIv2 API plugin (NULL: a subscription with x-ngsiv2-jexlExpression is refused,
// 400, and one already stored notifies nothing)
//
extern LdSubV2JexlMatch ldSubV2JexlMatch;

#endif  // CORNGSILD_LDNOTIFYV2_H_
