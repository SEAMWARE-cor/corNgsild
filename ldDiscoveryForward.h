#ifndef CORNGSILD_LD_DISCOVERY_FORWARD_H_
#define CORNGSILD_LD_DISCOVERY_FORWARD_H_
//
// FILE            ldDiscoveryForward.h
//
// AUTHOR          Ken Zangelin
//
// Copyright 2026 Seamware
// SPDX-License-Identifier: Apache-2.0
//
#include <stdbool.h>
#include "corTree/CorNode.h"
#include "corNgsild/LdRegCacheStruct.h"

//
// ldDiscoveryShouldForward - true if the current request's hop budget
// still allows a subordinate hop.
//
extern bool ldDiscoveryShouldForward(void);


//
// Forward GET /types (resp. /attributes) to every CSR supporting the
// matching retrieve op and merge each response into the aggregation.
// Requests ?details=true from subordinates so the response carries
// full IRIs; the caller's own details / list shaping is decided later.
//
extern void ldDiscoveryForwardTypes(CorNode* agg, LdRegCache* cacheP, bool details, const char* ownAlias);
extern void ldDiscoveryForwardAttrs(CorNode* agg, LdRegCache* cacheP, bool details, const char* ownAlias);


//
// Forward GET /types/{type} (resp. /attributes/{attrId}). The outgoing URL
// carries `typeIri` (resp. `attrIri`) as its short name in the @context the
// source is asked in, or percent-encoded when it has none there. `typeShort`
// (resp. `attrShort`) - the name in the request's own @context - is not used.
//
extern void ldDiscoveryForwardType(CorNode* agg, LdRegCache* cacheP,
                                   const char* typeIri, const char* typeShort,
                                   const char* ownAlias);
extern void ldDiscoveryForwardAttr(CorNode* agg, LdRegCache* cacheP,
                                   const char* attrIri, const char* attrShort,
                                   const char* ownAlias);

#endif
