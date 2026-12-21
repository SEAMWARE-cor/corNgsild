#ifndef CORNGSILD_LD_NAME_CONTENT_CHECK_H_
#define CORNGSILD_LD_NAME_CONTENT_CHECK_H_

//
// FILE            ldNameContentCheck.h
//
// AUTHOR          Ken Zangelin
//
// Copyright 2026 Seamware
// SPDX-License-Identifier: Apache-2.0
//
// § 5.2.2.3 / § 5.2.2.5 — name + content validation, applied to the raw
// payload BEFORE JSON-LD expansion. Post-expansion the names are full
// IRIs governed by URI rules.
//
// Both clauses are SHOULD-level in the spec; we choose to reject for
// defense-in-depth (script-injection containment).
//
//   § 5.2.2.3 — names (Type / Property / Relationship) match
//             unicodeLetter (unicodeLetter | unicodeNumber | "_")*
//             with optional "prefix:name" form.
//
//   § 5.2.2.5 — string Property values shall not contain any of:
//             <  >  "  '  =  ;  (  )
//
#include <stdbool.h>                                     // bool

#include "corTree/CorNode.h"                             // CorNode



// -----------------------------------------------------------------------------
//
// ldIsValidName - true if `name` matches the § 5.2.2.3 grammar.
//
// 1. a URI (ldUriValid) is a long name and is accepted; 2. else a short
// name must match the grammar (':'-separated segments, each a name);
// 3. else it is invalid.
//
extern bool ldIsValidName(const char* name);


#endif  // CORNGSILD_LD_NAME_CONTENT_CHECK_H_
