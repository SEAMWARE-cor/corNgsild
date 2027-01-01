//
// FILE            ldCheckSubscription.c
//
// AUTHOR          Ken Zangelin
//
// Copyright 2026 Seamware
// SPDX-License-Identifier: Apache-2.0
//
//
#include <stdbool.h>                                     // bool
#include <stdlib.h>                                      // free, calloc
#include <string.h>                                      // strcmp, strrchr
#include <time.h>                                        // time
#include <regex.h>                                       // regcomp, regfree, REG_EXTENDED

#include "corBase/corMemory.h"                         // corCalloc
#include "corBase/corLibLog.h"                         // COR_LIB_*
#include "corBase/corUriHasUserinfo.h"                  // corUriHasUserinfo
#include "corAlloc/CorAlloc.h"                         // CorAlloc
#include "corAlloc/corAlloc.h"                         // corAlloc
#include "corAlloc/corAllocStrdup.h"                   // corAllocStrdup
#include "corTree/CorNode.h"                            // CorNode
#include "corTree/corTreeLookup.h"                     // corTreeLookup
#include "corTree/corTreeBuilder.h"                    // corTreeChildRemove
#include "corJson/corJsonParse.h"                      // corJsonParse
#include "corJson/corJsonCreate.h"                     // corJsonCreate
#include "corJson/corJsonRender.h"                     // corJsonFastRender
#include "corJson/corJsonRenderSize.h"                 // corJsonFastRenderSize

#include "corNgsild/ldCheckDateTime.h"                // ldCheckDateTime
#include "corNgsild/ldRegexValid.h"                   // ldRegexValid
#include "corNgsild/LdOp.h"                               // LdOp
#include "corNgsild/CorNgsild.h"                          // corNgsild
#include "corJsonld/corLdExpand.h"                         // corLdExpand
#include "corNgsild/LdTypeExpr.h"                         // ldTypeExprParse, ldTypeExprFree
#include "corNgsild/LdCheck.h"                            // OBJECT_CHECK, STRING_CHECK, ...
#include "corNgsild/ldCheckUri.h"                         // ldCheckUri
#include "corNgsild/LdVocab.h"                            // LD_VOCAB_*
#include "corNgsild/LdGeoRel.h"                            // ldGeoRelParse
#include "corNgsild/LdScopeExpr.h"                         // ldScopeExprParse
#include "corNgsild/ldSubscriptionNotify.h"               // ldTriggerFromString
#include "corNgsild/LdNotifyOn.h"                         // ldNotifyOnFromString
#include "corNgsild/ldQParse.h"                           // ldQParse
#include "corNgsild/ldQExpandValues.h"                   // ldQExpandValues, ldAttrListExpand
#include "corNgsild/ldNameList.h"                        // ldNameListCheck
#include "corNgsild/ldCheckGeo.h"                          // ldCheckGeoQuery
#include "corNgsild/ldTypes.h"                            // ldOpToString
#include "corNgsild/ldError.h"                            // ldError
#include "corRest/CorRestIn.h"                      // corAcceptParse, CorMimeType
#include "corRest/corRest.h"                        // corRest
#include "corNgsild/ldCheckSubscription.h"                // Own interface
#include "corNgsild/ldConformanceDowngrade.h"             // ldConformanceParse
#include "corNgsild/ldTraceLevels.h"                      // LdTCheckSub
#include "corNgsild/ldTermId.h"                           // ldTermId, CorTerm*
#include "corNgsild/ldNotifyTransport.h"                // ldNotifyIsHttp, ldNotifyTransportHas
#include "corNgsild/ldNotifyStream.h"                   // ldNotifyIsEventStream, ldNotifyStreamOn
#include "corNgsild/ldNotifyV2.h"                       // ldNotifyV2Hook
#include "corNgsild/ldHeaderIsTransport.h"               // ldHeaderIsTransport



// -----------------------------------------------------------------------------
//
// checkNotifierInfo - validate notification.endpoint.notifierInfo (§ 5.2.6.6.1 / TS 104-243 § 5.2 Table 5.2-1)
//
// Each item must be {key:string, value:string}. MQTT-QoS must be 0/1/2;
// MQTT-Version must be mqtt3.1.1 or mqtt5.0; MQTT-Retain (an extension) true or false.
// Kafka (an extension): Kafka-User, Kafka-Password and Kafka-SASL-Mechanism go together, and with a
// Kafka-Security-Protocol that authenticates; Kafka-Key is any string.
//
static bool checkNotifierInfo(CorNode* niP)
{
  bool kafkaUser      = false;
  bool kafkaPassword  = false;
  bool kafkaMechanism = false;
  bool kafkaSasl      = false;     // a Kafka-Security-Protocol with authentication ...
  bool kafkaNoSasl    = false;     // ... and one without

  ARRAY_CHECK(niP, "Invalid Subscription", "'notification.endpoint.notifierInfo' must be an array");

  for (CorNode* kvP = niP->value.head; kvP != NULL; kvP = kvP->next)
  {
    if (kvP->type != CorObject)
    {
      ldError(400, LD_ERROR_BAD_REQUEST_DATA, "Invalid Subscription",
              "'notification.endpoint.notifierInfo' items must be objects");
      return false;
    }

    CorNode* kP = corTreeLookup(kvP, "key");
    CorNode* vP = corTreeLookup(kvP, "value");

    if (kP == NULL || kP->type != CorString || vP == NULL || vP->type != CorString)
    {
      ldError(400, LD_ERROR_BAD_REQUEST_DATA, "Invalid Subscription",
              "'notification.endpoint.notifierInfo' items must be {key:string, value:string}");
      return false;
    }

    if (strcasecmp(kP->value.s, "MQTT-QoS") == 0)
    {
      if (strcmp(vP->value.s, "0") != 0 &&
          strcmp(vP->value.s, "1") != 0 &&
          strcmp(vP->value.s, "2") != 0)
      {
        ldError(400, LD_ERROR_BAD_REQUEST_DATA, "Invalid Subscription",
                "'MQTT-QoS' must be '0', '1', or '2'");
        return false;
      }
    }
    else if (strcasecmp(kP->value.s, "MQTT-Retain") == 0)   // an extension: the message published with the retain flag
    {
      if ((strcmp(vP->value.s, "true") != 0) && (strcmp(vP->value.s, "false") != 0))
      {
        ldError(400, LD_ERROR_BAD_REQUEST_DATA, "Invalid Subscription", "'MQTT-Retain' must be 'true' or 'false'");
        return false;
      }
    }
    else if (strcasecmp(kP->value.s, "MQTT-Version") == 0)
    {
      if (strcasecmp(vP->value.s, "mqtt3.1.1") != 0 &&
          strcasecmp(vP->value.s, "mqtt5.0")   != 0)
      {
        ldError(400, LD_ERROR_BAD_REQUEST_DATA, "Invalid Subscription",
                "'MQTT-Version' must be 'mqtt3.1.1' or 'mqtt5.0'");
        return false;
      }
    }
    else if (strcasecmp(kP->value.s, "Kafka-SASL-Mechanism") == 0)
    {
      if ((strcmp(vP->value.s, "PLAIN") != 0) && (strcmp(vP->value.s, "SCRAM-SHA-256") != 0) && (strcmp(vP->value.s, "SCRAM-SHA-512") != 0))
      {
        ldError(400, LD_ERROR_BAD_REQUEST_DATA, "Invalid Subscription", "'Kafka-SASL-Mechanism' must be 'PLAIN', 'SCRAM-SHA-256' or 'SCRAM-SHA-512'");
        return false;
      }
      kafkaMechanism = true;
    }
    else if (strcasecmp(kP->value.s, "Kafka-Security-Protocol") == 0)
    {
      if ((strcmp(vP->value.s, "SASL_SSL") == 0) || (strcmp(vP->value.s, "SASL_PLAINTEXT") == 0))
        kafkaSasl = true;
      else if ((strcmp(vP->value.s, "SSL") != 0) && (strcmp(vP->value.s, "PLAINTEXT") != 0))
      {
        ldError(400, LD_ERROR_BAD_REQUEST_DATA, "Invalid Subscription",
                "'Kafka-Security-Protocol' must be 'PLAINTEXT', 'SSL', 'SASL_PLAINTEXT' or 'SASL_SSL'");
        return false;
      }
      else
        kafkaNoSasl = true;
    }
    else if (strcasecmp(kP->value.s, "Kafka-User") == 0)
      kafkaUser = true;
    else if (strcasecmp(kP->value.s, "Kafka-Password") == 0)
      kafkaPassword = true;
    // Other keys: accept transparently (forward to subscriber broker as-is).
  }

  if ((kafkaUser != kafkaPassword) || (kafkaUser != kafkaMechanism) || (kafkaSasl && (kafkaUser == false)) || (kafkaNoSasl && kafkaUser))
  {
    ldError(400, LD_ERROR_BAD_REQUEST_DATA, "Invalid Subscription",
            "'notification.endpoint.notifierInfo': Kafka-User, Kafka-Password and Kafka-SASL-Mechanism go together, with Kafka-Security-Protocol "
            "SASL_SSL (the default) or SASL_PLAINTEXT");
    return false;
  }

  return true;
}



// -----------------------------------------------------------------------------
//
// checkKafkaUri - kafka://host[:port][,host[:port]]*/topic: the servers to begin with, and Kafka's own rule for a topic's
//                 name (1-249 of A-Z a-z 0-9 . _ -, not "." nor "..")
//
static bool checkKafkaUri(const char* uri)
{
  const char* servers = &uri[8];
  const char* slash   = strchr(servers, '/');
  const char* topic   = (slash != NULL) ? &slash[1] : "";
  size_t      len     = strlen(topic);

  if (corUriHasUserinfo(uri) == true)
  {
    ldError(400, LD_ERROR_BAD_REQUEST_DATA, "Invalid Subscription",
            "'notification.endpoint.uri': a kafka:// URI has no user information - Kafka-User and Kafka-Password go in 'notification.endpoint.notifierInfo'");
    return false;
  }

  if ((slash == NULL) || (slash == servers) || (len == 0) || (len > 249) || (strcmp(topic, ".") == 0) || (strcmp(topic, "..") == 0) ||
      (strspn(topic, "ABCDEFGHIJKLMNOPQRSTUVWXYZabcdefghijklmnopqrstuvwxyz0123456789._-") != len))
  {
    ldError(400, LD_ERROR_BAD_REQUEST_DATA, "Invalid Subscription",
            "'notification.endpoint.uri' must be kafka://host[:port][,host[:port]]/topic - a topic is 1-249 of A-Z a-z 0-9 . _ -");
    return false;
  }

  return true;
}



