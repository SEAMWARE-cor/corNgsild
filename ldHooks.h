#ifndef CORNGSILD_LDHOOKS_H_
#define CORNGSILD_LDHOOKS_H_

//
// FILE            ldHooks.h
//
// AUTHOR          Ken Zangelin
//
// Copyright 2026 Seamware
// SPDX-License-Identifier: Apache-2.0
// 
//
#include <stdbool.h>                                     // bool

#include "corTree/CorNode.h"                             // CorNode



// -----------------------------------------------------------------------------
//
// ldHooksRegister - register all NGSI-LD hooks with corRest
//
// Registers requestStart, parse, render, and param hooks.
// Called from ldInit().
//
extern void ldHooksRegister(void);



// -----------------------------------------------------------------------------
//
// corNgsildFallbackRelease - free the per-thread fallback's deferred queues
//
// For threads that are not corRest's (bridge plugins): see ldHooks.c.
//
extern void corNgsildFallbackRelease(void);



// -----------------------------------------------------------------------------
//
// ldAcceptPrecondition - § 6.2.2 Accept-header content-negotiation precondition
//
// Call from the pre-service hook, before the service routine. Returns true when
// the Accept header is acceptable; on an unacceptable Accept it sets a 406 (with
// the available-representations list) and returns false, so the caller aborts
// dispatch and the operation is never performed (no write side effect).
//
extern bool ldAcceptPrecondition(void);



// -----------------------------------------------------------------------------
//
// ldRawInputCheck - the raw tree's structural checks, before expansion: no duplicate member, and (checkEmpty)
// no empty array outside a JsonProperty's json and an @context (an empty object is for the field's own checks)
//
// The request hook runs it on every body; coraine-import on every record of its stream, so the two refuse
// the same data. Returns false with the 400 set (ldError).
//
extern bool ldRawInputCheck(CorNode* nodeP, bool checkEmpty);

#endif  // CORNGSILD_LDHOOKS_H_
