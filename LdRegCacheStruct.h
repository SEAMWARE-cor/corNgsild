#ifndef CORNGSILD_LDREGCACHE_H_
#define CORNGSILD_LDREGCACHE_H_

//
// FILE            LdRegCacheStruct.h
//
// AUTHOR          Ken Zangelin
//
// Copyright 2026 Seamware
// SPDX-License-Identifier: Apache-2.0
//
// Per-tenant Context Source Registration cache (NGSI-LD § 12.2 / § 12.3).
//
// Mirrors the LdSubCache shape: a linked list of LdRegCacheItem, one per
// registration, each holding the raw CorNode tree (used for rendering on
// GET) plus pre-parsed shortcuts used to match registrations against
// incoming Discovery (§ 12.3.3) and — later — distributed-dispatch
// requests (§ 9).
//
// The raw CorNode tree is in @context-expanded form (as stored in DB).
// Pre-parsed fields exist to avoid re-parsing on every request.
//
// First cut covers CRUD and Discovery. Mode-specific conflict checks
// (exclusive / redirect / auxiliary, § 12.2.2.4) are done by walking the
// itemList. The dispatcher itself (5.5.13, 5.7.x) is a separate later
// feature — this cache is the data substrate it will consume.
//
#include <regex.h>                                     // regex_t
#include <stdbool.h>                                   // bool
#include <stdint.h>                                    // uint64_t
#include <pthread.h>                                   // pthread_rwlock_t

#include "corAlloc/CorAlloc.h"                         // CorAlloc
#include "corTree/CorNode.h"                           // CorNode

#include "corNgsild/LdOp.h"                             // LdOp
#include "corNgsild/LdGeoRel.h"                         // LdGeoRel



// -----------------------------------------------------------------------------
//
// LdRegMode - distributed-operation modes (§ 9.3 / § 5.2.6.5.3 mode field)
//
typedef enum LdRegMode
{
  LdRegModeInclusive = 0,    // default — broker holds local data + distributes
  LdRegModeExclusive,        // single external location, no overlap
  LdRegModeRedirect,         // external location, multiple overlaps allowed
  LdRegModeAuxiliary         // external supplements local data; retrieve-only ops
} LdRegMode;



// -----------------------------------------------------------------------------
//
// LdRegIdPattern - compiled regex for entity ID pattern matching
//
typedef struct LdRegIdPattern
{
  regex_t                regex;
  const char*            source;  // raw pattern string, borrowed from regTree
  struct LdRegIdPattern* next;
} LdRegIdPattern;



// -----------------------------------------------------------------------------
//
// LdRegEntityInfo - pre-parsed EntityInfo (§ 5.2.6.6.2)
//
// The entityInfoV linked list comes from one RegistrationInfo.entities[]
// (§ 5.2.6.6.5).  Each entry has a mandatory `type` (multi-type allowed via
// JSON array — flattened into multiple LdRegEntityInfo entries here),
// plus optional `id` (URI) or `idPattern` (regex).
//
typedef struct LdRegEntityInfo
{
  char*                       type;          // expanded IRI (borrowed from regTree)
  char*                       id;            // exact URI (borrowed; NULL if absent)
  LdRegIdPattern*             idPatternList; // compiled idPatterns (NULL if absent)
  struct LdRegEntityInfo*     next;
} LdRegEntityInfo;



// -----------------------------------------------------------------------------
//
// LdRegInfo - pre-parsed RegistrationInfo (§ 5.2.6.6.5)
//
// One LdRegInfo per element of the registration's information[] array.
// At least one of entityInfoV / attributeNamesV is required by spec.
//
// attributeNamesV is the single, type-agnostic attribute-name list of the new
// API (the deprecated propertyNames / relationshipNames split is merged into it
// on input — the property/relationship partition carried no information the
// broker uses for matching or forwarding).
//
typedef struct LdRegInfo
{
  LdRegEntityInfo*       entityInfoV;        // linked list of EntityInfo entries
  char**                 attributeNamesV;    // NULL-term expanded IRIs (NULL = none / wildcard)
  struct LdRegInfo*      next;
} LdRegInfo;