// -----------------------------------------------------------------------------
//
// checkReceiverInfo - validate notification.endpoint.receiverInfo (§ 5.2.6.6.1)
//
// Each {key,value} becomes an outbound HTTP header on the notification
// (TS 104-176 § 6.5.2: a "custom" header that shall adhere to RFC 7230).
// receiverInfo must not carry headers the broker itself manages — doing so
// yields a duplicate/conflicting header and an RFC-7230-invalid notification.
// The spec is silent on the remedy; coraine rejects with 400 (spec-doubt #100):
//   - HTTP's own (ldHeaderIsTransport: Content-Length, Host, Connection, Keep-Alive, Proxy-Connection,
//     Transfer-Encoding, TE, Trailer, Upgrade) and Date        → 400 (always)
//   - Content-Type that isn't a notif media type, or conflicts
//     with endpoint.accept                                     → 400
// A Content-Type (when endpoint.accept is absent) and an @context Link are otherwise
// accepted and absorbed into endpointAccept / the notification @context (jsonldContext,
// when present, takes precedence over the Link), so exactly one Content-Type, and one
// @context - a Link header, or in the body - reach the receiver.
// Rules key off the header NAME, so the urn:ngsi-ld:request substitution
// sentinel cannot smuggle a reserved header through; the sentinel is rejected
// for the two framing headers we absorb (Content-Type, Link).
//
static bool checkReceiverInfo(CorNode* riP, CorNode* acceptP)
{
  ARRAY_CHECK(riP, "Invalid Subscription", "'notification.endpoint.receiverInfo' must be an array");

  bool         acceptPresent = (acceptP != NULL && acceptP->type == CorString);
  CorMimeType acceptType    = acceptPresent ? corAcceptParse(acceptP->value.s) : CorMimeJson;

  // Effective media type for the notification body: endpoint.accept if present,
  // else a (literal, valid) receiverInfo Content-Type, else application/json.
  CorMimeType effectiveType = acceptType;
  if (!acceptPresent)
  {
    for (CorNode* kvP = riP->value.head; kvP != NULL; kvP = kvP->next)
    {
      if (kvP->type != CorObject) continue;
      CorNode* kP = corTreeLookup(kvP, "key");
      CorNode* vP = corTreeLookup(kvP, "value");
      if (kP == NULL || kP->type != CorString || vP == NULL || vP->type != CorString) continue;
      if ((strcasecmp(kP->value.s, "Content-Type") == 0) && (strcmp(vP->value.s, "urn:ngsi-ld:request") != 0))
      {
        CorMimeType ct = corAcceptParse(vP->value.s);
        if (ct != CorMimeNone)
          effectiveType = ct;
        break;
      }
    }
  }

  for (CorNode* kvP = riP->value.head; kvP != NULL; kvP = kvP->next)
  {
    if (kvP->type != CorObject)
    {
      ldError(400, LD_ERROR_BAD_REQUEST_DATA, "Invalid Subscription",
              "'notification.endpoint.receiverInfo' items must be objects");
      return false;
    }

    CorNode* kP = corTreeLookup(kvP, "key");
    CorNode* vP = corTreeLookup(kvP, "value");

    if (kP == NULL || kP->type != CorString || vP == NULL || vP->type != CorString)
    {
      ldError(400, LD_ERROR_BAD_REQUEST_DATA, "Invalid Subscription",
              "'notification.endpoint.receiverInfo' items must be {key:string, value:string}");
      return false;
    }

    const char* key      = kP->value.s;
    const char* val      = vP->value.s;
    bool        sentinel = (strcmp(val, "urn:ngsi-ld:request") == 0);

    if (ldHeaderValid(key, val) == false)
    {
      ldError(400, LD_ERROR_BAD_REQUEST_DATA, "Invalid Subscription",
              "'notification.endpoint.receiverInfo': a key is the name of an HTTP header, and its value has no control characters");
      return false;
    }

    // Broker-managed framing/metadata - never user-settable (any value): HTTP's own (ldHeaderIsTransport: Content-Length,
    // Host and the connection's - Connection, Keep-Alive, Transfer-Encoding, ...), and Date
    if ((ldHeaderIsTransport(key) == true) || (strcasecmp(key, "Date") == 0))
    {
      ldError(400, LD_ERROR_BAD_REQUEST_DATA, "Invalid Subscription",
              "'notification.endpoint.receiverInfo' must not set the broker-managed header '%s'", key);
      return false;
    }

    // Content-Type — drives the notification media type (acts as endpoint.accept).
    if (strcasecmp(key, "Content-Type") == 0)
    {
      if (sentinel)
      {
        ldError(400, LD_ERROR_BAD_REQUEST_DATA, "Invalid Subscription",
                "'notification.endpoint.receiverInfo' Content-Type cannot use 'urn:ngsi-ld:request'");
        return false;
      }
      if (corAcceptParse(val) == CorMimeNone)
      {
        ldError(400, LD_ERROR_BAD_REQUEST_DATA, "Invalid Subscription",
                "'notification.endpoint.receiverInfo' Content-Type must be application/json, application/ld+json or application/geo+json");
        return false;
      }
      if (acceptPresent && (corAcceptParse(val) != acceptType))
      {
        ldError(400, LD_ERROR_BAD_REQUEST_DATA, "Invalid Subscription",
                "'notification.endpoint.receiverInfo' Content-Type conflicts with 'notification.endpoint.accept'");
        return false;
      }
    }

    // Link — an @context Link chooses the notification's @context (the way to, from before the
    // jsonldContext member existed; jsonldContext, when present, takes precedence). It is USED,
    // whatever the media type: the Link header of a json notification, the in-body @context of an
    // ld+json (or geo+json) one. Never passed on as a second, different Link.
    if ((strcasecmp(key, "Link") == 0) && sentinel)
    {
      ldError(400, LD_ERROR_BAD_REQUEST_DATA, "Invalid Subscription",
              "'notification.endpoint.receiverInfo' Link cannot use 'urn:ngsi-ld:request'");
      return false;
    }

    // Prefer — § 6.5.2 uses it ONLY to steer the geo+json @context placement
    // (body=json vs body=ld+json); it is meaningless for json / ld+json.
    if ((strcasecmp(key, "Prefer") == 0) && (effectiveType != CorMimeGeoJson))
    {
      ldError(400, LD_ERROR_BAD_REQUEST_DATA, "Invalid Subscription",
              "'notification.endpoint.receiverInfo' Prefer is only valid with application/geo+json");
      return false;
    }
  }

  return true;
}






// -----------------------------------------------------------------------------
//
// checkEndpoint - validate the "notification.endpoint" object
//
static bool checkEndpoint(CorNode* endpointP, bool complete)
{
  OBJECT_CHECK(endpointP, "Invalid Subscription", "'notification.endpoint' must be a JSON object");
  EMPTY_OBJECT_CHECK(endpointP, "'notification.endpoint' must not be empty");

  CorNode* uriP         = NULL;
  CorNode* acceptP      = NULL;
  CorNode* receiverInfoP = NULL;

  for (CorNode* childP = endpointP->value.head; childP != NULL; childP = childP->next)
  {
    if (ldTermId(childP) == CorTermUri)
    {
      DUPLICATE_CHECK(uriP, "notification.endpoint.uri", childP);
      STRING_CHECK(childP, "Invalid Subscription", "'notification.endpoint.uri' must be a string");
      if (childP->value.s[0] == 0)
      {
        ldError(400, LD_ERROR_BAD_REQUEST_DATA, "Invalid Subscription", "'notification.endpoint.uri' must not be empty");
        return false;
      }
      URI_CHECK(childP->value.s);

      //
      // A scheme nothing here can deliver to is refused NOW - accepted, it would only fail on every
      // notification, quietly. HTTP is built in; any other scheme is delivered by a transport the
      // application loaded (in coraine: the bridge plugin claiming it, e.g. --bridges mqtt).
      //
#if COR_WITH_EVENT_STREAM
      //
      // urn:ngsi-ld:self: the response to the POST that made it, nothing to send to - there when the application
      // serves streams
      //
      if (ldNotifyIsEventStream(childP->value.s) == true)
      {
        if (ldNotifyStreamOn() == false)
        {
          ldError(400, LD_ERROR_BAD_REQUEST_DATA, "Invalid Subscription",
                  "'notification.endpoint.uri': this broker serves no event streams");
          return false;
        }
      }
      else
#endif
      if ((ldNotifyIsHttp(childP->value.s) == false) && (ldNotifyTransportHas(childP->value.s) == false))
      {
        ldError(400, LD_ERROR_BAD_REQUEST_DATA, "Invalid Subscription",
                "'notification.endpoint.uri': no notification transport for this scheme is loaded");
        return false;
      }

      if ((strncmp(childP->value.s, "kafka://", 8) == 0) && (checkKafkaUri(childP->value.s) == false))
        return false;

      //
      // An http(s) URI has no user information (RFC 9110 4.2.4) - nothing would send it: every notification would
      // fail. The receiver's credentials go in receiverInfo (Authorization). MQTT's binding has them in the URI.
      //
      if ((ldNotifyIsHttp(childP->value.s) == true) && (corUriHasUserinfo(childP->value.s) == true))
      {
        ldError(400, LD_ERROR_BAD_REQUEST_DATA, "Invalid Subscription",
                "'notification.endpoint.uri': an http(s) URI has no user information (RFC 9110 4.2.4) - "
                "credentials go in 'notification.endpoint.receiverInfo' (Authorization)");
        return false;
      }
    }
    else if (ldTermId(childP) == CorTermAccept)   // both spellings - the expanded IRI is the same term
    {
      DUPLICATE_CHECK(acceptP, "notification.endpoint.accept", childP);
      STRING_CHECK(childP, "Invalid Subscription", "'notification.endpoint.accept' must be a string");

      // § 5.2.6.6.1 Endpoint: 'accept' shall be one of application/json,
      // application/ld+json or application/geo+json. An unsupported MIME type is
      // invalid input — reject it here rather than silently absorbing a body
      // format the notification machinery can't honour.
      CorMimeType acceptType = corMimeTypeParse(childP->value.s);
      if (acceptType != CorMimeJson && acceptType != CorMimeLdJson && acceptType != CorMimeGeoJson)
      {
        ldError(400, LD_ERROR_BAD_REQUEST_DATA, "Invalid Subscription",
                "'notification.endpoint.accept' must be one of 'application/json', 'application/ld+json' or 'application/geo+json'");
        return false;
      }
    }
    else if ((ldTermId(childP) == CorTermTimeout) || (ldTermId(childP) == CorTermCooldown))
    {
      // § 5.2.6.6.1 - milliseconds, a Number greater than 0
      if (((childP->type != CorInt) && (childP->type != CorFloat)) || (((childP->type == CorInt) ? (double) childP->value.i : childP->value.f) <= 0))
      {
        ldError(400, LD_ERROR_BAD_REQUEST_DATA, "Invalid Subscription", "'notification.endpoint.%s' must be a number greater than 0",
                (ldTermId(childP) == CorTermTimeout) ? "timeout" : "cooldown");
        return false;
      }
    }
    else if (ldTermId(childP) == CorTermNotifierInfo)
    {
      if (!checkNotifierInfo(childP)) return false;
    }
    else if (ldTermId(childP) == CorTermReceiverInfo)
    {
      receiverInfoP = childP;  // validated after the loop, once acceptP is known (member order-independent)
    }
#if COR_WITH_NGSIV2_FORMATS
    else if ((ldTermId(childP) == CorTermV2HttpCustom) || (ldTermId(childP) == CorTermV2MqttCustom) || (ldTermId(childP) == CorTermV2KafkaCustom))
    {
      //
      // NGSIv2's custom notification (ldNotifyV2.h), over HTTP or MQTT: the NGSIv2 API plugin renders it, and checks it
      // (the template's member name tells which)
      //
      const char* name = childP->name;

      if (ldNotifyV2CustomCheck == NULL)
      {
        ldError(400, LD_ERROR_BAD_REQUEST_DATA, "Invalid Subscription", "'notification.endpoint.%s' needs the NGSIv2 API plugin (--apiPlugins ngsiv2)", name);
        return false;
      }

      const char* detail = ldNotifyV2CustomCheck(childP);

      if (detail != NULL)
      {
        ldError(400, LD_ERROR_BAD_REQUEST_DATA, "Invalid Subscription", "'notification.endpoint.%s': %s", name, detail);
        return false;
      }
    }
#endif
  }

  // 'uri' is mandatory only when validating a COMPLETE document (Create or the
  // post-merge re-validation). On an update FRAGMENT the endpoint may be touched
  // partially (e.g. only 'accept'), so its absence here is not an error — the
  // merged result's re-validation enforces presence.
  if (complete)
    MANDATORY_CHECK(uriP, "Invalid Subscription", "'notification.endpoint.uri' is mandatory");

  if (receiverInfoP != NULL && !checkReceiverInfo(receiverInfoP, acceptP))
    return false;

  return true;
}



