//
// FILE            ldGeoRelParse.c
//
// AUTHOR          Ken Zangelin
//
// Copyright 2026 Seamware
// SPDX-License-Identifier: Apache-2.0
// 
//
#include <math.h>                                        // isfinite
#include <stdbool.h>                                     // bool
#include <stdlib.h>                                      // strtod
#include <string.h>                                      // strcmp, strncmp, strchr

#include "corAlloc/CorAlloc.h"                         // corAlloc
#include "corAlloc/corAlloc.h"                         // corAlloc

#include "corNgsild/LdProblem.h"                          // LD_ERROR_BAD_REQUEST_DATA
#include "corNgsild/ldError.h"                            // ldError
#include "corNgsild/LdGeoRel.h"                          // Own interface



// -----------------------------------------------------------------------------
//
// positiveNumber - the distance of a georel: TS 104-175 § 7.2.4's PositiveNumber, into *valueP
//
// IETF RFC 8259 § 6 Number without the minus: int [frac] [exp] - int "0" or a digit 1-9 and more digits, frac
// "." and one digit or more, exp "e"/"E", an optional sign and one digit or more. The whole of the len chars,
// nothing after it. Then not 0 (§ 7.2.4: "excluding the number 0"), and finite (1e999 is no distance).
// strtod alone took "nan", "inf", " 5", "0x10", "+5" and "10m" (the "m" left over).
//
static bool positiveNumber(const char* s, int len, double* valueP)
{
  int i = 0;

  if ((i < len) && (s[i] == '0'))
    i++;
  else if ((i < len) && (s[i] >= '1') && (s[i] <= '9'))
  {
    while ((i < len) && (s[i] >= '0') && (s[i] <= '9'))
      i++;
  }
  else
    return false;

  if ((i < len) && (s[i] == '.'))
  {
    int start = ++i;
    while ((i < len) && (s[i] >= '0') && (s[i] <= '9'))
      i++;
    if (i == start)
      return false;
  }

  if ((i < len) && ((s[i] == 'e') || (s[i] == 'E')))
  {
    i++;
    if ((i < len) && ((s[i] == '+') || (s[i] == '-')))
      i++;

    int start = i;
    while ((i < len) && (s[i] >= '0') && (s[i] <= '9'))
      i++;
    if (i == start)
      return false;
  }

  if (i != len)
    return false;

  *valueP = strtod(s, NULL);                     // the grammar checked: strtod reads exactly those chars

  return isfinite(*valueP) && (*valueP > 0);
}



// -----------------------------------------------------------------------------
//
// ldGeoRelParse - parse a georel string like "near;maxDistance==1000"
//
// Format: <rel>[;<modifier>]
// Where <rel> is one of: near, within, contains, overlaps, intersects, equals, disjoint
// And <modifier> is: maxDistance==<number> or minDistance==<number>
//
LdGeoRel* ldGeoRelParse(const char* georelStr, CorAlloc* faP)
{
  if (georelStr == NULL || georelStr[0] == 0)
  {
    ldError(400, LD_ERROR_BAD_REQUEST_DATA, "Invalid geo-query", "georel value is empty");
    return NULL;
  }

  LdGeoRel* geoRelP = (LdGeoRel*) corAlloc(faP, sizeof(LdGeoRel));

  geoRelP->maxDistance = -1;
  geoRelP->minDistance = -1;

  // Find the semicolon separator (if any)
  const char* semi = strchr(georelStr, ';');
  int relLen = (semi != NULL) ? (int)(semi - georelStr) : (int) strlen(georelStr);

  if      (relLen == 4  && strncmp(georelStr, "near",       4)  == 0)  geoRelP->rel = LdGeoNear;
  else if (relLen == 6  && strncmp(georelStr, "within",     6)  == 0)  geoRelP->rel = LdGeoWithin;
  else if (relLen == 8  && strncmp(georelStr, "contains",   8)  == 0)  geoRelP->rel = LdGeoContains;
  else if (relLen == 8  && strncmp(georelStr, "overlaps",   8)  == 0)  geoRelP->rel = LdGeoOverlaps;
  else if (relLen == 10 && strncmp(georelStr, "intersects", 10) == 0)  geoRelP->rel = LdGeoIntersects;
  else if (relLen == 6  && strncmp(georelStr, "equals",     6)  == 0)  geoRelP->rel = LdGeoEquals;
  else if (relLen == 8  && strncmp(georelStr, "disjoint",   8)  == 0)  geoRelP->rel = LdGeoDisjoint;
  else
  {
    ldError(400, LD_ERROR_BAD_REQUEST_DATA, "Invalid geo-query", "unknown georel: '%.*s'", relLen, georelStr);
    return NULL;
  }

  // Parse modifiers after the semicolon
  while (semi != NULL)
  {
    const char* mod = semi + 1;
    semi = strchr(mod, ';');

    int modLen = (semi != NULL) ? (int)(semi - mod) : (int) strlen(mod);

    if (modLen > 13 && strncmp(mod, "maxDistance==", 13) == 0)
    {
      if (positiveNumber(mod + 13, modLen - 13, &geoRelP->maxDistance) == false)
      {
        ldError(400, LD_ERROR_BAD_REQUEST_DATA, "Invalid geo-query", "the distance in georel is not a positive number (TS 104-175 § 7.2.4: not 0, no minus): '%.*s'", modLen - 13, mod + 13);
        return NULL;
      }
    }
    else if (modLen > 13 && strncmp(mod, "minDistance==", 13) == 0)
    {
      if (positiveNumber(mod + 13, modLen - 13, &geoRelP->minDistance) == false)
      {
        ldError(400, LD_ERROR_BAD_REQUEST_DATA, "Invalid geo-query", "the distance in georel is not a positive number (TS 104-175 § 7.2.4: not 0, no minus): '%.*s'", modLen - 13, mod + 13);
        return NULL;
      }
    }
    else
    {
      ldError(400, LD_ERROR_BAD_REQUEST_DATA, "Invalid geo-query", "unknown georel modifier: '%.*s'", modLen, mod);
      return NULL;
    }
  }

  // 'near' requires at least one distance modifier
  if (geoRelP->rel == LdGeoNear && geoRelP->maxDistance < 0 && geoRelP->minDistance < 0)
  {
    ldError(400, LD_ERROR_BAD_REQUEST_DATA, "Invalid geo-query", "georel 'near' requires maxDistance or minDistance");
    return NULL;
  }

  // Distance modifiers only valid with 'near'
  if (geoRelP->rel != LdGeoNear && (geoRelP->maxDistance >= 0 || geoRelP->minDistance >= 0))
  {
    ldError(400, LD_ERROR_BAD_REQUEST_DATA, "Invalid geo-query", "maxDistance/minDistance only valid with georel 'near'");
    return NULL;
  }

  return geoRelP;
}
