#ifndef CORNGSILD_LDENTITYSELECTOR_H_
#define CORNGSILD_LDENTITYSELECTOR_H_

//
// FILE            LdEntitySelector.h
//
// AUTHOR          Ken Zangelin
//
// Copyright 2026 Seamware
// SPDX-License-Identifier: Apache-2.0
//
// LdEntitySelector - one EntitySelector of a Query's entities (TS 104-175 § 5.2.6.6.3), as a query uses it
//
// A query of several selectors matches an entity that one of them matches (an OR); an entity matches a selector
// when it has one of its ids (or, without ids, an id its idPattern matches - id takes precedence over idPattern)
// and a type its type selection names. One selector is the URL's id/idPattern/type; several are kept as such
// (corNgsild.selectorV), and the stores OR them (DbQueryFilter.selectorV).
//
#include <regex.h>                                       // regex_t
#include <stdbool.h>                                     // bool

#include "corNgsild/LdTypeExpr.h"                        // LdTypeExpr



// -----------------------------------------------------------------------------
//
// LdEntitySelector -
//
typedef struct LdEntitySelector
{
  char**       idV;        // the selector's entity ids, NULL-terminated; NULL: none
  char*        idPattern;  // NULL: none - always NULL when the selector has ids (§ 5.2.6.6.3: id takes precedence)
  LdTypeExpr*  typeExpr;   // the type selection, expanded; NULL: any type ("*")

  regex_t      idRe;       // idPattern compiled - ldEntitySelectorsCompile, until ldEntitySelectorsRelease
  bool         idReOk;
} LdEntitySelector;

#endif  // CORNGSILD_LDENTITYSELECTOR_H_