// -----------------------------------------------------------------------------
//
// LdRegCacheItem - single cached Context Source Registration
//
typedef struct LdRegCacheItem
{
  char*                  regId;              // registration ID (malloc'd copy)
  CorNode*               regTree;            // full registration tree, expanded URIs
                                             // (corTreeClone'd, malloc allocator)

  // Pre-parsed matching shortcuts
  LdRegInfo*             infoV;              // linked list of RegistrationInfo entries
  LdRegMode              mode;               // inclusive / exclusive / redirect / auxiliary
  uint64_t               operationsMask;     // OR of supported LdOp bits (§ 9.2 Table 9.2-1/2).
                                             // When the registration omits operations[] the
                                             // parser pre-seeds LD_OP_GROUP_FEDERATION so match
                                             // time is a single AND with no defaulting.

  // Borrowed pointers into regTree
  char*                  endpoint;           // dereferenceable URI of the context source
  char*                  csourceAlias;       // loop-detection pseudonym (NULL if absent) —
                                             // points to regTree when client-supplied,
                                             // or to probedAlias when learned via probe.
  char*                  probedAlias;        // strdup'd alias from /info/sourceIdentity
                                             // probe; owned by the item (free on release).
                                             // NULL if not probed or probe failed.
  char*                  tenant;             // § 5.2.6.5.3 tenant rewrite — forwarded requests get
                                             // NGSILD-Tenant: <tenant> (NULL = keep sender's tenant)

  // contextSourceInfo (§ 5.2.6.6.4) — arbitrary KV pairs added to every
  // forwarded request's HTTP headers. Use cases: API keys, auth
  // tokens, Accept overrides. Interleaved key/value pairs in a
  // NULL-terminated char* array (kv[0]=key, kv[1]=val, kv[2]=key, ...).
  char**                 contextSourceInfoKV;

  // Lazy-loaded CorLdContext* for forwarding TO this CSR. Sourced (in
  // order) from contextSourceInfo.jsonldContext (the CSR's declared
  // "talk to me with this context"), the CSR's own top-level @context,
  // or NULL if neither — the caller then falls back to the request's
  // context or core. Materialised on first use via corLdContextFromUrl,
  // re-used for every subsequent forward to this CSR. NULL until first
  // use (lazy) or when no @context source is available.
  struct CorLdContext*    forwardCtxP;

  // scope (§ 5.2.6.5.3) — scopes (or scope patterns, § 5.2.7) this Context
  // Source covers. NULL-terminated string array. NULL means wildcard
  // (CSR matches regardless of entity scope).
  char**                 scopeV;

  // Geo coverage (§ 5.2.6.5.3). CorNode pointers into regTree, borrowed. All
  // three are full GeoJSON Geometry objects with "type" and "coordinates".
  // Match-time filtering is performed in the dispatch loop via the
  // registered db.geoMatchFunc (shared plugin GEOS) — corNgsild has no
  // direct GEOS dependency, it routes through that function pointer.
  CorNode*               locationP;           // where the source has Entities
  CorNode*               observationSpaceP;   // union of observationSpaces (§ 5.2.6.5.3)
  CorNode*               operationSpaceP;     // union of operationSpaces (§ 5.2.6.5.3)

  // management.timeout (§ 5.2.6.6.6) — max ms before a forwarded request is
  // assumed failed. 0 = plugin default (no per-CSR override).
  int                    timeoutMs;
  int                    cooldownMs;         // management.cooldown (§ 5.2.6.6.6) in ms; 0 = no cooldown
  bool                   localOnly;          // management.localOnly (§ 5.2.6.6.6, § 8.6): every forward asks local scope

  // Expiration
  uint64_t               expiresAt;          // epoch nanoseconds (0 = never)

  // Distributed-op counters (§ 5.2.6.5.3, read-only members: ldRegCountersInject renders them) - counted in memory,
  // from the values stored with the registration; written to the database by ldRegStatsFlush (the deltas since
  // lastFlushed*), as a subscription's are; a PATCH carries them over (ldRegRunStateCarry)
  int                    timesSent;
  int                    timesFailed;
  int                    lastFlushedSent;     // timesSent / timesFailed as last written to the database
  int                    lastFlushedFailed;
  uint64_t               lastFlushedSuccess;  // lastSuccess / lastFailure as last written
  uint64_t               lastFlushedFailure;
  uint64_t               lastSuccess;        // epoch nanoseconds
  uint64_t               lastFailure;        // epoch nanoseconds
  uint64_t               modifiedAt;         // the registration's modifiedAt, epoch ns (0: none) - a failure before it (a PATCH since) runs no cooldown

  // Concurrency refcount (§ ldRegCache locking). A reader pins matched items
  // (atomic ++) under the rdlock, then forwards LOCK-FREE (forwards are slow —
  // we must not hold the cache lock across them) and unpins (atomic --) via
  // ldRegCacheMatchRelease. A writer deleting/replacing a pinned item can't
  // free it: it sets `retired` and moves it to LdRegCache.retiredList; the item
  // is freed by a later writer's reap once refCount falls back to 0. Only
  // writers free (under the wrlock) — readers only ever atomic-decrement.
  int                    refCount;
  bool                   retired;

  struct LdRegCacheItem* next;               // linked list chain (also chains
                                             // retiredList once unlinked)
} LdRegCacheItem;