// -----------------------------------------------------------------------------
//
// isGeometryProperty - is it "geometryProperty", as sent or expanded by the @context (not a core term)?
//
static bool isGeometryProperty(const char* name)
{
  if (name == NULL)
    return false;

  if (strcmp(name, "geometryProperty") == 0)
    return true;

  const char* longName = corLdExpand(corNgsild.contextP, "geometryProperty", &corRest.kalloc, NULL, NULL);

  return (longName != NULL) && (strcmp(name, longName) == 0);
}



// -----------------------------------------------------------------------------
//
// checkNotification - validate the "notification" object
//
static bool checkNotification(CorNode* notifP, bool complete, bool merged, LdFormat* notifFormatP)
{
  OBJECT_CHECK(notifP, "Invalid Subscription", "'notification' must be a JSON object");
  EMPTY_OBJECT_CHECK(notifP, "'notification' must not be empty");

  CorNode* endpointP   = NULL;
  CorNode* formatP     = NULL;
  CorNode* attributesP = NULL;
  CorNode* pickP       = NULL;
  CorNode* omitP       = NULL;
  CorNode* showChangesP = NULL;
  CorNode* geometryPropertyP = NULL;
#if COR_WITH_NGSIV2_FORMATS
  CorNode* onlyChangedP = NULL;
  CorNode* coveredP     = NULL;
  CorNode* v2MetadataP  = NULL;
#endif

  for (CorNode* childP = notifP->value.head; childP != NULL; childP = childP->next)
  {
    if (ldTermId(childP) == CorTermEndpoint)
    {
      DUPLICATE_CHECK(endpointP, "notification.endpoint", childP);
    }
    else if (ldTermId(childP) == CorTermFormat)
    {
      DUPLICATE_CHECK(formatP, "notification.format", childP);
      STRING_CHECK(childP, "Invalid Subscription", "'notification.format' must be a string");

      // § 5.2.6.7.3 — format is an enum. Validate its VALUE only on a COMPLETE
      // document (create or the post-merge re-validation): a bad value in an
      // update fragment lands in the merged result and is caught there, so the
      // string is matched exactly once. A subscription notification carries an
      // entity representation, never a temporal one (temporal=false), so
      // anything outside normalized/concise/simplified (keyValues being the
      // synonym for simplified) parses to LdFormatNone. The parsed value is
      // handed to the caller via notifFormatP, so the cache add does not re-match it.
      //
      // NGSIv2's formats (x-ngsiv2-*, ldNotifyV2.h) are known only with the NGSIv2 API plugin loaded: it renders them.
      //
      if (complete)
      {
        LdFormat fmt = ldNotificationFormatFromString(childP->value.s);

        if (ldFormatIsV2(fmt) && (ldNotifyV2Hook == NULL))
        {
          ldError(400, LD_ERROR_BAD_REQUEST_DATA, "Invalid Subscription",
                  "'notification.format' %s needs the NGSIv2 API plugin (--apiPlugins ngsiv2)", childP->value.s);
          return false;
        }

        if (fmt == LdFormatNone)
        {
#if COR_WITH_NGSIV2_FORMATS
          if (ldNotifyV2Hook != NULL)
          {
            ldError(400, LD_ERROR_BAD_REQUEST_DATA, "Invalid Subscription",
                    "'notification.format' must be one of normalized, concise, simplified, keyValues, x-ngsiv2-normalized, "
                    "x-ngsiv2-simplifiedNormalized, x-ngsiv2-keyValues, x-ngsiv2-simplifiedKeyValues, x-ngsiv2-values");
            return false;
          }
#endif
          ldError(400, LD_ERROR_BAD_REQUEST_DATA, "Invalid Subscription",
                  "'notification.format' must be one of normalized, concise, simplified, keyValues");
          return false;
        }
        if (notifFormatP != NULL)
          *notifFormatP = fmt;
      }
    }
    else if (ldTermId(childP) == CorTermAttributes)
    {
      DUPLICATE_CHECK(attributesP, "notification.attributes", childP);
      ARRAY_CHECK(childP, "Invalid Subscription", "'notification.attributes' must be an array");
      EMPTY_ARRAY_CHECK(childP, "'notification.attributes' must not be empty");

      // Each item must be a string. Per § 5.2.6.7.3 Table 5.2.6.5.2-1, the
      // attributes alias for pick disallows "id", "type", "scope".
      for (CorNode* attrP = childP->value.head; attrP != NULL; attrP = attrP->next)
      {
        if (attrP->type != CorString)
        {
          ldError(400, LD_ERROR_BAD_REQUEST_DATA, "Invalid Subscription", "'notification.attributes' items must be strings");
          return false;
        }
        // The @vocab-expansion may have rewritten the bare token to a
        // core JSON-LD keyword (id → @id, type → @type) or to the
        // expanded NGSI-LD IRI for `scope`. Match all forms so the
        // reserved-member rejection survives expansion.
        const char* v        = attrP->value.s;
        const char* userName = NULL;
        if      (strcmp(v, "id")    == 0 || strcmp(v, "@id")           == 0)  userName = "id";
        else if (strcmp(v, "type")  == 0 || strcmp(v, "@type")         == 0)  userName = "type";
        else if (strcmp(v, "scope") == 0 || strcmp(v, LD_VOCAB_SCOPE)  == 0)  userName = "scope";
        if (userName != NULL)
        {
          ldError(400, LD_ERROR_BAD_REQUEST_DATA, "Invalid Subscription",
                  "'notification.attributes' must not include '%s' (§ 5.2.6.7.3)", userName);
          return false;
        }
      }
    }
    else if (ldTermId(childP) == CorTermPick)
    {
      DUPLICATE_CHECK(pickP, "notification.pick", childP);
      ARRAY_CHECK(childP, "Invalid Subscription", "'notification.pick' must be an array");
      EMPTY_ARRAY_CHECK(childP, "'notification.pick' must not be empty");
      for (CorNode* itemP = childP->value.head; itemP != NULL; itemP = itemP->next)
      {
        if (itemP->type != CorString)
        {
          ldError(400, LD_ERROR_BAD_REQUEST_DATA, "Invalid Subscription",
                  "'notification.pick' items must be strings");
          return false;
        }
      }
    }
    else if (ldTermId(childP) == CorTermOmit)
    {
      DUPLICATE_CHECK(omitP, "notification.omit", childP);
      ARRAY_CHECK(childP, "Invalid Subscription", "'notification.omit' must be an array");
      EMPTY_ARRAY_CHECK(childP, "'notification.omit' must not be empty");
      for (CorNode* itemP = childP->value.head; itemP != NULL; itemP = itemP->next)
      {
        if (itemP->type != CorString)
        {
          ldError(400, LD_ERROR_BAD_REQUEST_DATA, "Invalid Subscription",
                  "'notification.omit' items must be strings");
          return false;
        }
      }
    }
    else if (isGeometryProperty(childP->name) == true)
    {
      DUPLICATE_CHECK(geometryPropertyP, "notification.geometryProperty", childP);
      if ((childP->type != CorString) || (childP->value.s[0] == 0))
      {
        ldError(400, LD_ERROR_BAD_REQUEST_DATA, "Invalid Subscription",
                "'notification.geometryProperty' must be a non-empty string - the name of a GeoProperty");
        return false;
      }
    }
#if COR_WITH_NGSIV2_FORMATS
    else if (ldTermId(childP) == CorTermV2OnlyChangedAttrs)
    {
      // Only the attributes the triggering update wrote - any notification format
      DUPLICATE_CHECK(onlyChangedP, "notification.x-ngsiv2-onlyChangedAttrs", childP);
      if (childP->type != CorBoolean)
      {
        ldError(400, LD_ERROR_BAD_REQUEST_DATA, "Invalid Subscription", "'notification.x-ngsiv2-onlyChangedAttrs' must be a boolean");
        return false;
      }
    }
    else if (ldTermId(childP) == CorTermV2Covered)
    {
      // NGSIv2 formats: the attributes of notification.attributes the entity has not, null - the checks with the
      // format and the attributes below
      DUPLICATE_CHECK(coveredP, "notification.x-ngsiv2-covered", childP);
      if (childP->type != CorBoolean)
      {
        ldError(400, LD_ERROR_BAD_REQUEST_DATA, "Invalid Subscription", "'notification.x-ngsiv2-covered' must be a boolean");
        return false;
      }
    }
    else if (ldTermId(childP) == CorTermV2Metadata)
    {
      // NGSIv2 formats: the metadata shown - an array of names (the format checked below)
      DUPLICATE_CHECK(v2MetadataP, "notification.x-ngsiv2-metadata", childP);
      if (childP->type != CorArray)
      {
        ldError(400, LD_ERROR_BAD_REQUEST_DATA, "Invalid Subscription", "'notification.x-ngsiv2-metadata' must be an array of metadata names");
        return false;
      }

      for (CorNode* nameP = childP->value.head; nameP != NULL; nameP = nameP->next)
      {
        if ((nameP->type != CorString) || (nameP->value.s[0] == 0))
        {
          ldError(400, LD_ERROR_BAD_REQUEST_DATA, "Invalid Subscription", "'notification.x-ngsiv2-metadata' must be an array of metadata names - non-empty strings");
          return false;
        }
      }
    }
#endif
    else if (ldTermId(childP) == CorTermShowChanges)
    {
      DUPLICATE_CHECK(showChangesP, "notification.showChanges", childP);
      if (childP->type != CorBoolean)
      {
        ldError(400, LD_ERROR_BAD_REQUEST_DATA, "Invalid Subscription",
                "'notification.showChanges' must be a boolean");
        return false;
      }
    }
    else if (ldTermId(childP) == CorTermSysAttrs)
    {
      if (childP->type != CorBoolean)
      {
        ldError(400, LD_ERROR_BAD_REQUEST_DATA, "Invalid Subscription", "'notification.sysAttrs' must be a boolean");
        return false;
      }
    }
    else if (ldTermId(childP) == CorTermJoin)
    {
      if ((childP->type != CorString) ||
          ((strcmp(childP->value.s, "flat") != 0) && (strcmp(childP->value.s, "inline") != 0) && (strcmp(childP->value.s, "@none") != 0)))
      {
        ldError(400, LD_ERROR_BAD_REQUEST_DATA, "Invalid Subscription", "'notification.join' must be 'flat', 'inline' or '@none'");
        return false;
      }
    }
    else if (ldTermId(childP) == CorTermJoinLevel)
    {
      if ((childP->type != CorInt) || (childP->value.i <= 0))
      {
        ldError(400, LD_ERROR_BAD_REQUEST_DATA, "Invalid Subscription", "'notification.joinLevel' must be a positive integer");
        return false;
      }
    }
    else if (ldTermId(childP) == CorTermStatus ||
             ldTermId(childP) == CorTermTimesSent ||
             ldTermId(childP) == CorTermTimesFailed ||
             ldTermId(childP) == CorTermLastNotification ||
             ldTermId(childP) == CorTermLastSuccess ||
             ldTermId(childP) == CorTermLastFailure)
    {
      // Server-owned read-only fields. Rejected when they arrive in a client
      // payload, but tolerated when re-validating a stored/merged document
      // ('merged'), which legitimately carries them.
      if (!merged)
      {
        ldError(400, LD_ERROR_BAD_REQUEST_DATA, "Read-Only Field",
                "'notification.%s' is read-only and cannot be set", childP->name);
        return false;
      }
    }
  }

  //
  // notification.geometryProperty (TS 104-175 issue #67) picks the GeoProperty of a GeoJSON notification's
  // geometry: without endpoint.accept application/geo+json there is no geometry to pick - refused, as a
  // query's geometryProperty is without a GeoJSON Accept (§ 10.4.3.4). On a complete document only: a PATCH
  // fragment is checked merged.
  //
  if (complete && (geometryPropertyP != NULL))
  {
    CorNode* acceptP = (endpointP != NULL) ? corTreeLookup(endpointP, "https://uri.etsi.org/ngsi-ld/accept") : NULL;

    if ((acceptP == NULL) && (endpointP != NULL))
      acceptP = corTreeLookup(endpointP, "accept");

    if ((acceptP == NULL) || (acceptP->type != CorString) || (strcmp(acceptP->value.s, "application/geo+json") != 0))
    {
      ldError(400, LD_ERROR_BAD_REQUEST_DATA, "Invalid Subscription",
              "'notification.geometryProperty' needs 'notification.endpoint.accept' application/geo+json");
      return false;
    }
  }

  // § 7.3.2 — pick / omit / attributes are mutually exclusive.
  // attributes is the deprecated alias for pick; combining either with
  // attributes is BadRequestData.
  if (attributesP != NULL && pickP != NULL)
  {
    ldError(400, LD_ERROR_BAD_REQUEST_DATA, "Invalid Subscription",
            "'notification.pick' and 'notification.attributes' are mutually exclusive");
    return false;
  }
  if (attributesP != NULL && omitP != NULL)
  {
    ldError(400, LD_ERROR_BAD_REQUEST_DATA, "Invalid Subscription",
            "'notification.omit' and 'notification.attributes' are mutually exclusive");
    return false;
  }

  // pick + omit may co-occur, but no member may appear in both.
  if (pickP != NULL && omitP != NULL)
  {
    for (CorNode* pP = pickP->value.head; pP != NULL; pP = pP->next)
    {
      for (CorNode* oP = omitP->value.head; oP != NULL; oP = oP->next)
      {
        if (strcmp(pP->value.s, oP->value.s) == 0)
        {
          ldError(400, LD_ERROR_BAD_REQUEST_DATA, "Invalid Subscription",
                  "'notification.pick' and 'notification.omit' must not share member '%s'",
                  pP->value.s);
          return false;
        }
      }
    }
  }

  // § 5.2.6.7.3 — showChanges cannot be true with the keyValues/simplified format
  // (keyValues is the backward-compat synonym for simplified). showChanges adds
  // previousValue / previousLanguageMap sub-attributes, which the simplified
  // representation strips, so the combination is contradictory.
  if (showChangesP != NULL && showChangesP->type == CorBoolean && showChangesP->value.b == true &&
      formatP != NULL && formatP->type == CorString &&
      (strcmp(formatP->value.s, "keyValues") == 0 || strcmp(formatP->value.s, "simplified") == 0))
  {
    ldError(400, LD_ERROR_BAD_REQUEST_DATA, "Invalid Subscription",
            "'notification.showChanges' cannot be true with the keyValues/simplified format");
    return false;
  }

  //
  // NGSIv2's formats: NGSIv2 shows no previous values, and its notifications are application/json
  //
  if ((formatP != NULL) && (formatP->type == CorString) && (strncmp(formatP->value.s, "x-ngsiv2-", sizeof("x-ngsiv2-") - 1) == 0))
  {
    if ((showChangesP != NULL) && (showChangesP->type == CorBoolean) && (showChangesP->value.b == true))
    {
      ldError(400, LD_ERROR_BAD_REQUEST_DATA, "Invalid Subscription", "'notification.showChanges' cannot be true with an NGSIv2 format (%s)", formatP->value.s);
      return false;
    }

    CorNode* acceptP = (endpointP != NULL) ? corTreeLookup(endpointP, "https://uri.etsi.org/ngsi-ld/accept") : NULL;

    if ((acceptP == NULL) && (endpointP != NULL))
      acceptP = corTreeLookup(endpointP, "accept");

    if ((acceptP != NULL) && (acceptP->type == CorString) && (strcmp(acceptP->value.s, "application/json") != 0))
    {
      ldError(400, LD_ERROR_BAD_REQUEST_DATA, "Invalid Subscription", "'notification.endpoint.accept' must be application/json with an NGSIv2 format (%s)", formatP->value.s);
      return false;
    }
  }

#if COR_WITH_NGSIV2_FORMATS
  //
  // x-ngsiv2-covered true: an NGSIv2 format (NGSI-LD has no null attribute), notification.attributes (what to cover),
  // and no x-ngsiv2-onlyChangedAttrs (it leaves out what the entity has: covering it with null would say it has not).
  // A fragment (PATCH) is checked once merged
  //
  if (complete && (coveredP != NULL) && (coveredP->value.b == true))
  {
    if ((formatP == NULL) || (formatP->type != CorString) || (strncmp(formatP->value.s, "x-ngsiv2-", sizeof("x-ngsiv2-") - 1) != 0))
    {
      ldError(400, LD_ERROR_BAD_REQUEST_DATA, "Invalid Subscription", "'notification.x-ngsiv2-covered' needs an NGSIv2 format (x-ngsiv2-*)");
      return false;
    }

    if ((attributesP == NULL) || (attributesP->type != CorArray) || (attributesP->value.head == NULL))
    {
      ldError(400, LD_ERROR_BAD_REQUEST_DATA, "Invalid Subscription", "'notification.x-ngsiv2-covered' needs 'notification.attributes'");
      return false;
    }

    if ((onlyChangedP != NULL) && (onlyChangedP->value.b == true))
    {
      ldError(400, LD_ERROR_BAD_REQUEST_DATA, "Invalid Subscription", "'notification.x-ngsiv2-covered' cannot be true with 'notification.x-ngsiv2-onlyChangedAttrs'");
      return false;
    }
  }

  //
  // x-ngsiv2-metadata: an NGSIv2 format (only the NGSIv2 API plugin shows NGSIv2 metadata). A fragment (PATCH) is
  // checked once merged
  //
  if (complete && (v2MetadataP != NULL))
  {
    if ((formatP == NULL) || (formatP->type != CorString) || (strncmp(formatP->value.s, "x-ngsiv2-", sizeof("x-ngsiv2-") - 1) != 0))
    {
      ldError(400, LD_ERROR_BAD_REQUEST_DATA, "Invalid Subscription", "'notification.x-ngsiv2-metadata' needs an NGSIv2 format (x-ngsiv2-*)");
      return false;
    }
  }
#endif

  // 'endpoint' is mandatory only in a COMPLETE document (Create or post-merge
  // re-validation). An update fragment may touch 'notification' partially
  // (e.g. only 'format') without re-sending the endpoint.
  if (complete)
    MANDATORY_CHECK(endpointP, "Invalid Subscription", "'notification.endpoint' is mandatory");

  if (endpointP != NULL && checkEndpoint(endpointP, complete) == false)
    return false;

#if COR_WITH_NGSIV2_FORMATS
  //
  // NGSIv2's custom notification goes with one of NGSIv2's formats - on a complete document: a PATCH fragment is
  // checked merged
  //
  //
  // ... and with its scheme: x-ngsiv2-httpCustom on http[s]://, x-ngsiv2-mqttCustom on mqtt[s]://, x-ngsiv2-kafkaCustom on
  // kafka://; one of them
  //
  CorNode* hcP  = ((endpointP != NULL) && (endpointP->type == CorObject)) ? corTreeLookup(endpointP, "x-ngsiv2-httpCustom") : NULL;
  CorNode* mcP  = ((endpointP != NULL) && (endpointP->type == CorObject)) ? corTreeLookup(endpointP, "x-ngsiv2-mqttCustom") : NULL;
  CorNode* kcP  = ((endpointP != NULL) && (endpointP->type == CorObject)) ? corTreeLookup(endpointP, "x-ngsiv2-kafkaCustom") : NULL;
  CorNode* uriP = ((endpointP != NULL) && (endpointP->type == CorObject)) ? corTreeLookup(endpointP, "uri") : NULL;

  if (complete && ((hcP != NULL) || (mcP != NULL) || (kcP != NULL)))
  {
    const char* name   = (hcP != NULL) ? "x-ngsiv2-httpCustom" : (mcP != NULL) ? "x-ngsiv2-mqttCustom" : "x-ngsiv2-kafkaCustom";
    const char* scheme = (hcP != NULL) ? "http" : (mcP != NULL) ? "mqtt" : "kafka";

    if ((formatP == NULL) || (formatP->type != CorString) || (strncmp(formatP->value.s, "x-ngsiv2-", sizeof("x-ngsiv2-") - 1) != 0))
    {
      ldError(400, LD_ERROR_BAD_REQUEST_DATA, "Invalid Subscription", "'notification.endpoint.%s' needs an NGSIv2 'notification.format' (x-ngsiv2-normalized, ...)", name);
      return false;
    }

    if ((hcP != NULL) + (mcP != NULL) + (kcP != NULL) > 1)
    {
      ldError(400, LD_ERROR_BAD_REQUEST_DATA, "Invalid Subscription", "'notification.endpoint': x-ngsiv2-httpCustom, x-ngsiv2-mqttCustom and x-ngsiv2-kafkaCustom - one of them");
      return false;
    }

    if ((uriP == NULL) || (uriP->type != CorString) || (strncmp(uriP->value.s, scheme, strlen(scheme)) != 0))
    {
      ldError(400, LD_ERROR_BAD_REQUEST_DATA, "Invalid Subscription", "'notification.endpoint.%s' goes with an %s endpoint uri", name,
              (kcP != NULL) ? "kafka://" : (mcP != NULL) ? "mqtt[s]://" : "http[s]://");
      return false;
    }
  }
#endif

  return true;
}



