#ifndef CORNGSILD_LD_GEOPROPERTY_ANY_H_
#define CORNGSILD_LD_GEOPROPERTY_ANY_H_

//
// FILE            ldGeopropertyAny.h
//
// AUTHOR          Ken Zangelin
//
// Copyright 2026 Seamware
// SPDX-License-Identifier: Apache-2.0
//
#include <stdbool.h>                                    // bool
#include <stddef.h>                                     // NULL



// -----------------------------------------------------------------------------
//
// ldGeopropertyAny - is this geoproperty "*" - a geo-query on ANY GeoProperty of the entity?
//
// An extension of the broker's (the spec's geoproperty names one Attribute, location by default): an entity matches
// when one of its GeoProperties does. "*" is no name (§ 5.2.2.3's grammar has no '*'), so it never meets an
// Attribute's, and it is never expanded.
//
static inline bool ldGeopropertyAny(const char* geoproperty)
{
  return (geoproperty != NULL) && (geoproperty[0] == '*') && (geoproperty[1] == 0);
}

#endif  // CORNGSILD_LD_GEOPROPERTY_ANY_H_
