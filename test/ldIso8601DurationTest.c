//
// FILE            ldIso8601DurationTest.c
//
// AUTHOR          Ken Zangelin
//
// Copyright 2026 Seamware
// SPDX-License-Identifier: Apache-2.0
//
#include <stdlib.h>                         // malloc, free
#include <string.h>                         // strlen, memcpy

#include "corBase/corUnitTest.h"            // COR_TEST, COR_CHECK*

#include "corNgsild/ldIso8601Duration.h"    // ldIso8601DurationParseNs



#define S    1000000000LL
#define DAY  (86400LL * S)

static long long ns(const char* text)
{
  int   size  = strlen(text) + 1;                       // exactly as long as it is: a read past the end is seen
  char* copyP = (char*) malloc(size);

  memcpy(copyP, text, size);
  long long result = ldIso8601DurationParseNs(copyP);
  free(copyP);
  return result;
}

COR_TEST(durations)
{
  COR_CHECK_INT(ns("PT1S"),                S);
  COR_CHECK_INT(ns("PT0.5S"),              S / 2);
  COR_CHECK_INT(ns("PT.5S"),               S / 2);
  COR_CHECK_INT(ns("PT90M"),               5400 * S);
  COR_CHECK_INT(ns("PT1.5H"),              5400 * S);
  COR_CHECK_INT(ns("P1D"),                 DAY);
  COR_CHECK_INT(ns("P2W"),                 14 * DAY);
  COR_CHECK_INT(ns("P1M"),                 30 * DAY);
  COR_CHECK_INT(ns("P1Y"),                 365 * DAY);
  COR_CHECK_INT(ns("P1Y2M1W3DT4H5M6S"),    (365 + 60 + 7 + 3) * DAY + (4 * 3600 + 5 * 60 + 6) * S);
  COR_CHECK_INT(ns("P0Y0M0DT0H0M1S"),      S);
  COR_CHECK_INT(ns("PT007S"),              7 * S);
  COR_CHECK_INT(ns("P292Y"),               292 * 365 * DAY);
}

COR_TEST(notDurations)
{
  const char* badV[] =
  {
    "", "P", "PT", "1D", "p1D", " P1D", "P1D ", "P-1D", "P+1D", "P 1D", "PD", "P1", "PT1", "P1S", "P1H", "PT1D", "PT1Y", "P1X", "PT1X", "P.D", "P1..2D",
    "P0D", "PT0S", "P0W", "P0.0W",                                                          // no time at all
    "P1DT", "P1DTT1H", "PTT1H", "PT1HT1M", "PT1H1D",                                        // the T: once, and before a time
    "P1D1D", "P1D1Y", "P1M1Y", "PT1S1M", "PT1M1M", "PT1M1H", "P1D1W",                       // each unit once, the greater first
    "P1e3D", "P0x10D", "PT1E2S", "P1e3W", "P0x1p4W", "PinfD", "PnanD", "PT0x1S"             // what strtod takes, ISO 8601 does not
  };

  for (int i = 0; i < (int) (sizeof(badV) / sizeof(badV[0])); i++)
  {
    if (ns(badV[i]) != -1)
      COR_CHECK_STR(badV[i], "refused");
  }
  COR_CHECK_INT(ldIso8601DurationParseNs(NULL), -1);
}

COR_TEST(tooLong)                                       // more nanoseconds than an int64 holds
{
  COR_CHECK_INT(ns("P293Y"),                       -1);
  COR_CHECK_INT(ns("P99999999999Y"),               -1);
  COR_CHECK_INT(ns("P99999999999999999999999W"),   -1);
  COR_CHECK_INT(ns("P200Y1200M"),                  -1);
  COR_CHECK_INT(ns("PT99999999999999999999S"),     -1);
}

COR_TEST(everyTruncationAndByte)                        // never a crash, never a time that is not positive
{
  const char* text = "P1Y2M3DT4H5M6.5S";
  char        buf[32];
  int         len  = strlen(text);

  for (int n = 0; n <= len; n++)
  {
    memcpy(buf, text, n);
    buf[n] = 0;
    long long r = ns(buf);
    COR_CHECK((r == -1) || (r > 0));
  }

  for (int ix = 0; ix < len; ix++)
  {
    for (int c = 1; c < 256; c++)
    {
      strcpy(buf, text);
      buf[ix] = (char) c;
      long long r = ns(buf);
      COR_CHECK((r == -1) || (r > 0));
    }
  }
}
