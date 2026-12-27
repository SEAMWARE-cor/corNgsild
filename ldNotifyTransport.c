//
// FILE            ldNotifyTransport.c
//
// AUTHOR          Ken Zangelin
//
// Copyright 2026 Seamware
// SPDX-License-Identifier: Apache-2.0
//
// Notification delivery to anything that is not HTTP - see header.
//
#include <stdbool.h>                                     // bool
#include <string.h>                                      // strncmp, strlen, memcpy
#include <strings.h>                                     // strcasecmp

#include "corBase/corLibLog.h"                           // COR_LIB_W
#include "corBase/corCoLoop.h"                           // corCoBlocking
#include "corBase/corUriPasswordMask.h"                  // corUriPasswordMask
#include "corAlloc/corAlloc.h"                           // corAlloc
#include "corTree/CorNode.h"                             // CorNode
#include "corTree/corTreeBuilder.h"                      // corTreeObject, corTreeString, corTreeChildAdd
#include "corTree/corTreeLookup.h"                       // corTreeLookup
#include "corJson/corJsonParse.h"                        // corJsonParse
#include "corJson/corJsonRender.h"                       // corJsonFastRender
#include "corJson/corJsonRenderSize.h"                   // corJsonFastRenderSize

#include "corRest/corRest.h"                             // corRest

#include "corNgsild/CorNgsild.h"                         // corNgsild
#include "corNgsild/ldTermId.h"                          // ldNodeRename
#include "corNgsild/ldNotifyTransport.h"                 // Own interface



// -----------------------------------------------------------------------------
//
// The application's hooks - set once at startup, read by every notifying thread after that
//
static LdNotifyTransportHas  transportHas  = NULL;
static LdNotifyTransportSend transportSend = NULL;
static LdNotifyTransportHas  messageHas    = NULL;   // a transport with message headers (Kafka)
static LdNotifyMessageSend   messageSend   = NULL;



// -----------------------------------------------------------------------------
//
// ldNotifyTransportSet -
//
void ldNotifyTransportSet(LdNotifyTransportHas hasFn, LdNotifyTransportSend sendFn)
{
  transportHas  = hasFn;
  transportSend = sendFn;
}



// -----------------------------------------------------------------------------
//
// ldNotifyMessageSet -
//
void ldNotifyMessageSet(LdNotifyTransportHas hasFn, LdNotifyMessageSend sendFn)
{
  messageHas  = hasFn;
  messageSend = sendFn;
}



// -----------------------------------------------------------------------------
//
// ldNotifyIsHttp -
//
bool ldNotifyIsHttp(const char* uri)
{
  if (uri == NULL)
    return false;

  return (strncmp(uri, "http://", 7) == 0) || (strncmp(uri, "https://", 8) == 0);
}



// -----------------------------------------------------------------------------
//
// ldNotifyTransportHas -
//
bool ldNotifyTransportHas(const char* uri)
{
  if ((uri == NULL) || (transportHas == NULL))
    return false;

  return transportHas(uri);
}



// -----------------------------------------------------------------------------
//
// metadataTree - what HTTP has as headers: the media type, the Link to the @context and receiverInfo, what the
//                subscriber asked to receive with every message
//
static CorNode* metadataTree(const char* contentType, const char* linkHeader, CorNode* receiverInfo)
{
  CorNode* metadata = corTreeObject(corRest.kallocP, "metadata");

  if (contentType != NULL)
    corTreeChildAdd(metadata, corTreeString(corRest.kallocP, "Content-Type", (char*) contentType));

  if (linkHeader != NULL)
    corTreeChildAdd(metadata, corTreeString(corRest.kallocP, "Link", (char*) linkHeader));

  if ((receiverInfo != NULL) && (receiverInfo->type == CorArray))
  {
    for (CorNode* kvP = receiverInfo->value.head; kvP != NULL; kvP = kvP->next)
    {
      if (kvP->type != CorObject)
        continue;

      CorNode* kP = corTreeLookup(kvP, "key");
      CorNode* vP = corTreeLookup(kvP, "value");

      if ((kP == NULL) || (kP->type != CorString) || (vP == NULL) || (vP->type != CorString))
        continue;

      corTreeChildAdd(metadata, corTreeString(corRest.kallocP, kP->value.s, vP->value.s));
    }
  }

  return metadata;
}



