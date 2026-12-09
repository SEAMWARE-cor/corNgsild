//
// FILE            ldTemporalValue.c
//
// AUTHOR          Ken Zangelin
//
// Copyright 2026 Seamware
// SPDX-License-Identifier: Apache-2.0
//
#include <ctype.h>                                       // isdigit
#include <stdbool.h>                                     // bool
#include <stdint.h>                                      // int64_t
#include <string.h>                                      // strcmp, strlen, memcpy, strcpy
#include <time.h>                                        // struct tm, timegm

#include "corBase/corTimeIso.h"                          // corTimeIso
#include "corTree/CorNode.h"                             // CorNode

#include "corNgsild/CorTerm.h"                           // CorTerm*
#include "corNgsild/ldTermId.h"                          // ldTermId
#include "corNgsild/ldCheckDateTime.h"                   // ldCheckDateTime, ldIsoToNanoseconds
#include "corNgsild/ldTemporalValue.h"                   // Own interface



// -----------------------------------------------------------------------------
//
// ldTemporalForm -
//
LdTemporalForm ldTemporalForm(CorNode* keyP)
{
  switch (ldTermId(keyP))
  {
  case CorTermDateTimeValue:  return LdTemporalDateTime;
  case CorTermDateValue:      return LdTemporalDate;
  case CorTermTimeValue:      return LdTemporalTime;
  default:                    return LdTemporalNone;
  }
}



// -----------------------------------------------------------------------------
//
// ldTemporalFormFromStore -
//
LdTemporalForm ldTemporalFormFromStore(CorNode* formP)
{
  if ((formP == NULL) || (formP->type != CorString))
    return LdTemporalDateTime;

  if (strcmp(formP->value.s, "Date") == 0)  return LdTemporalDate;
  if (strcmp(formP->value.s, "Time") == 0)  return LdTemporalTime;

  return LdTemporalDateTime;
}



// -----------------------------------------------------------------------------
//
// dateValid - YYYY-MM-DD, a real day of a real month
//
static bool dateValid(const char* s)
{
  if (strlen(s) != 10)
    return false;

  for (int ix = 0; ix < 10; ix++)
  {
    if ((ix == 4) || (ix == 7))
    {
      if (s[ix] != '-')
        return false;
    }
    else if (!isdigit((unsigned char) s[ix]))
      return false;
  }

  int month = (s[5] - '0') * 10 + (s[6] - '0');
  int day   = (s[8] - '0') * 10 + (s[9] - '0');
  int year  = (s[0] - '0') * 1000 + (s[1] - '0') * 100 + (s[2] - '0') * 10 + (s[3] - '0');

  static const int daysV[] = { 31, 28, 31, 30, 31, 30, 31, 31, 30, 31, 30, 31 };

  if ((month < 1) || (month > 12) || (day < 1))
    return false;

  bool leap = ((year % 4 == 0) && (year % 100 != 0)) || (year % 400 == 0);
  int  max  = daysV[month - 1] + (((month == 2) && leap) ? 1 : 0);

  return day <= max;
}



// -----------------------------------------------------------------------------
//
// ldTemporalValueParse -
//
bool ldTemporalValueParse(LdTemporalForm form, const char* text, int64_t* nsP)
{
  if (text == NULL)
    return false;

  switch (form)
  {
  case LdTemporalDateTime:
    if (ldCheckDateTime(text, NULL) == false)
      return false;
    *nsP = ldIsoToNanoseconds(text);
    return true;

  case LdTemporalDate:
    if (dateValid(text) == false)
      return false;
    *nsP = ldIsoToNanoseconds(text);
    return true;

  case LdTemporalTime:
    {
      //
      // A time of day is the DateTime of the epoch's first day at that time: the same checks, the same offsets.
      // An offset can push it into the day before or after - modulo a day, it is the time of day in UTC.
      //
      size_t len = strlen(text);
      char   dateTime[64];

      if ((len < 8) || (len > sizeof(dateTime) - 12))
        return false;

      memcpy(dateTime, "1970-01-01T", 11);
      strcpy(&dateTime[11], text);

      if (ldCheckDateTime(dateTime, NULL) == false)
        return false;

      const int64_t nsPerDay = 86400LL * 1000000000LL;
      int64_t       ns       = ldIsoToNanoseconds(dateTime) % nsPerDay;

      *nsP = (ns < 0) ? ns + nsPerDay : ns;
      return true;
    }

  default:
    return false;
  }
}



// -----------------------------------------------------------------------------
//
// ldTemporalValueRender -
//
void ldTemporalValueRender(LdTemporalForm form, int64_t ns, char* buf)
{
  extern bool ldTimestampHighPrecision;            // § 5.2.2.4: 6 fractional digits by default, 9 with -hp

  char iso[40];

  corTimeIso(ns, ldTimestampHighPrecision ? 9 : 6, true, iso);

  if (form == LdTemporalDate)
  {
    memcpy(buf, iso, 10);                          // YYYY-MM-DD
    buf[10] = 0;
  }
  else if (form == LdTemporalTime)
    strcpy(buf, &iso[11]);                         // hh:mm:ss[.f]Z
  else
    strcpy(buf, iso);
}



// -----------------------------------------------------------------------------
//
// ldTemporalKeyName -
//
const char* ldTemporalKeyName(LdTemporalForm form)
{
  switch (form)
  {
  case LdTemporalDate:  return "dateValue";
  case LdTemporalTime:  return "timeValue";
  default:              return "dateTimeValue";
  }
}



// -----------------------------------------------------------------------------
//
// ldTemporalPreviousKeyName -
//
const char* ldTemporalPreviousKeyName(LdTemporalForm form)
{
  switch (form)
  {
  case LdTemporalDate:  return "previousDateValue";
  case LdTemporalTime:  return "previousTimeValue";
  default:              return "previousDateTimeValue";
  }
}



// -----------------------------------------------------------------------------
//
// ldTemporalFormName -
//
const char* ldTemporalFormName(LdTemporalForm form)
{
  switch (form)
  {
  case LdTemporalDate:  return "Date";
  case LdTemporalTime:  return "Time";
  default:              return NULL;
  }
}