// -----------------------------------------------------------------------------
//
// LdCsrGeoMatchFunc - geoQ ↔ CSR geo-coverage match callback
//
// Used by CSR Discovery (§ 12.3.3.4) and DistOp dispatch (§ 9) to
// filter the cache by overlap with the request's geoQ. The implementation
// lives in the broker (uses GEOS via the shared plugin code); corNgsild
// only carries the function pointer.
//
// `csrGeoP` is the CSR's stored geo node — `location`, `observationSpace`,
// or `operationSpace`. NULL means the CSR didn't declare that field;
// implementations should return true (do not filter the CSR out).
//
typedef bool (*LdCsrGeoMatchFunc)(CorNode* csrGeoP, LdGeoRel* geoRel, const char* geometry, const char* coordinates);



//
// LdRegCache - per-tenant Context Source Registration cache
//
typedef struct LdRegCache
{
  LdRegCacheItem*        itemList;           // linked list head
  LdRegCacheItem*        last;               // tail (O(1) append)
  LdRegCacheItem*        retiredList;        // unlinked-but-still-pinned items
                                             // awaiting reap (refCount → 0)
  LdCsrGeoMatchFunc      csrGeoMatchFunc;    // registered by broker; NULL = skip geo check
  CorAlloc               alloc;              // persistent allocator for parsed shortcuts
  char                   allocBuf[1024];     // initial allocation buffer

  // Concurrency: the cache is shared per-tenant and read by the (hot) match
  // paths on every entity write/query while CSR CRUD mutates it. WRITERS
  // (reg POST/PATCH/DELETE service routines) take the wrlock; READERS (Lookup
  // + the MatchFor* walks) take the rdlock and hold it for as long as they use
  // the borrowed LdRegCacheItem pointers. Caller-held — the cache primitives
  // do NOT self-lock, so a read-modify-write (PATCH) is one atomic section.
  pthread_rwlock_t       lock;

  //
  // The subordinate subscriptions of the tenant (ldDistSub.c). Held while they are forwarded, for as long as the Context
  // Sources take - a write of a registration for writing, one of a subscription for reading. Nothing else waits for it.
  // Taken BEFORE 'lock'.
  //
  pthread_rwlock_t       subordinatesLock;
} LdRegCache;

#endif  // CORNGSILD_LDREGCACHE_H_
