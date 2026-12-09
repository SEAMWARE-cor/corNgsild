#ifndef CORNGSILD_LDTEMPORALVALUE_H_
#define CORNGSILD_LDTEMPORALVALUE_H_

//
// FILE            ldTemporalValue.h
//
// AUTHOR          Ken Zangelin
//
// Copyright 2026 Seamware
// SPDX-License-Identifier: Apache-2.0
//
#include <stdbool.h>                                     // bool
#include <stdint.h>                                      // int64_t

#include "corTree/CorNode.h"                             // CorNode



// -----------------------------------------------------------------------------
//
// LdTemporalForm - which time a user-defined TemporalProperty holds: its value key
//
//   dateTimeValue  an instant: nanoseconds since the epoch
//   dateValue      an instant too: its first, midnight UTC (as q reads a Date)
//   timeValue      a time of day: nanoseconds since midnight UTC - compared only against other times
//
// Stored as an int64 under "value"; a store keeps the form beside it in the member "@form" ("Date", "Time"),
// absent for a DateTime.
//
typedef enum LdTemporalForm
{
  LdTemporalNone = 0,
  LdTemporalDateTime,
  LdTemporalDate,
  LdTemporalTime
} LdTemporalForm;



// -----------------------------------------------------------------------------
//
// ldTemporalForm - the form of a value key (dateTimeValue, dateValue, timeValue); LdTemporalNone: none of them
//
extern LdTemporalForm ldTemporalForm(CorNode* keyP);



// -----------------------------------------------------------------------------
//
// ldTemporalFormFromStore - the form of a stored instance: its "@form" member (NULL: DateTime)
//
extern LdTemporalForm ldTemporalFormFromStore(CorNode* formP);



// -----------------------------------------------------------------------------
//
// ldTemporalValueParse - a time of the form, as text, to its int64; false: not a valid one
//
//   DateTime  YYYY-MM-DDThh:mm:ss[.f][Z|+-hh:mm]  (no zone: UTC)
//   Date      YYYY-MM-DD
//   Time      hh:mm:ss[.f][Z|+-hh:mm]             (no zone: UTC; an offset moves it, modulo a day)
//
extern bool ldTemporalValueParse(LdTemporalForm form, const char* text, int64_t* nsP);



// -----------------------------------------------------------------------------
//
// ldTemporalValueRender - the int64 of a form as text, in UTC, its fraction as observedAt's (6 digits, 9 with -hp,
// trailing zeros trimmed); buf: at least 32 bytes
//
extern void ldTemporalValueRender(LdTemporalForm form, int64_t ns, char* buf);



// -----------------------------------------------------------------------------
//
// ldTemporalKeyName / ldTemporalFormName - the value key of a form, and its "@form" in a store (NULL: DateTime)
//
extern const char* ldTemporalKeyName(LdTemporalForm form);
extern const char* ldTemporalPreviousKeyName(LdTemporalForm form);      // showChanges: previousDateTime, ...
extern const char* ldTemporalFormName(LdTemporalForm form);

#endif  // CORNGSILD_LDTEMPORALVALUE_H_
