//
// FILE            ldCheckDateTimeTest.c
//
// AUTHOR          Ken Zangelin
//
// Copyright 2026 Seamware
// SPDX-License-Identifier: Apache-2.0
//
// DateTime: TS 104-175 § 5.2.2.4 - YYYY-MM-DDThh:mm:ssZ, one or more fractional digits after '.' or ','. More liberal than the
// clause, on purpose: no time zone is UTC, an offset +/-hh:mm is taken, and more than six fractional digits.
//
#include <stdint.h>                     // int64_t
#include <time.h>                       // struct tm, timegm

#include "testNgsild.A.h"               // test*

#include "corNgsild/ldCheckDateTime.h"  // Own interface



// -----------------------------------------------------------------------------
//
// valid - is s a DateTime? (a copy with not one byte to spare)
//
static bool valid(const char* s)
{
  char* p  = testExact(s);
  bool  ok = ldCheckDateTime(p, NULL);

  free(p);
  return ok;
}


COR_TEST(accepted)
{
  double seconds = 0;

  COR_CHECK(ldCheckDateTime("2026-12-28T10:20:30Z", &seconds));
  COR_CHECK(seconds == 1798453230.0);
  COR_CHECK(ldCheckDateTime("1969-12-31T23:59:59Z", &seconds));                 // -1: a DateTime as any other
  COR_CHECK(seconds == -1.0);

  COR_CHECK(valid("2026-12-28T10:20:30.5Z"));
  COR_CHECK(valid("2026-12-28T10:20:30,5Z"));                                  // "also a comma instead of a decimal point"
  COR_CHECK(valid("2026-12-28T10:20:30.123456Z"));
  COR_CHECK(valid("2026-12-28T10:20:30.123456789012Z"));
  COR_CHECK(valid("2026-12-28T10:20:30"));
  COR_CHECK(valid("2026-12-28T10:20:30+01:00"));
  COR_CHECK(valid("2026-12-28T10:20:30.5-11:30"));
  COR_CHECK(valid("2026-12-28T00:00:00Z"));
  COR_CHECK(valid("2026-12-28T23:59:60Z"));                                    // a leap second
}


COR_TEST(refused)
{
  static const char* badV[] =
  {
    "", "2026", "2026-12-28", "2026-12-28T10:20Z", "2026-12-28T10:20:3Z",      // "reduced representations are not permitted"
    "2026-12-28 10:20:30Z", "2026/12/28T10:20:30Z", "2026-12-28T10.20.30Z", "26-12-28T10:20:30Z   ",
    "2026-13-01T00:00:00Z", "2026-00-01T00:00:00Z", "2026-01-00T00:00:00Z", "2026-01-32T00:00:00Z", "2026-04-31T00:00:00Z",
    "2026-12-28T24:00:00Z", "2026-12-28T10:60:00Z", "2026-12-28T10:20:61Z",
    "2026-12-28T10:20:30.Z", "2026-12-28T10:20:30.", "2026-12-28T10:20:30Zx", "2026-12-28T10:20:30z", "2026-12-28T10:20:30.5x",
    "2026-12-28T10:20:30+", "2026-12-28T10:20:30+01", "2026-12-28T10:20:30-01:0",
    "x026-12-28T10:20:30Z", "2026-12-28T10:20:30ZZ"
  };

  for (unsigned int ix = 0; ix < sizeof(badV) / sizeof(badV[0]); ix++)
  {
    if (valid(badV[ix]) == true)
      printf("  accepted: '%s'\n", badV[ix]);
    COR_CHECK(valid(badV[ix]) == false);
  }
  COR_CHECK(ldCheckDateTime(NULL, NULL) == false);
}


COR_TEST(theOffset)
{
  static const char* badV[] =
  {
    "2026-12-28T10:20:30+garbage", "2026-12-28T10:20:30+01:00Z", "2026-12-28T10:20:30+01:000", "2026-12-28T10:20:30+0100  ",
    "2026-12-28T10:20:30+01-00", "2026-12-28T10:20:30-aa:bb", "2026-12-28T10:20:30+24:00", "2026-12-28T10:20:30+01:60",
    "2026-12-28T10:20:30+1:000", "2026-12-28T10:20:30++1:00"
  };

  for (unsigned int ix = 0; ix < sizeof(badV) / sizeof(badV[0]); ix++)
  {
    if (valid(badV[ix]) == true)
      printf("  accepted: '%s'\n", badV[ix]);
    COR_CHECK(valid(badV[ix]) == false);
  }
  COR_CHECK(valid("2026-12-28T10:20:30+23:59"));
  COR_CHECK(valid("2026-12-28T10:20:30-00:00"));
}