// -----------------------------------------------------------------------------
//
// envelope - the TS 104 243 message: { "metadata": {...}, "body": <the Notification> }
//
// Rendered into corRest.kalloc; NULL if the Notification does not parse back.
//
static char* envelope(const char* notifBodyJson, const char* contentType, const char* linkHeader, CorNode* receiverInfo)
{
  CorNode* root = corTreeObject(corRest.kallocP, NULL);

  corTreeChildAdd(root, metadataTree(contentType, linkHeader, receiverInfo));

  CorNode* bodyTree = corJsonParse(corRest.corJsonP, (char*) notifBodyJson);
  if (bodyTree == NULL)
    return NULL;

  ldNodeRename(bodyTree, (char*) "body");
  corTreeChildAdd(root, bodyTree);

  char* buf = (char*) corAlloc(&corRest.kalloc, corJsonFastRenderSize(root) + 1);
  corJsonFastRender(root, buf);

  return buf;
}



// -----------------------------------------------------------------------------
//
// TransportCall - one transportSend, as corCoBlocking hands it to another thread
//
typedef struct TransportCall
{
  const LdNotifyMessage* messageP;                       // not NULL: messageSend's, and the three below are not used
  const char* uri;
  const char* payload;
  const char* infoJson;
  bool        ok;
} TransportCall;

static void transportCall(void* arg)
{
  TransportCall* cP = (TransportCall*) arg;

  cP->ok = (cP->messageP != NULL) ? messageSend(cP->messageP) : transportSend(cP->uri, cP->payload, cP->infoJson);
}



// -----------------------------------------------------------------------------
//
// valueRender - an object or array as JSON text: the VALUE, not the member it is in its tree
//
static char* valueRender(CorNode* nodeP)
{
  CorNode value = *nodeP;

  value.name = NULL;
  value.next = NULL;

  char* buf = (char*) corAlloc(&corRest.kalloc, corJsonFastRenderSize(&value) + 1);
  corJsonFastRender(&value, buf);

  return buf;
}



// -----------------------------------------------------------------------------
//
// messageKey - notifierInfo's Kafka-Key, else (entityKey) the entity's id when the Notification has one entity - what
//              keeps an entity's notifications in order; NULL: none
//
static const char* messageKey(const char* body, CorNode* notifierInfo, bool entityKey)
{
  if ((notifierInfo != NULL) && (notifierInfo->type == CorArray))
  {
    for (CorNode* kvP = notifierInfo->value.head; kvP != NULL; kvP = kvP->next)
    {
      CorNode* kP = corTreeLookup(kvP, "key");
      CorNode* vP = corTreeLookup(kvP, "value");

      if ((kP != NULL) && (kP->type == CorString) && (vP != NULL) && (vP->type == CorString) && (strcasecmp(kP->value.s, "Kafka-Key") == 0))
        return vP->value.s;
    }
  }

  if (entityKey == false)
    return NULL;

  //
  // A copy: the parser writes in its input, and the body is still to be sent
  //
  size_t len  = strlen(body) + 1;
  char*  copy = (char*) corAlloc(&corRest.kalloc, len);

  memcpy(copy, body, len);

  CorNode* treeP = corJsonParse(corRest.corJsonP, copy);
  CorNode* dataP = ((treeP != NULL) && (treeP->type == CorObject)) ? corTreeLookup(treeP, "data") : NULL;

  if ((dataP == NULL) || (dataP->type != CorArray) || (dataP->value.head == NULL) || (dataP->value.head->next != NULL))
    return NULL;

  CorNode* entityP = dataP->value.head;
  CorNode* idP     = (entityP->type == CorObject) ? corTreeLookup(entityP, "id") : NULL;

  return ((idP != NULL) && (idP->type == CorString)) ? idP->value.s : NULL;
}



