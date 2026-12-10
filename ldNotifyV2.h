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
// attrsFormat of the same name). The NGSIv2 API plugin renders them: it installs the hook. With no hook, a
// subscription with one of these formats is refused (400), and one already stored (the plugin not loaded this
// run) notifies nothing: each notification is a failure, as one no receiver took.
//
// The entities come as the notification has them before an NGSI-LD format is applied (normalized, the names
// expanded); the hook returns the bodies to send - one for x-ngsiv2-normalized, -keyValues and -values
// (subscriptionId + data), one per entity for the two simplified formats (the entity alone) - with the headers
// each one carries (NGSIv2's Fiware-Service, Fiware-ServicePath, Ngsiv2-AttrsFormat). The bodies go as
// application/json, with none of NGSI-LD's headers (Link, NGSILD-Tenant, Ngsild-Attribute-Format).
//
// Built with COR_WITH_NGSIV2_FORMATS=1 (the default); 0 leaves the code out: the formats are unknown (400), and
// a hook installed is never called.
//
#include "corAlloc/CorAlloc.h"                           // CorAlloc
#include "corTree/CorNode.h"                             // CorNode

#include "corNgsild/LdSubCache.h"                        // LdSubCacheItem



// -----------------------------------------------------------------------------
//
// LdNotifyBody - one notification to send: its body and the headers it carries
//
typedef struct LdNotifyBody
{
  CorNode*     treeP;
  const char*  headerNameV[4];
  const char*  headerValueV[4];
  int          headerN;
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

#endif  // CORNGSILD_LDNOTIFYV2_H_