// -----------------------------------------------------------------------------
//
// ldSubEntityTypeExprsRelease - free the per-request entity-type-expr scratch
//
// checkEntitiesArray parses one LdTypeExpr per "entities" entry into the
// per-thread corNgsild.subEntityTypeExprsV side-channel; ldSubCacheItemAdd then
// TRANSFERS each to its cache item (zeroing the slot). Whatever is left (the
// container array, plus any untransferred expr) must be released. Previously
// this happened only on the NEXT checkEntitiesArray call, so the last buffer
// per worker thread leaked at exit. The broker now calls this from the
// post-response hook so the scratch is freed per request. Idempotent.
//
void ldSubEntityTypeExprsRelease(void)
{
  if (corNgsild.subEntityTypeExprsV == NULL)
    return;

  for (int i = 0; i < corNgsild.subEntityTypeExprsN; i++)
    ldTypeExprFree(corNgsild.subEntityTypeExprsV[i]);

  free(corNgsild.subEntityTypeExprsV);
  corNgsild.subEntityTypeExprsV = NULL;
  corNgsild.subEntityTypeExprsN = 0;
}



// -----------------------------------------------------------------------------
//
// checkEntitiesArray - validate the "entities" array
//
static bool checkEntitiesArray(CorNode* entitiesP)
{
  ARRAY_CHECK(entitiesP, "Invalid Subscription", "'entities' must be a JSON array");
  EMPTY_ARRAY_CHECK(entitiesP, "'entities' must not be empty");

  // § 7.2.2 — parse each entities[].type into a malloc-allocated
  // LdTypeExpr and stash on corNgsild for the sub-cache to claim.
  // Allocate the side-channel sized to the array length; one slot
  // per entry, NULL slot = no type field. Old contents (e.g. left
  // over from a previous request on the same thread) are released
  // here.
  int entCount = 0;
  for (CorNode* p = entitiesP->value.head; p != NULL; p = p->next)
    entCount++;

  ldSubEntityTypeExprsRelease();   // drop any leftover from a prior request on this thread
  if (entCount > 0)
  {
    corNgsild.subEntityTypeExprsV = (LdTypeExpr**) corCalloc(entCount, sizeof(LdTypeExpr*));
    if (corNgsild.subEntityTypeExprsV == NULL)
    {
      ldError(500, LD_ERROR_INTERNAL_ERROR, "Internal Error", "out of memory checking 'entities'");
      return false;
    }
    corNgsild.subEntityTypeExprsN = entCount;
  }

  int entIx = 0;
  for (CorNode* entP = entitiesP->value.head; entP != NULL; entP = entP->next, entIx++)
  {
    OBJECT_CHECK(entP, "Invalid Subscription", "'entities' items must be JSON objects");

    bool  hasType        = false;
    bool  hasTypePattern = false;

    for (CorNode* fieldP = entP->value.head; fieldP != NULL; fieldP = fieldP->next)
    {
      if (ldTermId(fieldP) == CorTermType)
      {
        STRING_CHECK(fieldP, "Invalid Subscription", "'entities[].type' must be a string");
        if (fieldP->value.s[0] == 0)
        {
          ldError(400, LD_ERROR_BAD_REQUEST_DATA, "Invalid Subscription", "'entities[].type' must not be empty");
          return false;
        }
        hasType = true;

        // § 7.2.2 — a bare "*" is the match-any wildcard: it imposes no type
        // constraint. Represent it as a NULL typeExpr (the sub-cache selector
        // then matches any entity type, like a selector with no type at all).
        // The raw "*" stays in the subscription tree for round-trip on GET.
        if (strcmp(fieldP->value.s, "*") == 0)
        {
          corNgsild.subEntityTypeExprsV[entIx] = NULL;
        }
        else
        {
          // Parse the §7.2.2 expression up front. NULL allocator → malloc;
          // tree outlives this request and is handed off to the sub cache.
          LdTypeExpr* expr = ldTypeExprParse(fieldP->value.s, NULL);
          if (expr == NULL)
            return false;  // ldError already set inside the parser
          corNgsild.subEntityTypeExprsV[entIx] = expr;
        }
      }
      else if (ldTermId(fieldP) == CorTermId)
      {
        STRING_CHECK(fieldP, "Invalid Subscription", "'entities[].id' must be a string");
        if (fieldP->value.s[0] == 0)
        {
          ldError(400, LD_ERROR_BAD_REQUEST_DATA, "Invalid Subscription", "'entities[].id' must not be empty");
          return false;
        }
        URI_CHECK(fieldP->value.s);
      }
      else if (ldTermId(fieldP) == CorTermIdPattern)
      {
        STRING_CHECK(fieldP, "Invalid Subscription", "'entities[].idPattern' must be a string");
        if (fieldP->value.s[0] == 0)
        {
          ldError(400, LD_ERROR_BAD_REQUEST_DATA, "Invalid Subscription", "'entities[].idPattern' must not be empty");
          return false;
        }
        // idPattern is an IEEE 1003.2 regular expression (§ 5.2.6.6.3). An
        // uncompilable pattern is malformed input and must be rejected here —
        // otherwise regcomp fails silently at cache time, leaving the selector
        // with no id constraint (it then matches every entity).
        char errBuf[160];
        if (ldRegexValid(fieldP->value.s, errBuf, sizeof(errBuf)) == false)
        {
          ldError(400, LD_ERROR_BAD_REQUEST_DATA, "Invalid Subscription",
                  "'entities[].idPattern' is not a valid regular expression: %s", errBuf);
          return false;
        }
      }
#if COR_WITH_NGSIV2_FORMATS
      else if (ldTermId(fieldP) == CorTermV2TypePattern)
      {
        //
        // NGSIv2's typePattern: a regular expression on the type as the subscription's @context names it
        // (ldEntityMatchTypePattern) - in place of 'type'
        //
        STRING_CHECK(fieldP, "Invalid Subscription", "'entities[].x-ngsiv2-typePattern' must be a string");
        if (fieldP->value.s[0] == 0)
        {
          ldError(400, LD_ERROR_BAD_REQUEST_DATA, "Invalid Subscription", "'entities[].x-ngsiv2-typePattern' must not be empty");
          return false;
        }

        char errBuf[160];
        if (ldRegexValid(fieldP->value.s, errBuf, sizeof(errBuf)) == false)
        {
          ldError(400, LD_ERROR_BAD_REQUEST_DATA, "Invalid Subscription",
                  "'entities[].x-ngsiv2-typePattern' is not a valid regular expression: %s", errBuf);
          return false;
        }
        hasTypePattern = true;
      }
#endif
    }

    if (hasType && hasTypePattern)
    {
      ldError(400, LD_ERROR_BAD_REQUEST_DATA, "Invalid Subscription", "'entities[]': 'type' and 'x-ngsiv2-typePattern' exclude each other");
      return false;
    }

    // § 5.2.6.6.3 EntitySelector — 'type' has cardinality 1 (mandatory). An
    // entities item selecting only by 'id' and/or 'idPattern' (no 'type') is
    // invalid input, even though id/idPattern are individually optional. x-ngsiv2-typePattern stands in for it.
    if ((hasType == false) && (hasTypePattern == false))
    {
      ldError(400, LD_ERROR_BAD_REQUEST_DATA, "Invalid Subscription",
              "'entities[].type' is mandatory");
      return false;
    }
  }

  return true;
}