// -----------------------------------------------------------------------------
//
// blockingSend -
//
// The transport is the application's (a bridge plugin's MQTT client, say): it blocks in a library
// that knows nothing of the loop. In a coroutine of a loop it runs on a thread of its own and the
// coroutine waits - the post-response phase it belongs to may be one
//
static bool blockingSend(TransportCall* callP)
{
  CorRestState* savedP = corRestP;

  corCoBlocking(transportCall, callP);
  corRestP = savedP;

  return callP->ok;
}



// -----------------------------------------------------------------------------
//
// payloadDeliver - a payload, as it is, to the transport of the URI's scheme - notifierInfo its settings
//
static bool payloadDeliver(const char* uri, const char* payload, CorNode* notifierInfo)
{
  char*         infoJson = ((notifierInfo != NULL) && (notifierInfo->type == CorArray)) ? valueRender(notifierInfo) : NULL;
  TransportCall call     = { NULL, uri, payload, infoJson, false };

  return blockingSend(&call);
}



// -----------------------------------------------------------------------------
//
// messageDeliver - a Notification with its headers and its key, to a transport that has them
//
static bool messageDeliver(const char* uri, const char* body, const char* key, CorNode* headersP, CorNode* notifierInfo)
{
  LdNotifyMessage message;

  message.uri              = uri;
  message.body             = body;
  message.key              = key;
  message.headersJson      = (headersP != NULL) ? valueRender(headersP) : NULL;
  message.notifierInfoJson = ((notifierInfo != NULL) && (notifierInfo->type == CorArray)) ? valueRender(notifierInfo) : NULL;

  TransportCall call = { &message, NULL, NULL, NULL, false };

  return blockingSend(&call);
}



// -----------------------------------------------------------------------------
//
// ldNotifyTransportSend -
//
bool ldNotifyTransportSend(const char* uri,
                           const char* notifBodyJson,
                           const char* contentType,
                           const char* linkHeader,
                           CorNode*    receiverInfo,
                           CorNode*    notifierInfo)
{
  if ((messageHas != NULL) && (messageHas(uri) == true))
  {
    //
    // As over HTTP: a Link only when the @context is not in the body (ld+json, geo+json)
    //
    bool     ctxInBody = (contentType != NULL) && (strncmp(contentType, "application/json", sizeof("application/json") - 1) != 0);
    CorNode* headersP  = metadataTree(contentType, (ctxInBody == true) ? NULL : linkHeader, receiverInfo);

    if ((corNgsild.tenantName != NULL) && (corNgsild.tenantName[0] != 0))
      corTreeChildAdd(headersP, corTreeString(corRest.kallocP, "NGSILD-Tenant", (char*) corNgsild.tenantName));

    return messageDeliver(uri, notifBodyJson, messageKey(notifBodyJson, notifierInfo, true), headersP, notifierInfo);
  }

  if (transportSend == NULL)
  {
    char shown[1024];
    COR_LIB_W("notification to '%s': no transport for its scheme", corUriPasswordMask(uri, shown, sizeof(shown)));
    return false;
  }

  char* payload = envelope(notifBodyJson, contentType, linkHeader, receiverInfo);
  if (payload == NULL)
    return false;

  return payloadDeliver(uri, payload, notifierInfo);
}



// -----------------------------------------------------------------------------
//
// ldNotifyTransportSendBare -
//
bool ldNotifyTransportSendBare(const char* uri, const char* body, CorNode* notifierInfo, CorNode* headers, const char* key)
{
  if ((messageHas != NULL) && (messageHas(uri) == true))
    return messageDeliver(uri, body, (key != NULL) ? key : messageKey(body, notifierInfo, false), headers, notifierInfo);

  if (transportSend == NULL)
  {
    char shown[1024];
    COR_LIB_W("notification to '%s': no transport for its scheme", corUriPasswordMask(uri, shown, sizeof(shown)));
    return false;
  }

  return payloadDeliver(uri, body, notifierInfo);
}
