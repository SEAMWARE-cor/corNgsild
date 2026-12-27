#ifndef CORNGSILD_LDNOTIFYTRANSPORT_H_
#define CORNGSILD_LDNOTIFYTRANSPORT_H_

//
// FILE            ldNotifyTransport.h
//
// AUTHOR          Ken Zangelin
//
// Copyright 2026 Seamware
// SPDX-License-Identifier: Apache-2.0
//
// Notification delivery to anything that is not HTTP - mqtt://, mqtts://, and whatever comes next.
//
// This library carries no transport but HTTP. A Subscription whose notification.endpoint.uri has
// another scheme is delivered through a hook the APPLICATION sets - in coraine, the bridge plugin
// that claims the scheme (mqtt.so for mqtt/mqtts). What stays here is what NGSI-LD itself says:
// the message, which for a non-HTTP binding is the TS 104 243 envelope
//
//   { "metadata": { "Content-Type": ..., "Link": ..., ...receiverInfo }, "body": <the Notification> }
//
// and the transport settings, notifierInfo (MQTT-QoS, MQTT-Version), passed on as they are.
//
#include <stdbool.h>                                     // bool

#include "corTree/CorNode.h"                             // CorNode



// -----------------------------------------------------------------------------
//
// LdNotifyTransportHas - does a loaded transport deliver to this URI's scheme?
//
typedef bool (*LdNotifyTransportHas)(const char* uri);



// -----------------------------------------------------------------------------
//
// LdNotifyTransportSend - deliver one message; true when it was handed over (or acknowledged)
//
// notifierInfoJson - notification.endpoint.notifierInfo as JSON text, or NULL
//
typedef bool (*LdNotifyTransportSend)(const char* uri, const char* payload, const char* notifierInfoJson);



// -----------------------------------------------------------------------------
//
// ldNotifyTransportSet - install the application's hooks (once, at startup)
//
// With none installed, no non-HTTP scheme is supported: such a Subscription is refused.
//
extern void ldNotifyTransportSet(LdNotifyTransportHas hasFn, LdNotifyTransportSend sendFn);



// -----------------------------------------------------------------------------
//
// LdNotifyMessage - one message of a transport whose messages have headers and a key (Kafka)
//
// What the envelope has as "metadata" is in headersJson, and body is the Notification alone
//
typedef struct LdNotifyMessage
{
  const char*  uri;
  const char*  body;
  const char*  key;                // NULL: none
  const char*  headersJson;        // an object of strings, as JSON text
  const char*  notifierInfoJson;   // as LdNotifyTransportSend's
} LdNotifyMessage;

typedef bool (*LdNotifyMessageSend)(const LdNotifyMessage* messageP);



// -----------------------------------------------------------------------------
//
// ldNotifyMessageSet - install the application's hooks for such transports (once, at startup)
//
// hasFn - is this URI's scheme one of them? Its messages then go to sendFn, not to ldNotifyTransportSet's
//
extern void ldNotifyMessageSet(LdNotifyTransportHas hasFn, LdNotifyMessageSend sendFn);



// -----------------------------------------------------------------------------
//
// ldNotifyIsHttp - "http://" or "https://"
//
extern bool ldNotifyIsHttp(const char* uri);



// -----------------------------------------------------------------------------
//
// ldNotifyTransportHas - a non-HTTP URI some loaded transport delivers to
//
extern bool ldNotifyTransportHas(const char* uri);



// -----------------------------------------------------------------------------
//
// ldNotifyTransportSend - wrap a rendered Notification in the binding envelope and deliver it
//
// notifBodyJson - the rendered Notification, put under "body"
// contentType   - the notification's media type, under metadata "Content-Type"
// linkHeader    - the Link to the @context (NULL allowed), under metadata "Link"
// receiverInfo  - CorArray of {key, value}, each copied into "metadata"
// notifierInfo  - CorArray of {key, value}, handed to the transport as JSON text
//
// To a transport with message headers (ldNotifyMessageSet) the Notification goes alone: the metadata, and NGSILD-Tenant
// when the tenant is not the default (corNgsild.tenantName), are the message's headers; its key is notifierInfo's
// Kafka-Key, or the id of the entity when the Notification has one entity.
//
// Returns true on success; failures are counted by the caller, as for HTTP.
//
extern bool ldNotifyTransportSend(const char* uri,
                                  const char* notifBodyJson,
                                  const char* contentType,
                                  const char* linkHeader,
                                  CorNode*    receiverInfo,
                                  CorNode*    notifierInfo);



// -----------------------------------------------------------------------------
//
// ldNotifyTransportSendBare - deliver a rendered notification as it is, no binding envelope: an NGSIv2 notification
// (an x-ngsiv2-* format) - NGSIv2 publishes the body alone, and its receivers read it so
//
// body          - the notification as its receiver reads it
// notifierInfo  - CorArray of {key, value}, handed to the transport as JSON text
// headers       - CorObject of strings, the message's headers on a transport that has them; NULL: none
// key           - the message's key on such a transport; NULL: notifierInfo's Kafka-Key, or none
//
extern bool ldNotifyTransportSendBare(const char* uri, const char* body, CorNode* notifierInfo, CorNode* headers, const char* key);

#endif  // CORNGSILD_LDNOTIFYTRANSPORT_H_