// -----------------------------------------------------------------------------
//
// checkGeoQ - validate the "geoQ" object
//
static bool checkGeoQ(CorNode* geoQP, bool complete, CorAlloc* kaP)
{
  OBJECT_CHECK(geoQP, "Invalid Subscription", "'geoQ' must be a JSON object");

  CorNode* geometryP   = NULL;
  CorNode* coordinatesP = NULL;
  CorNode* georelP     = NULL;
  CorNode* geopropertyP = NULL;

  for (CorNode* childP = geoQP->value.head; childP != NULL; childP = childP->next)
  {
    CorTerm term = ldTermId(childP);   // either spelling, short or expanded

    if (term == CorTermGeometry)
    {
      DUPLICATE_CHECK(geometryP, "geoQ.geometry", childP);
      STRING_CHECK(childP, "Invalid Subscription", "'geoQ.geometry' must be a string");

      // Valid geometry types
      const char* v = childP->value.s;
      if (strcmp(v, "Point") != 0 && strcmp(v, "MultiPoint") != 0 &&
          strcmp(v, "LineString") != 0 && strcmp(v, "MultiLineString") != 0 &&
          strcmp(v, "Polygon") != 0 && strcmp(v, "MultiPolygon") != 0)
      {
        ldError(400, LD_ERROR_BAD_REQUEST_DATA, "Invalid Subscription",
                "'geoQ.geometry' has invalid value '%s'", v);
        return false;
      }
    }
    else if (term == CorTermCoordinates)
    {
      DUPLICATE_CHECK(coordinatesP, "geoQ.coordinates", childP);
      // coordinates can be a string (JSON-encoded) or an array
      if (childP->type != CorString && childP->type != CorArray)
      {
        ldError(400, LD_ERROR_BAD_REQUEST_DATA, "Invalid Subscription",
                "'geoQ.coordinates' must be an array or string");
        return false;
      }
    }
    else if (term == CorTermGeorel)
    {
      DUPLICATE_CHECK(georelP, "geoQ.georel", childP);
      STRING_CHECK(childP, "Invalid Subscription", "'geoQ.georel' must be a string");
      // The georel value must be a valid geo-relationship (§ 5.2.6.7.2 / clause
      // 7.2.4): near;maxDistance/minDistance, within, contains, intersects,
      // equals, disjoint, overlaps. An unparseable georel is otherwise stored
      // and then silently fails to compile at cache time, leaving a geoQ that
      // matches nothing.
      if (ldGeoRelParse(childP->value.s, kaP) == NULL)
      {
        ldError(400, LD_ERROR_BAD_REQUEST_DATA, "Invalid Subscription",
                "'geoQ.georel' is not a valid geo-relationship: '%s'", childP->value.s);
        return false;
      }
    }
    else if (term == CorTermGeoproperty)
    {
      DUPLICATE_CHECK(geopropertyP, "geoQ.geoproperty", childP);
      STRING_CHECK(childP, "Invalid Subscription", "'geoQ.geoproperty' must be a string");
    }
  }

  // All three are required together in a COMPLETE document (Create, or the
  // re-validated merged result of a PATCH). An Update FRAGMENT may legally touch
  // a subset of geoQ — the members it omits are taken from the stored geoQ by
  // the recursive merge (RFC 7396), and the merged result is re-validated with
  // complete=true — so don't require all three on a fragment.
  if (complete && (geometryP == NULL || coordinatesP == NULL || georelP == NULL))
  {
    const char* missing = (geometryP == NULL) ? "geometry" : (coordinatesP == NULL) ? "coordinates" : "georel";
    ldError(400, LD_ERROR_BAD_REQUEST_DATA, "Invalid Subscription",
            "'geoQ' requires 'geometry', 'coordinates', and 'georel' — missing '%s'", missing);
    return false;
  }

  // The geometry/coordinates consistency check below needs both. On a fragment
  // that carries only one of them, there is nothing further to validate here.
  if (geometryP == NULL || coordinatesP == NULL)
    return true;

  //
  // geometry and coordinates must be structurally consistent. Without this a
  // Polygon geometry paired with Point-shaped coordinates (or a malformed ring)
  // is stored as an unusable geoQ that silently matches nothing — leaving the
  // subscription in an inconsistent state. § 5.2.6.7.2: coordinates is "a JSON
  // Array coherent with the geometry type" (and MAY be string-encoded for
  // JSON-LD compatibility). Reuse the full structural validator (range, ring
  // closure, ...), which wants the coordinates as a JSON string.
  //
  const char* coordsStr = NULL;

  if (coordinatesP->type == CorString)
    coordsStr = coordinatesP->value.s;
  else  // CorArray (the primary form) — render to the JSON string the validator parses
  {
    // corJsonFastRender omits the top-level node's name, so this emits the bare array
    // (not "coordinates":[...]) — a top-level JSON array corJsonParse can re-parse.
    int   len = corJsonFastRenderSize(coordinatesP) + 1;
    char* buf = (char*) corAlloc(kaP, len);
    if (buf != NULL)
    {
      corJsonFastRender(coordinatesP, buf);
      coordsStr = buf;
    }
  }

  if (coordsStr == NULL)
    return true;  // could not materialize coordinates; nothing further to check

  if (ldCheckGeoQuery(geometryP->value.s, coordsStr, "coordinates") == false)
    return false;  // ldError already set by ldCheckGeoQuery

  //
  // Normalize the string-encoded form to the GeoJSON array (§ 5.2.6.7.2 primary
  // form) IN THE STORED TREE, so the persisted subscription is canonical
  // regardless of which form the client sent — and so a cache rebuild after a
  // restart reads the same array. Parse into kaP (request lifetime, same as the
  // subscription tree); the parsed array's children replace the string node in
  // place (name + sibling links preserved).
  //
  if (coordinatesP->type == CorString)
  {
    char* dup = corAllocStrdup(kaP, coordsStr);  // corJsonParse mutates its input
    if (dup != NULL)
    {
      CorJson corJson;
      CorJson* corJsonP = corJsonCreate(&corJson, kaP);
      CorNode* arrP  = corJsonParse(corJsonP, dup);

      if (arrP != NULL && arrP->type == CorArray)
      {
        coordinatesP->type              = CorArray;
        coordinatesP->value.head = arrP->value.head;
        coordinatesP->value.tail        = arrP->value.tail;
      }
    }
  }

  return true;
}