COR_TEST(daysOfTheMonths)
{
  static const int daysV[] = { 31, 28, 31, 30, 31, 30, 31, 31, 30, 31, 30, 31 };
  char             s[64];

  for (int month = 1; month <= 12; month++)
  {
    snprintf(s, sizeof(s), "2023-%02d-%02dT00:00:00Z", month, daysV[month - 1]);
    COR_CHECK(valid(s));
    snprintf(s, sizeof(s), "2023-%02d-%02dT00:00:00Z", month, daysV[month - 1] + 1);
    COR_CHECK(valid(s) == false);
  }
  COR_CHECK(valid("2024-02-29T00:00:00Z"));                                    // leap years
  COR_CHECK(valid("2000-02-29T00:00:00Z"));
  COR_CHECK(valid("1900-02-29T00:00:00Z") == false);
  COR_CHECK(valid("2024-02-30T00:00:00Z") == false);
}


COR_TEST(onlyWhatNanosecondsCanHold)
{
  COR_CHECK(valid("1677-12-31T23:59:59Z") == false);
  COR_CHECK(valid("1678-01-01T00:00:00Z"));
  COR_CHECK(valid("2261-12-31T23:59:59Z"));
  COR_CHECK(valid("2262-01-01T00:00:00Z") == false);
  COR_CHECK(valid("0000-01-01T00:00:00Z") == false);
  COR_CHECK(valid("9999-12-31T23:59:59Z") == false);

  COR_CHECK_INT(ldIsoToNanoseconds("1678-01-01T00:00:00Z"), -9214560000LL * 1000000000LL);
  COR_CHECK_INT(ldIsoToNanoseconds("2261-12-31T23:59:59Z"),  9214646399LL * 1000000000LL);
}


COR_TEST(nanoseconds)
{
  testRequest("/");
  COR_CHECK_INT(ldIsoToNanoseconds("1970-01-01T00:00:00Z"), 0);
  COR_CHECK_INT(ldIsoToNanoseconds("1970-01-01T00:00:01.5Z"), 1500000000LL);
  COR_CHECK_INT(ldIsoToNanoseconds("1970-01-01T00:00:01,000000001Z"), 1000000001LL);
  COR_CHECK_INT(ldIsoToNanoseconds("1969-12-31T23:59:59.25Z"), -750000000LL);
  COR_CHECK_INT(ldIsoToNanoseconds("1970-01-02"), 86400LL * 1000000000LL);     // a Date: its first instant
  COR_CHECK_INT(ldIsoToNanoseconds("1970-01-01T01:00:00+01:00"), 0);
  COR_CHECK_INT(ldIsoToNanoseconds("1970-01-01T00:00:00-01:30"), 5400LL * 1000000000LL);
  COR_CHECK_INT(ldIsoToNanoseconds("1970-01-01T01:00:00.5+0100"), 500000000LL);
  COR_CHECK_INT(ldIsoToNanoseconds(NULL), 0);
  COR_CHECK_INT(ldIsoToNanoseconds("yesterday"), 0);
  COR_CHECK_INT(ldIsoToNanoseconds("1970-01-02x"), 0);
  COR_CHECK_INT(corRest.out.headerCount, 0);
}


COR_TEST(moreThanNineDigitsAreRoundedAndTheClientIsTold)
{
  testRequest("/");
  COR_CHECK_INT(ldIsoToNanoseconds("1970-01-01T00:00:00.1234567890Z"), 123456789);     // a zero: nothing is lost
  COR_CHECK_INT(corRest.out.headerCount, 0);

  COR_CHECK_INT(ldIsoToNanoseconds("1970-01-01T00:00:00.1234567894Z"), 123456789);
  COR_CHECK_INT(corRest.out.headerCount, 1);
  COR_CHECK_STR(corRest.out.headerV[0].key, "NGSILD-Warning");
  COR_CHECK_STR(corRest.out.headerV[0].value, "214 - \"DateTime values were rounded to nanosecond resolution\"");

  COR_CHECK_INT(ldIsoToNanoseconds("1970-01-01T00:00:00.1234567895+00:00"), 123456790);
  COR_CHECK_INT(ldIsoToNanoseconds("1970-01-01T00:00:00.9999999999Z"), 1000000000);
  COR_CHECK_INT(corRest.out.headerCount, 1);                                           // told once
}


