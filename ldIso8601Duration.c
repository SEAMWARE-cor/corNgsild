//
// FILE            ldIso8601Duration.c
//
// AUTHOR          Ken Zangelin
//
// Copyright 2026 Seamware
// SPDX-License-Identifier: Apache-2.0
//
// ISO 8601 duration parser — see header.
//
#include <ctype.h>                                       // isdigit
#include <stdbool.h>                                     // bool
#include <stdint.h>                                      // int64_t
#include <stdlib.h>                                      // strtod

#include "corNgsild/ldIso8601Duration.h"                  // Own interface


//
// readNumber - parse a non-negative number (integer or decimal) at *sP
//
// Advances *sP past the number on success. Returns -1 if there is no number: digits, with at most one '.' among them -
// strtod takes more than that (hexadecimal, exponents), so what it read must be just the digits.
//
static double readNumber(const char** sP)
{
  const char* p    = *sP;
  char*       endP = NULL;

  while (isdigit((unsigned char) *p))
    ++p;
  if (*p == '.')
    ++p;
  while (isdigit((unsigned char) *p))
    ++p;

  if (p == *sP)
    return -1.0;

  double v = strtod(*sP, &endP);
  if (endP != p)
    return -1.0;

  *sP = p;
  return v;
}



// -----------------------------------------------------------------------------
//
// ldIso8601DurationParseNs - see header
//
int64_t ldIso8601DurationParseNs(const char* s)
{
  if (s == NULL || *s != 'P') return -1;
  ++s;

  // 1Y = 365d, 1Mo = 30d - calendar imprecision is fine for expiry math.
  static const int64_t NS_PER_S = 1000000000LL;
  static const struct
  {
    char    unit;
    bool    time;      // after the 'T'
    int64_t ns;
  } unitV[] =          // the order they come in, each at most once
  {
    { 'Y', false, 365LL * 86400LL * NS_PER_S },
    { 'M', false, 30LL  * 86400LL * NS_PER_S },
    { 'W', false, 7LL   * 86400LL * NS_PER_S },
    { 'D', false, 86400LL * NS_PER_S         },
    { 'H', true,  3600LL  * NS_PER_S         },
    { 'M', true,  60LL    * NS_PER_S         },
    { 'S', true,  NS_PER_S                   }
  };
  int     units  = sizeof(unitV) / sizeof(unitV[0]);
  int     ix     = 0;
  bool    inTime = false;
  int64_t total  = 0;

  while (*s != 0)
  {
    if (*s == 'T')
    {
      if (inTime)
        return -1;
      inTime = true;
      ++s;             // a number follows - also at the end of the string, where there is none
    }

    double n = readNumber(&s);
    if (n < 0) return -1;

    while ((ix < units) && ((unitV[ix].unit != *s) || (unitV[ix].time != inTime)))
      ++ix;
    if (ix == units) return -1;    // no unit, an unknown one, or one that is out of order

    double ns = n * (double) unitV[ix].ns;
    if (ns >= (double) (INT64_MAX - total))
      return -1;       // more than an int64 holds

    total += (int64_t) ns;
    ++ix;
    ++s;
  }

  return (total > 0) ? total : -1;
}