// -----------------------------------------------------------------------------
//
// temporalQCheck - a Context Source Registration Subscription's temporalQ (§ 5.2.6.5.2, TemporalParams § 5.2.6.7.4):
// what it is matched with - a registration's observationInterval / managementInterval (§ 12.3.3.4) - takes timerel
// (before, after, between), timeAt, endTimeAt (between: mandatory, after timeAt) and timeproperty (observedAt,
// createdAt, modifiedAt, deletedAt). The members that select instances (lastN, ...) have nothing to select there.
//
static bool temporalQCheck(CorNode* temporalQP)
{
  OBJECT_CHECK(temporalQP, "Invalid Subscription", "'temporalQ' must be a JSON object");

  CorNode* timerelP      = NULL;
  CorNode* timeAtP       = NULL;
  CorNode* endTimeAtP    = NULL;
  CorNode* timepropertyP = NULL;

  for (CorNode* memberP = temporalQP->value.head; memberP != NULL; memberP = memberP->next)
  {
    if      (strcmp(memberP->name, "timerel")      == 0) timerelP      = memberP;
    else if (strcmp(memberP->name, "timeAt")       == 0) timeAtP       = memberP;
    else if (strcmp(memberP->name, "endTimeAt")    == 0) endTimeAtP    = memberP;
    else if (strcmp(memberP->name, "timeproperty") == 0) timepropertyP = memberP;
    else
    {
      ldError(400, LD_ERROR_BAD_REQUEST_DATA, "Invalid Subscription",
              "'temporalQ.%s' - a Context Source Registration Subscription's temporalQ takes timerel, timeAt, endTimeAt and timeproperty", memberP->name);
      return false;
    }
  }

  if ((timerelP == NULL) || (timerelP->type != CorString) ||
      ((strcmp(timerelP->value.s, "before") != 0) && (strcmp(timerelP->value.s, "after") != 0) && (strcmp(timerelP->value.s, "between") != 0)))
  {
    ldError(400, LD_ERROR_BAD_REQUEST_DATA, "Invalid Subscription", "'temporalQ.timerel' must be before, after or between");
    return false;
  }

  double timeAt = 0;
  if ((timeAtP == NULL) || (timeAtP->type != CorString) || (ldCheckDateTime(timeAtP->value.s, &timeAt) == false))
  {
    ldError(400, LD_ERROR_BAD_REQUEST_DATA, "Invalid Subscription", "'temporalQ.timeAt' must be a DateTime");
    return false;
  }

  if (strcmp(timerelP->value.s, "between") == 0)
  {
    double endTimeAt = 0;
    if ((endTimeAtP == NULL) || (endTimeAtP->type != CorString) || (ldCheckDateTime(endTimeAtP->value.s, &endTimeAt) == false) || (endTimeAt <= timeAt))
    {
      ldError(400, LD_ERROR_BAD_REQUEST_DATA, "Invalid Subscription", "'temporalQ.endTimeAt' must be a DateTime after timeAt, with timerel between");
      return false;
    }
  }
  else if (endTimeAtP != NULL)
  {
    ldError(400, LD_ERROR_BAD_REQUEST_DATA, "Invalid Subscription", "'temporalQ.endTimeAt' goes with timerel between only");
    return false;
  }

  if ((timepropertyP != NULL) &&
      ((timepropertyP->type != CorString) ||
       ((strcmp(timepropertyP->value.s, "observedAt") != 0) && (strcmp(timepropertyP->value.s, "createdAt")  != 0) &&
        (strcmp(timepropertyP->value.s, "modifiedAt") != 0) && (strcmp(timepropertyP->value.s, "deletedAt")  != 0))))
  {
    ldError(400, LD_ERROR_BAD_REQUEST_DATA, "Invalid Subscription", "'temporalQ.timeproperty' must be observedAt, createdAt, modifiedAt or deletedAt");
    return false;
  }

  return true;
}