COR_TEST(everyByteAndEveryLength)
{
  const char* s   = "2026-12-28T10:20:30.123+01:00";
  int         len = strlen(s);

  testRequest("/");
  for (int cut = 0; cut <= len; cut++)
  {
    char* p = testExact(s);
    p[cut]  = 0;
    char* q = testExact(p);

    // complete without the fraction, without the offset, and with 1-3 digits
    COR_CHECK_INT(ldCheckDateTime(q, NULL), (cut == 19) || ((cut >= 21) && (cut <= 23)) || (cut == len));
    ldIsoToNanoseconds(q);
    free(q);
    free(p);
  }

  for (int ix = 0; ix < len; ix++)
  {
    for (int c = 1; c < 256; c++)
    {
      char* p = testExact(s);
      p[ix]   = (char) c;

      bool digit = (c >= '0') && (c <= '9');
      bool comma = (ix == 19) && (c == ',');
      bool sign  = (ix == 23) && ((c == '+') || (c == '-'));

      if (ldCheckDateTime(p, NULL) == true)
        COR_CHECK((c == s[ix]) || digit || comma || sign);
      ldIsoToNanoseconds(p);
      free(p);
    }
  }
}


// Not checked before (a stored value, ...): outside the range of nanoseconds, the nearest end of it
COR_TEST(farYears)
{
  COR_CHECK(ldIsoToNanoseconds("0001-01-01T00:00:00Z") == INT64_MIN);
  COR_CHECK(ldIsoToNanoseconds("1677-01-01T00:00:00.5+01:00") == INT64_MIN);
  COR_CHECK(ldIsoToNanoseconds("1600-01-01") == INT64_MIN);
  COR_CHECK(ldIsoToNanoseconds("9999-12-31T23:59:59.999Z") == INT64_MAX);
  COR_CHECK(ldIsoToNanoseconds("2263-01-01") == INT64_MAX);
  COR_CHECK(ldIsoToNanoseconds("1678-01-01T00:00:00Z") == -9214560000LL * 1000000000LL);
  COR_CHECK(ldIsoToNanoseconds("2261-12-31T23:59:59.5Z") == 9214646399LL * 1000000000LL + 500000000LL);
}


// Every day from year 1 to 9999, one after the other - and as timegm has it, where that knows every year
COR_TEST(utcSeconds)
{
  static const int daysV[] = { 31, 28, 31, 30, 31, 30, 31, 31, 30, 31, 30, 31 };
  int64_t          expect  = -62135596800LL;                                      // 0001-01-01
  int              wrong   = 0;

  for (int year = 1; year <= 9999; year++)
  {
    bool leap = ((year % 4) == 0) && (((year % 100) != 0) || ((year % 400) == 0));

    for (int month = 0; month < 12; month++)
    {
      int days = daysV[month] + (((month == 1) && leap) ? 1 : 0);

      for (int day = 1; day <= days; day++)
      {
        struct tm tm = { .tm_year = year - 1900, .tm_mon = month, .tm_mday = day, .tm_hour = 23, .tm_min = 59, .tm_sec = 58 };

        if (ldUtcSeconds(&tm) != expect + 86398)
          wrong++;
#if defined(__linux__)
        if (ldUtcSeconds(&tm) != (int64_t) timegm(&tm))
          wrong++;
#endif
        expect += 86400;
      }
    }
  }
  COR_CHECK_INT(wrong, 0);

  struct tm leapSecond = { .tm_year = 116, .tm_mon = 11, .tm_mday = 31, .tm_hour = 23, .tm_min = 59, .tm_sec = 60 };
  COR_CHECK(ldUtcSeconds(&leapSecond) == 1483228800LL);                           // 2017-01-01T00:00:00Z
}
