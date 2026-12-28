//
// FILE            ldPaginationTemporalTest.c
//
// AUTHOR          Ken Zangelin
//
// Copyright 2026 Seamware
// SPDX-License-Identifier: Apache-2.0
//
// The Link header of a page: TS 104-176 § 6.4.7
//
#include "testNgsild.A.h"               // test*

#include "corNgsild/ldPagination.h"     // Own interface



#define JSON  ";type=\"application/json\""



// -----------------------------------------------------------------------------
//
// page - a request for a page
//
static void page(const char* url, int offset, int limit)
{
  testParams(url);
  corNgsild.offset = offset;
  corNgsild.limit  = limit;
}


static const char* link(void)
{
  if (corRest.out.headerCount == 0)
    return NULL;
  COR_CHECK_INT(corRest.out.headerCount, 1);
  COR_CHECK_STR(corRest.out.headerV[0].key, "Link");
  corRest.out.headerCount = 0;
  return corRest.out.headerV[0].value;
}


COR_TEST(temporalValuesAreEncodedAgain)
{
  page("/ngsi-ld/v1/temporal/entities?q=a%3E5&csf", 0, 5);
  ldTemporalPaginationLinkHeader(true, 2);
  COR_CHECK_STR(link(), "</ngsi-ld/v1/temporal/entities?q=a%3E5&csf=&offsetN=2>;rel=\"intervalafter\"" JSON);
}


COR_TEST(temporalLongQuery)
{
  static char url[8000] = "/ngsi-ld/v1/temporal/entities?q=";
  int         start     = strlen(url);

  memset(&url[start], 'a', 6000);
  page(url, 0, 5);
  corNgsild.offsetN = 5;
  ldTemporalPaginationLinkHeader(true, 2);

  const char* l = link();
  COR_CHECK_INT(strlen(l), 2 * (6000 + start) + strlen("<&offsetN=3>;rel=\"intervalbefore\"" JSON ", <&offsetN=7>;rel=\"intervalafter\"" JSON));
}
