#ifndef CORNGSILD_LDENTITYMATCH_H_
#define CORNGSILD_LDENTITYMATCH_H_

//
// FILE            ldEntityMatch.h
//
// AUTHOR          Ken Zangelin
//
// Copyright 2026 Seamware
// SPDX-License-Identifier: Apache-2.0
//
// Entity matching primitives — reusable by both entity queries and
// subscription matching.
//
#include <regex.h>                                    // regex_t
#include <stdbool.h>                                  // bool

#include "corAlloc/CorAlloc.h"                        // CorAlloc

#include "corTree/CorNode.h"                          // CorNode

#include "corNgsild/LdQ.h"                             // LdQNode
#include "corNgsild/LdScopeExpr.h"                     // LdScopeExpr
#include "corNgsild/LdTypeExpr.h"                      // LdTypeExpr
#include "corNgsild/LdEntitySelector.h"                // LdEntitySelector



// -----------------------------------------------------------------------------
//
// ldEntityMatchType - check if entity type matches a type selection expression
//
extern bool ldEntityMatchType(CorNode* typeP, LdTypeExpr* expr);



// -----------------------------------------------------------------------------
//
// ldEntityMatchTypePattern - does one of an entity's types (typeP, expanded: a string or an array) match a regular
// expression (an entities[] item's x-ngsiv2-typePattern, compiled REG_EXTENDED)?
//
// The expression sees the type as the client names it: compacted with the @context at contextUrl (a subscription's)
// and the core context; NULL: the core context alone - the names NGSIv2 shows. Like idPattern, it is not anchored.
// kaP holds a compact IRI built on the way (corLdCompact).
//
extern bool ldEntityMatchTypePattern(regex_t* reP, CorNode* typeP, const char* contextUrl, CorAlloc* kaP);



// -----------------------------------------------------------------------------
//
// ldEntityMatchScope - check if entity scope matches a scopeQ expression
//
extern bool ldEntityMatchScope(CorNode* scopeP, LdScopeExpr* expr);



// -----------------------------------------------------------------------------
//
// ldEntitySelectorsCompile - the idPatterns of n selectors compiled, for ldEntityMatchSelectors; false: one did not
// compile (ldEntitySelectorsRelease releases the ones that did)
//
extern bool ldEntitySelectorsCompile(LdEntitySelector* selV, int n);



// -----------------------------------------------------------------------------
//
// ldEntitySelectorsRelease - the compiled idPatterns of n selectors released
//
extern void ldEntitySelectorsRelease(LdEntitySelector* selV, int n);




// -----------------------------------------------------------------------------
//
// ldEntityMatchSelectors - does an entity (its id, its type node) match one of n selectors (compiled)?
//
extern bool ldEntityMatchSelectors(const char* entityId, CorNode* typeP, LdEntitySelector* selV, int n);



// -----------------------------------------------------------------------------
//
// LdQEntityFetchFunc - callback that resolves a Relationship target id
//
// Used by ldEntityMatchQ to evaluate § 7.2.3 LinkedEntityRelation
// sub-queries (q=rel{sub-q}) against the *target* of the Relationship.
// corNgsild stays free of db.* coupling — the broker passes a fetcher
// that wraps db.entityRetrieve (or a dist-op fallback). Returning
// non-zero / NULL means the target is unavailable; the linked sub-q
// then evaluates to false (linking entity is excluded from results).
//
typedef int (*LdQEntityFetchFunc)(const char* entityId, CorNode** entityPP, void* userData);



// -----------------------------------------------------------------------------
//
// ldEntityMatchQ - evaluate a q-filter expression tree against an entity
//
// Linked sub-queries (LdQLinkedNode) require a fetcher to resolve the
// Relationship target. ldEntityMatchQ wraps ldEntityMatchQEx with a
// NULL fetcher — Linked nodes evaluate to false in that mode.
//
extern bool ldEntityMatchQ  (CorNode* entityP, LdQNode* node);
extern bool ldEntityMatchQEx(CorNode* entityP, LdQNode* node,
                             LdQEntityFetchFunc fetcher, void* userData);

#endif  // CORNGSILD_LDENTITYMATCH_H_