// -----------------------------------------------------------------------------
//
// ldCheckSubscription -
//
bool ldCheckSubscription(CorNode* subP, LdOp op, bool merged, LdFormat* notifFormatP, CorAlloc* kaP)
{
  OBJECT_CHECK(subP, "Invalid Subscription", "Subscription payload must be a JSON object");

  COR_LIB_T(LdTCheckSub, "Checking subscription payload for op %s%s", ldOpToString(op), merged ? " (merged)" : "");

  // Default: no 'format' member ⇒ the normalized default. checkNotification
  // overwrites this with the parsed value when a 'format' is present and valid.
  if (notifFormatP != NULL)
    *notifFormatP = LdFormatNone;

  //
  // A COMPLETE document — Create input, or the post-merge re-validation of a
  // PATCH ('merged') — must carry every mandatory member. An update FRAGMENT
  // need not: it touches a subset, and the merged result is re-validated
  // separately. 'merged' additionally tolerates the server-owned read-only
  // fields (status, …) a stored document legitimately carries.
  //
  const bool complete = (op == LdOpCreateSubscription || op == LdOpCreateCsourceSubscription || merged);

  // § 5.2.6.5.2 Subscription table: `notificationTrigger` "is not applicable and
  // shall be ignored if the Subscription data type is used for a Context
  // Source Registration Subscription". Strip silently on the CSR-sub paths
  // (create + update) so it never reaches storage. Entity-sub paths keep
  // the field — that's where it's meaningful.
  if (op == LdOpCreateCsourceSubscription || op == LdOpUpdateCsourceSubscription)
  {
    CorNode* ntP = corTreeLookup(subP, "notificationTrigger");
    if (ntP != NULL)
      corTreeChildRemove(subP, ntP);
  }

  CorNode* typeP          = NULL;
  CorNode* idP            = NULL;
  CorNode* entitiesP      = NULL;
  CorNode* watchedAttrsP  = NULL;
  CorNode* timeIntervalP  = NULL;
  CorNode* notificationP  = NULL;
  CorNode* throttlingP    = NULL;
  CorNode* expiresAtP     = NULL;
  CorNode* isActiveP      = NULL;
  CorNode* notifTriggerP  = NULL;
#if COR_WITH_NGSIV2_FORMATS
  CorNode* notifyOnP      = NULL;
  CorNode* maxFailsP      = NULL;
  CorNode* jexlP          = NULL;
#endif
  CorNode* qP             = NULL;
  CorNode* expandValuesP   = NULL;
  CorNode* langPropsP      = NULL;
  CorNode* oneshotP        = NULL;
  CorNode* jsonKeysP       = NULL;
  CorNode* geoQP          = NULL;
  CorNode* scopeQP        = NULL;
  CorNode* nameP          = NULL;
  CorNode* descriptionP   = NULL;
  CorNode* csfP           = NULL;
  CorNode* langP          = NULL;
  CorNode* localOnlyP     = NULL;
  CorNode* splitEntitiesP = NULL;
  CorNode* temporalQP     = NULL;

  for (CorNode* childP = subP->value.head; childP != NULL; childP = childP->next)
  {
    const char* name = childP->name;

    //
    // Delete-markers (TS 104-175 clause-8 / § 10.5.3.4) — see ldCheckRegistration
    // for the rationale. On the update path the "urn:ngsi-ld:null" sentinel
    // deletes the member (→ internal CorNull → DB plugin $unset); raw JSON null
    // is rejected; 'notification' is mandatory and cannot be deleted. On create
    // the sentinel is not allowed as a first-level value.
    //
    if (op == LdOpUpdateSubscription || op == LdOpUpdateCsourceSubscription)
    {
      if (childP->type == CorNull)
      {
        ldError(400, LD_ERROR_BAD_REQUEST_DATA, "Invalid Value",
                "JSON null is not allowed in NGSI-LD; use the 'urn:ngsi-ld:null' delete-marker (field: '%s')", name);
        return false;
      }
      if (childP->type == CorString && strcmp(childP->value.s, LD_VOCAB_NGSILD_NULL) == 0)
      {
        if (ldTermId(childP) == CorTermNotification)
        {
          ldError(400, LD_ERROR_BAD_REQUEST_DATA, "Invalid Subscription",
                  "'notification' is mandatory and cannot be deleted");
          return false;
        }
        childP->type = CorNull;  // internal delete signal honoured by the DB plugin ($unset)
        continue;
      }
    }
    else if (childP->type == CorString && strcmp(childP->value.s, LD_VOCAB_NGSILD_NULL) == 0)
    {
      ldError(400, LD_ERROR_BAD_REQUEST_DATA, "Invalid Value",
              "'urn:ngsi-ld:null' is not allowed as a first-level value in Create Subscription (field: '%s')", name);
      return false;
    }

    //
    // Which member it is, by its term id - both spellings (short, expanded IRI) are the same term
    //
    CorTerm term = ldTermId(childP);

    if (term == CorTermType)
      DUPLICATE_CHECK(typeP, "type", childP);
    else if (term == CorTermId)
      DUPLICATE_CHECK(idP, "id", childP);
    else if (term == CorTermEntities)
      DUPLICATE_CHECK(entitiesP, "entities", childP);
    else if (term == CorTermWatchedAttributes)
      DUPLICATE_CHECK(watchedAttrsP, "watchedAttributes", childP);
    else if (term == CorTermTimeInterval)
      DUPLICATE_CHECK(timeIntervalP, "timeInterval", childP);
    else if (term == CorTermNotification)
      DUPLICATE_CHECK(notificationP, "notification", childP);
    else if (term == CorTermThrottling)
      DUPLICATE_CHECK(throttlingP, "throttling", childP);
    else if (term == CorTermExpiresAt)
      DUPLICATE_CHECK(expiresAtP, "expiresAt", childP);
    else if (term == CorTermIsActive)
      DUPLICATE_CHECK(isActiveP, "isActive", childP);
    else if (term == CorTermNotificationTrigger)
    {
      DUPLICATE_CHECK(notifTriggerP, "notificationTrigger", childP);
      // § 5.2.6.5.2 — notificationTrigger is a String[] whose values must be one of
      // the defined triggers. A non-array, or an unknown token, otherwise reaches
      // the cache where it maps to a 0 bitmask and is silently coerced to the
      // DEFAULT trigger set — firing on changes the subscriber did not ask for.
      if (childP->type != CorArray)
      {
        ldError(400, LD_ERROR_BAD_REQUEST_DATA, "Invalid Subscription", "'notificationTrigger' must be a JSON array");
        return false;
      }
      for (CorNode* trigP = childP->value.head; trigP != NULL; trigP = trigP->next)
      {
        if (trigP->type != CorString)
        {
          ldError(400, LD_ERROR_BAD_REQUEST_DATA, "Invalid Subscription", "'notificationTrigger' items must be strings");
          return false;
        }
        if (ldTriggerFromString(trigP->value.s) == 0)
        {
          ldError(400, LD_ERROR_BAD_REQUEST_DATA, "Invalid Subscription",
                  "'notificationTrigger' has an invalid value: '%s'", trigP->value.s);
          return false;
        }
      }
    }
#if COR_WITH_NGSIV2_FORMATS
    else if (term == CorTermV2NotifyOn)
    {
      // LdNotifyOn - which updates notify: the ones that changed the attribute ("change": its value, type or a
      // sub-attribute; "valueChange": its value). Absent: every update, as NGSI-LD
      DUPLICATE_CHECK(notifyOnP, "x-ngsiv2-notifyOn", childP);
      if ((childP->type != CorString) || (ldNotifyOnFromString(childP->value.s) == LdNotifyOnUpdate))
      {
        ldError(400, LD_ERROR_BAD_REQUEST_DATA, "Invalid Subscription", "'x-ngsiv2-notifyOn' must be \"change\" or \"valueChange\"");
        return false;
      }
    }
    else if (term == CorTermV2JexlExpression)
    {
      // ldSubV2JexlMatch - NGSIv2's jexlExpression: an entity notifies only if it is true for it. The NGSIv2 API
      // plugin evaluates it; not taken apart here - a JEXL that fails is not true (NGSIv2's failsafe)
      DUPLICATE_CHECK(jexlP, "x-ngsiv2-jexlExpression", childP);
      if ((childP->type != CorString) || (childP->value.s[0] == 0) ||
          (op == LdOpCreateCsourceSubscription) || (op == LdOpUpdateCsourceSubscription))
      {
        ldError(400, LD_ERROR_BAD_REQUEST_DATA, "Invalid Subscription", "'x-ngsiv2-jexlExpression' must be a non-empty string, on an entity subscription");
        return false;
      }
      if (ldSubV2JexlMatch == NULL)
      {
        ldError(400, LD_ERROR_BAD_REQUEST_DATA, "Invalid Subscription", "'x-ngsiv2-jexlExpression' needs the NGSIv2 API plugin (--apiPlugins ngsiv2)");
        return false;
      }
    }
    else if (term == CorTermV2MaxFailsLimit)
    {
      // LdSubStatusStopped - so many failed notifications in a row stop the subscription. Not a periodic one's
      // (timeInterval: the check below), nor a Context Source subscription's
      DUPLICATE_CHECK(maxFailsP, "x-ngsiv2-maxFailsLimit", childP);
      if ((childP->type != CorInt) || (childP->value.i < 1) || (childP->value.i > 2147483647) ||
          (op == LdOpCreateCsourceSubscription) || (op == LdOpUpdateCsourceSubscription))
      {
        ldError(400, LD_ERROR_BAD_REQUEST_DATA, "Invalid Subscription", "'x-ngsiv2-maxFailsLimit' must be an integer greater than 0, on an entity subscription");
        return false;
      }
    }
#endif
    else if (term == CorTermQ)
      DUPLICATE_CHECK(qP, "q", childP);
    else if (term == CorTermCsf)
      DUPLICATE_CHECK(csfP, "csf", childP);
    else if (term == CorTermLang)
      DUPLICATE_CHECK(langP, "lang", childP);
    else if (term == CorTermLocalOnly)
      DUPLICATE_CHECK(localOnlyP, "localOnly", childP);
    else if (term == CorTermSplitEntities)
      DUPLICATE_CHECK(splitEntitiesP, "splitEntities", childP);
    else if (term == CorTermTemporalQ)
      DUPLICATE_CHECK(temporalQP, "temporalQ", childP);
    else if (term == CorTermExpandValues)
      DUPLICATE_CHECK(expandValuesP, "expandValues", childP);
    else if (term == CorTermLangProperties)
      DUPLICATE_CHECK(langPropsP, "langProperties", childP);   // not NGSI-LD - spec-doubts #134
    else if (term == CorTermOneshot)
    {
      // Not NGSI-LD (NGSIv2's status "oneshot"): the first notification pauses the subscription. Not a periodic one's
      // (timeInterval: the check below), nor a Context Source subscription's
      DUPLICATE_CHECK(oneshotP, "oneshot", childP);
      if ((childP->type != CorBoolean) || (op == LdOpCreateCsourceSubscription) || (op == LdOpUpdateCsourceSubscription))
      {
        ldError(400, LD_ERROR_BAD_REQUEST_DATA, "Invalid Subscription", "'oneshot' must be a boolean, on an entity subscription");
        return false;
      }
    }
    else if (term == CorTermJsonKeys)
      DUPLICATE_CHECK(jsonKeysP, "jsonKeys", childP);
    else if (term == CorTermGeoQ)
      DUPLICATE_CHECK(geoQP, "geoQ", childP);
    else if (term == CorTermScopeQ)
      DUPLICATE_CHECK(scopeQP, "scopeQ", childP);
    else if (term == CorTermSubscriptionName)
      DUPLICATE_CHECK(nameP, "subscriptionName", childP);
    else if (term == CorTermDescription)
      DUPLICATE_CHECK(descriptionP, "description", childP);
    else if (term == CorTermStatus)
    {
      // Server-owned read-only field — rejected from a client payload, tolerated
      // when re-validating a stored/merged document ('merged').
      if (!merged)
      {
        ldError(400, LD_ERROR_BAD_REQUEST_DATA, "Read-Only Field", "'status' is read-only and cannot be set");
        return false;
      }
    }
    else if ((term == CorTermCreatedAt) || (term == CorTermModifiedAt))
    {
      // § 6.4.5 — system-generated read-only timestamps: rejected from a client
      // payload, tolerated when re-validating our own stamped/merged document.
      if (!merged)
      {
        ldError(400, LD_ERROR_BAD_REQUEST_DATA, "Read-Only Field", "'%s' is read-only and cannot be set", name);
        return false;
      }
    }
    else if (term == CorTermDatasetId)
    {
      // datasetId: array of URIs + "@none" — restricts which attribute instances
      // are included in notifications (§ 10.5.7).
      if (childP->type != CorArray)
      {
        ldError(400, LD_ERROR_BAD_REQUEST_DATA, "Invalid Subscription", "'datasetId' must be a JSON array");
        return false;
      }
      for (CorNode* dsP = childP->value.head; dsP != NULL; dsP = dsP->next)
      {
        if (dsP->type != CorString)
        {
          ldError(400, LD_ERROR_BAD_REQUEST_DATA, "Invalid Subscription", "'datasetId' items must be strings");
          return false;
        }
        if ((strcmp(dsP->value.s, "@none") != 0) && (ldCheckUri(dsP->value.s) == false))
          return false;
      }
    }
    else if (term == CorTermJsonldContext)
    {
      // § 5.2.6.5.2 — jsonldContext is a URL from which the broker shall
      // retrieve the JSON-LD @context, so it must be dereferenceable —
      // http:// or https:// only. A URN, a bare short name, or anything
      // else is BadRequestData.
      STRING_CHECK(childP, "Invalid Subscription", "'jsonldContext' must be a string");
      const char* s = childP->value.s;
      if (strncmp(s, "http://", 7) != 0 && strncmp(s, "https://", 8) != 0)
      {
        ldError(400, LD_ERROR_BAD_REQUEST_DATA, "Invalid Subscription",
                "'jsonldContext' must be an http(s) URL: '%s'", s);
        return false;
      }
    }
    else if (term == CorTermNgsildConformance)
    {
      // § 5.2.6.5.2 / § 9.5.3: backwards-compat target. Format "M.m".
      STRING_CHECK(childP, "Invalid Subscription", "'ngsildConformance' must be a string");
      short m, n;
      if (!ldConformanceParse(childP->value.s, &m, &n))
      {
        ldError(400, LD_ERROR_BAD_REQUEST_DATA, "Invalid Subscription",
                "'ngsildConformance' must be a 'major.minor' version string (got '%s')",
                childP->value.s);
        return false;
      }
    }
  }

  //
  // `type` is validated AND stripped by ldParseHook for these URLs — see
  // corNgsild.fixedTypeRecord. Nothing to check here.
  //
  (void) typeP;

  //
  // "id" — when present, must be a valid URI. Spec § 5.2.6.5.2 (Subscription)
  // says id is a "Valid URI" (mandatory on create, immutable on update).
  // Without this check the broker accepts garbage like ?id="invalidId"
  // (ETSI 028_03_01 / 028_03_02 — InvalidId / EmptyId).
  //
  if (idP != NULL)
  {
    STRING_CHECK(idP, "Invalid Subscription", "'id' must be a string");
    if (idP->value.s[0] == 0)
    {
      ldError(400, LD_ERROR_BAD_REQUEST_DATA, "Invalid Subscription", "'id' must not be empty");
      return false;
    }
    URI_CHECK(idP->value.s);
  }

  //
  // PATCH bodies that include id are tolerated when the id matches the
  // URL — but we don't have the URL id here without weaving in
  // corRest.in.wildcard[0]. For now keep the strict reject on update
  // (matches prior behaviour); ETSI 029 doesn't exercise this path.
  //
  if ((op == LdOpUpdateSubscription || op == LdOpUpdateCsourceSubscription) && idP != NULL)
  {
    ldError(400, LD_ERROR_BAD_REQUEST_DATA, "Read-Only Field", "'id' cannot be modified");
    return false;
  }

  //
  // "entities" or "watchedAttributes" required in a COMPLETE document — at
  // Create, and when re-validating the merged result of a PATCH (a PATCH that
  // deletes the whole selector must be rejected, § 5.2.6.5.2).
  //
  if (complete)
  {
    if (entitiesP == NULL && watchedAttrsP == NULL)
    {
      ldError(400, LD_ERROR_BAD_REQUEST_DATA, "Missing Filter",
              "Subscription must have 'entities' or 'watchedAttributes'");
      return false;
    }
  }

  //
  // entities validation
  //
  if (entitiesP != NULL)
  {
    if (checkEntitiesArray(entitiesP) == false)
      return false;
  }

  //
  // watchedAttributes validation
  //
  if (watchedAttrsP != NULL)
  {
    ARRAY_CHECK(watchedAttrsP, "Invalid Subscription", "'watchedAttributes' must be an array");
    EMPTY_ARRAY_CHECK(watchedAttrsP, "'watchedAttributes' must not be empty");

    for (CorNode* wP = watchedAttrsP->value.head; wP != NULL; wP = wP->next)
    {
      if (wP->type != CorString)
      {
        ldError(400, LD_ERROR_BAD_REQUEST_DATA, "Invalid Subscription",
                "'watchedAttributes' items must be strings");
        return false;
      }

      //
      // "attr@datasetId" names one instance - the datasetId has to be a URI, as
      // any datasetId (the name before the '@' was checked when it was expanded)
      //
      const char* atP = strrchr(wP->value.s, '@');
      if ((atP != NULL) && (atP != wP->value.s) && (ldCheckUri(atP + 1) == false))
        return false;
    }
  }

  //
  // timeInterval conflicts: watchedAttributes and throttling are incompatible
  // with periodic subscriptions (§ 5.2.6.5.2)
  //
  if (timeIntervalP != NULL && watchedAttrsP != NULL)
  {
    ldError(400, LD_ERROR_BAD_REQUEST_DATA, "Incompatible Fields",
            "'timeInterval' and 'watchedAttributes' are mutually exclusive");
    return false;
  }
  if (timeIntervalP != NULL && throttlingP != NULL)
  {
    ldError(400, LD_ERROR_BAD_REQUEST_DATA, "Incompatible Fields",
            "'timeInterval' and 'throttling' are mutually exclusive");
    return false;
  }
  if ((timeIntervalP != NULL) && (oneshotP != NULL) && (oneshotP->value.b == true))
  {
    ldError(400, LD_ERROR_BAD_REQUEST_DATA, "Incompatible Fields", "'timeInterval' and 'oneshot' are mutually exclusive");
    return false;
  }
#if COR_WITH_NGSIV2_FORMATS
  if ((timeIntervalP != NULL) && (maxFailsP != NULL))
  {
    ldError(400, LD_ERROR_BAD_REQUEST_DATA, "Incompatible Fields", "'timeInterval' and 'x-ngsiv2-maxFailsLimit' are mutually exclusive");
    return false;
  }
#endif

  //
  // timeInterval validation
  //
  if (timeIntervalP != NULL)
  {
    NUMBER_CHECK(timeIntervalP, "Invalid Subscription", "'timeInterval' must be a number");
    // § 5.2.6.5.2 — timeInterval must be "Greater than 0" (a zero period is invalid).
    if (((timeIntervalP->type == CorInt) && (timeIntervalP->value.i <= 0)) ||
        ((timeIntervalP->type == CorFloat) && (timeIntervalP->value.f <= 0.0)))
    {
      ldError(400, LD_ERROR_BAD_REQUEST_DATA, "Invalid Subscription", "'timeInterval' must be greater than 0");
      return false;
    }

  }

  //
  // "notification" mandatory in a COMPLETE document (Create or post-merge
  // re-validation) — a subscription with no notification has nothing to deliver.
  //
  if (complete)
    MANDATORY_CHECK(notificationP, "Mandatory field missing", "Subscription::notification");

  if (notificationP != NULL)
  {
    if (checkNotification(notificationP, complete, merged, notifFormatP) == false)
      return false;
  }

  //
  // "throttling" validation
  //
  if (throttlingP != NULL)
  {
    NUMBER_CHECK(throttlingP, "Invalid Subscription", "'throttling' must be a number");
    // § 5.2.6.5.2 — throttling must be "Greater than 0" (fractional values allowed).
    if (((throttlingP->type == CorInt) && (throttlingP->value.i <= 0)) ||
        ((throttlingP->type == CorFloat) && (throttlingP->value.f <= 0.0)))
    {
      ldError(400, LD_ERROR_BAD_REQUEST_DATA, "Invalid Subscription", "'throttling' must be greater than 0");
      return false;
    }
  }

  //
  // "expiresAt" validation
  //
  if (expiresAtP != NULL)
  {
    STRING_CHECK(expiresAtP, "Invalid DateTime", "'expiresAt' must be a DateTime string");
    double expiresAtSec;
    if (!ldCheckDateTime(expiresAtP->value.s, &expiresAtSec))
    {
      ldError(400, LD_ERROR_BAD_REQUEST_DATA, "Invalid DateTime",
              "'expiresAt' is not a valid ISO 8601 DateTime");
      return false;
    }

    // § 5.2.6.5.2 — at create time, expiresAt must be in the future. Update is
    // allowed to set a past timestamp (used to expire-immediately). The
    // post-merge re-validation ('merged') must NOT enforce this: a stored
    // expiresAt that has since elapsed legitimately rides along in the merged
    // document, and re-running the create rule on it would wrongly 400 every
    // PATCH of an already-expired subscription.
    if ((op == LdOpCreateSubscription || op == LdOpCreateCsourceSubscription) && !merged)
    {
      if (expiresAtSec <= (double) time(NULL))
      {
        ldError(400, LD_ERROR_BAD_REQUEST_DATA, "Invalid Subscription",
                "'expiresAt' must be in the future");
        return false;
      }
    }
  }

  //
  // "isActive" must be boolean
  //
  if (isActiveP != NULL)
  {
    if (isActiveP->type != CorBoolean)
    {
      ldError(400, LD_ERROR_BAD_REQUEST_DATA, "Invalid Subscription", "'isActive' must be a boolean");
      return false;
    }
  }

  //
  // "q" must be a string holding a syntactically valid query (§ 5.2.6.5.2:
  // "q ... as per clause 7.2.3"). ldQParse raises the 400 ProblemDetails
  // itself on a syntax error; the parse tree is thrown away — the matcher
  // compiles its own at notification time.
  //
  //
  // "expandValues", "jsonKeys" (§ 5.2.6.5.2) and "langProperties" (not NGSI-LD, spec-doubts #134):
  // the attribute names that go WITH q - as for a query: a String, comma separated, or a String[],
  // one name per item. Stored as sent; read with ldNameListCsv.
  //
  if ((expandValuesP != NULL) && (ldNameListCheck(expandValuesP, "Invalid Subscription", "expandValues") == false))
    return false;
  if ((jsonKeysP != NULL) && (ldNameListCheck(jsonKeysP, "Invalid Subscription", "jsonKeys") == false))
    return false;
  if ((langPropsP != NULL) && (ldNameListCheck(langPropsP, "Invalid Subscription", "langProperties") == false))
    return false;

  if (qP != NULL)
  {
    STRING_CHECK(qP, "Invalid Subscription", "'q' must be a string");

    if (ldQParse(qP->value.s, kaP) == NULL)
      return false;
  }

  //
  // "geoQ" validation
  //
  if (geoQP != NULL)
  {
    if (checkGeoQ(geoQP, complete, kaP) == false)
      return false;
  }

  //
  // "scopeQ" must be a string, and a valid scope query expression (§ 7.2.5)
  //
  // Just as for geoQ above: what isn't rejected here is parsed again at cache time, where a
  // failure has nowhere to go and would leave a subscription with a scopeQ that never matches.
  //
  if (scopeQP != NULL)
  {
    STRING_CHECK(scopeQP, "Invalid Subscription", "'scopeQ' must be a string");

    if ((scopeQP->value.s[0] != 0) && (ldScopeExprParse(scopeQP->value.s, kaP) == NULL))
      return false;  // ldScopeExprParse has filled in the error
  }

  //
  // csf (§ 5.2.6.5.2): a query string (§ 7.2.3), matched against registrations. Not checked, it was stored as it came and
  // parsed again at cache time, where an error had nowhere to go: the create answered 201 with an error body
  //
  if (csfP != NULL)
  {
    STRING_CHECK(csfP, "Invalid Subscription", "'csf' must be a string");

    if (ldQParse(csfP->value.s, kaP) == NULL)
    {
      corRest.out.problemTitle = "Invalid Subscription";   // the parser's title names q - this is the csf
      return false;
    }
  }

  //
  // lang (§ 5.2.6.5.2, a language filter as per § 7.2.7): a string
  //
  if (langP != NULL)
  {
    STRING_CHECK(langP, "Invalid Subscription", "'lang' must be a string");

    if (langP->value.s[0] == 0)
    {
      ldError(400, LD_ERROR_BAD_REQUEST_DATA, "Invalid Subscription", "'lang' must not be empty");
      return false;
    }
  }

  //
  // localOnly, splitEntities (§ 5.2.6.5.2): booleans
  //
  if ((localOnlyP != NULL) && (localOnlyP->type != CorBoolean))
  {
    ldError(400, LD_ERROR_BAD_REQUEST_DATA, "Invalid Subscription", "'localOnly' must be a boolean");
    return false;
  }
  if ((splitEntitiesP != NULL) && (splitEntitiesP->type != CorBoolean))
  {
    ldError(400, LD_ERROR_BAD_REQUEST_DATA, "Invalid Subscription", "'splitEntities' must be a boolean");
    return false;
  }

  //
  // temporalQ (§ 5.2.6.5.2): "to be used only in Context Source Registration Subscriptions"
  //
  if (temporalQP != NULL)
  {
    if ((op != LdOpCreateCsourceSubscription) && (op != LdOpUpdateCsourceSubscription))
    {
      ldError(400, LD_ERROR_BAD_REQUEST_DATA, "Invalid Subscription", "'temporalQ' is for a Context Source Registration Subscription only (§ 5.2.6.5.2)");
      return false;
    }

    if (temporalQCheck(temporalQP) == false)
      return false;
  }

  //
  // "subscriptionName" must be string
  //
  if (nameP != NULL)
  {
    STRING_CHECK(nameP, "Invalid Subscription", "'subscriptionName' must be a string");
  }

  //
  // "description" must be string
  //
  if (descriptionP != NULL)
  {
    STRING_CHECK(descriptionP, "Invalid Subscription", "'description' must be a string");
  }

  COR_LIB_T(LdTCheckSub, "Subscription payload valid");
  return true;
}
