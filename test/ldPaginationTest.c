//
// FILE            ldPaginationTest.c
//
// AUTHOR          Ken Zangelin
//
// Copyright 2026 Seamware
// SPDX-License-Identifier: Apache-2.0
//
// The Link header of a page: TS 104-176 § 6.4.7
//
#include "testNgsild.A.h"               // test*

#include "corRest/corRestOutHeader.h"   // corRestOutHeaderAdd

#include "corNgsild/LdEntityMap.h"      // LdEntityMap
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


COR_TEST(trim)
{
  testRequest("/");

  CorNode* arrayP = testTree("[1,2,3]");
  COR_CHECK_INT(ldPaginationTrim(NULL, 2), false);
  COR_CHECK_INT(ldPaginationTrim(arrayP, 0), false);
  COR_CHECK_INT(ldPaginationTrim(arrayP, 4), false);
  COR_CHECK_INT(ldPaginationTrim(arrayP, 3), false);
  COR_CHECK_INT(arrayP->value.tail->value.i, 3);
  COR_CHECK_INT(ldPaginationTrim(arrayP, 2), true);
  COR_CHECK_INT(arrayP->value.tail->value.i, 2);
  COR_CHECK(arrayP->value.tail->next == NULL);
}


COR_TEST(nextAndPrev)
{
  page("/ngsi-ld/v1/entities?type=Building", 0, 20);
  ldPaginationLinkHeader(false);
  COR_CHECK_STR(link(), NULL);
  ldPaginationLinkHeader(true);
  COR_CHECK_STR(link(), "</ngsi-ld/v1/entities?type=Building&limit=20&offset=20>;rel=\"next\"" JSON);

  page("/ngsi-ld/v1/entities?type=Building&limit=5&offset=10&count=true", 10, 5);
  ldPaginationLinkHeader(true);
  COR_CHECK_STR(link(), "</ngsi-ld/v1/entities?type=Building&count=true&limit=5&offset=5>;rel=\"prev\"" JSON
                        ", </ngsi-ld/v1/entities?type=Building&count=true&limit=5&offset=15>;rel=\"next\"" JSON);
  ldPaginationLinkHeader(false);
  COR_CHECK_STR(link(), "</ngsi-ld/v1/entities?type=Building&count=true&limit=5&offset=5>;rel=\"prev\"" JSON);
  ldPaginationLinkHeaderAt(true, 12);
  COR_CHECK_STR(strstr(link(), "offset=12"), "offset=12>;rel=\"next\"" JSON);

  page("/ngsi-ld/v1/entities", 3, 5);
  ldPaginationLinkHeader(false);
  COR_CHECK_STR(link(), "</ngsi-ld/v1/entities?limit=5&offset=0>;rel=\"prev\"" JSON);

  // limit=0: count only
  page("/ngsi-ld/v1/entities?count=true&limit=0", 3, 0);
  ldPaginationLinkHeader(true);
  COR_CHECK_STR(link(), NULL);

  // as far as an offset goes
  page("/ngsi-ld/v1/entities", 2147483647, 1000);
  ldPaginationLinkHeader(false);
  COR_CHECK_STR(link(), "</ngsi-ld/v1/entities?limit=1000&offset=2147482647>;rel=\"prev\"" JSON);
}


COR_TEST(mediaTypes)
{
  page("/ngsi-ld/v1/entities", 0, 5);
  corRest.in.accept = (char*) "application/ld+json";
  COR_CHECK_STR(ldPaginationMediaType(), "application/ld+json");
  corRest.in.accept = (char*) "application/geo+json";
  COR_CHECK_STR(ldPaginationMediaType(), "application/geo+json");
  corRest.in.accept = (char*) "application/json";
  COR_CHECK_STR(ldPaginationMediaType(), "application/json");
}


// -----------------------------------------------------------------------------
//
// The values arrive decoded: raw, a '>' of a q ends the URI-reference
//
COR_TEST(valuesAreEncodedAgain)
{
  page("/ngsi-ld/v1/entities?q=a%3E5;b==%22x%20y%22&type=A,B&csf", 0, 5);
  ldPaginationLinkHeader(true);

  const char* l = link();
  COR_CHECK_STR(strchr(&l[1], '<'), NULL);
  COR_CHECK_STR(strchr(l, '>'), ">;rel=\"next\"" JSON);
  COR_CHECK(strstr(l, "a%3E5;b==%22x%20y%22&type=A,B&csf=&limit=5") != NULL);
}


COR_TEST(seek)
{
  page("/ngsi-ld/v1/entities?type=T&limit=5", 0, 5);
  ldPaginationSeekLinkHeader(0, "after", NULL, "before", NULL);
  COR_CHECK_STR(link(), NULL);
  ldPaginationSeekLinkHeader(0, "after", "a>1", "before", NULL);
  COR_CHECK_STR(link(), "</ngsi-ld/v1/entities?type=T&limit=5&after=a%3E1>;rel=\"next\"" JSON);
  ldPaginationSeekLinkHeader(0, "after", "2", "before", "1");
  COR_CHECK_STR(link(), "</ngsi-ld/v1/entities?type=T&limit=5&before=1>;rel=\"prev\"" JSON ", </ngsi-ld/v1/entities?type=T&limit=5&after=2>;rel=\"next\"" JSON);
  corNgsild.limit = 0;
  ldPaginationSeekLinkHeader(0, "after", "2", "before", "1");
  COR_CHECK_STR(link(), NULL);
}


COR_TEST(entityMap)
{
  LdEntityMap map;
  char*       paramV[] = { (char*) "type", (char*) "A;B,C", (char*) "q", (char*) "a>1", (char*) "limit", (char*) "7", (char*) "lang", NULL };

  memset(&map, 0, sizeof(map));
  map.mapId = (char*) "urn:map:1";

  page("/ngsi-ld/v1/entities", 0, 5);
  ldPaginationEntityMapLinkHeader(&map, 0, 5, 5, 5, false);
  COR_CHECK_STR(link(), NULL);
  ldPaginationEntityMapLinkHeader(&map, 0, 0, 5, 5, true);
  COR_CHECK_STR(link(), NULL);
  ldPaginationEntityMapLinkHeader(&map, 0, 5, 5, 23, true);
  COR_CHECK_STR(link(), "</ngsi-ld/v1/entities?entityMap=urn:map:1&limit=5&offset=5>;rel=\"next\"" JSON
                        ", </ngsi-ld/v1/entities?entityMap=urn:map:1&limit=5&offset=20>;rel=\"last\"" JSON);
  ldPaginationEntityMapLinkHeader(&map, 3, 5, 0, 5, false);
  COR_CHECK_STR(link(), "</ngsi-ld/v1/entities?entityMap=urn:map:1&limit=5&offset=0>;rel=\"first\"" JSON
                        ", </ngsi-ld/v1/entities?entityMap=urn:map:1&limit=5&offset=0>;rel=\"prev\"" JSON);
  ldPaginationEntityMapLinkHeader(&map, 5, 5, 10, 23, true);
  COR_CHECK_STR(link(), "</ngsi-ld/v1/entities?entityMap=urn:map:1&limit=5&offset=0>;rel=\"first\"" JSON
                        ", </ngsi-ld/v1/entities?entityMap=urn:map:1&limit=5&offset=0>;rel=\"prev\"" JSON
                        ", </ngsi-ld/v1/entities?entityMap=urn:map:1&limit=5&offset=10>;rel=\"next\"" JSON
                        ", </ngsi-ld/v1/entities?entityMap=urn:map:1&limit=5&offset=20>;rel=\"last\"" JSON);
  ldPaginationEntityMapLinkHeader(&map, 0, 5, 3, 5, true);                             // the page ended early: "last" starts after it
  COR_CHECK_STR(strstr(link(), "offset=3>;rel=\"last\""), "offset=3>;rel=\"last\"" JSON);
  ldPaginationEntityMapLinkHeader(&map, 0, 5, 0, 0, true);
  COR_CHECK_STR(strstr(link(), "offset=0>;rel=\"last\""), "offset=0>;rel=\"last\"" JSON);

  // the creating request's parameters, then this one's, then the map's own filters - each once, and no pagination
  map.queryParamV      = paramV;
  map.queryParamCount  = 4;
  map.boundType        = (char*) "Other";
  map.boundQ           = (char*) "other";
  map.boundScopeQ      = (char*) "/a";
  map.boundGeorel      = (char*) "within";
  map.boundGeometry    = (char*) "Point";
  map.boundCoordinates = (char*) "[1,2]";
  page("/ngsi-ld/v1/temporal/entityOperations/query?entityMap=urn:map:1&limit=5&offset=5&q=z&options=sysAttrs&entityMapLifetime=PT1M", 5, 5);
  ldPaginationEntityMapLinkHeader(&map, 5, 5, 10, 10, false);

  const char* l = link();
  const char* want = "</ngsi-ld/v1/temporal/entities?entityMap=urn:map:1&type=A%3BB%2CC&q=a%3E1&lang=&options=sysAttrs&scopeQ=";
  COR_CHECK(strncmp(l, want, strlen(want)) == 0);
  COR_CHECK(strstr(l, "&georel=within&geometry=Point&coordinates=") != NULL);
  COR_CHECK(strstr(l, "Other") == NULL);
  COR_CHECK(strstr(l, "z") == NULL);
}


COR_TEST(entityMapLongParameters)
{
  LdEntityMap map;
  static char value[5001];
  char*       paramV[] = { (char*) "", (char*) "x", (char*) "q", value, (char*) "xq", (char*) "1", (char*) "qx", (char*) "2" };

  memset(&map, 0, sizeof(map));
  memset(value, 'q', 5000);
  map.mapId           = (char*) "urn:map:1";
  map.queryParamV     = paramV;
  map.queryParamCount = 4;

  page("/ngsi-ld/v1/entities?=1&q=2&x=3", 0, 5);
  ldPaginationEntityMapLinkHeader(&map, 0, 5, 5, 23, true);

  const char* l = link();
  COR_CHECK(strncmp(&l[strlen("</ngsi-ld/v1/entities?entityMap=urn:map:1&q=")], value, 5000) == 0);
  COR_CHECK(strncmp(&l[strlen("</ngsi-ld/v1/entities?entityMap=urn:map:1&q=") + 5000], "&xq=1&qx=2&x=3&limit=5", 22) == 0);
}


COR_TEST(temporal)
{
  page("/ngsi-ld/v1/temporal/entities?type=T&offsetN=4&lastN=2", 0, 5);
  corNgsild.offsetN = 0;
  corNgsild.lastN   = 0;
  ldTemporalPaginationLinkHeader(false, 2);
  COR_CHECK_STR(link(), NULL);
  ldTemporalPaginationLinkHeader(true, 0);
  COR_CHECK_STR(link(), NULL);
  ldTemporalPaginationLinkHeader(true, 2);
  COR_CHECK_STR(link(), "</ngsi-ld/v1/temporal/entities?type=T&lastN=2&offsetN=2>;rel=\"intervalafter\"" JSON);

  corNgsild.offsetN = 4;
  ldTemporalPaginationLinkHeader(true, 2);
  COR_CHECK_STR(link(), "</ngsi-ld/v1/temporal/entities?type=T&lastN=2&offsetN=2>;rel=\"intervalbefore\"" JSON
                        ", </ngsi-ld/v1/temporal/entities?type=T&lastN=2&offsetN=6>;rel=\"intervalafter\"" JSON);

  // lastN pages backwards in time
  corNgsild.offsetN = 1;
  corNgsild.lastN   = 2;
  ldTemporalPaginationLinkHeader(true, 2);
  COR_CHECK_STR(link(), "</ngsi-ld/v1/temporal/entities?type=T&lastN=2&offsetN=0>;rel=\"intervalafter\"" JSON
                        ", </ngsi-ld/v1/temporal/entities?type=T&lastN=2&offsetN=3>;rel=\"intervalbefore\"" JSON);
}


COR_TEST(moreHeadersThanSlots)
{
  page("/ngsi-ld/v1/entities", 0, 5);
  while (corRest.out.headerCount < corRest.out.headerSize)
    corRestOutHeaderAdd("X", "y");

  int count = corRest.out.headerCount;
  ldPaginationLinkHeader(true);
  COR_CHECK_INT(corRest.out.headerCount, count + 1);
  COR_CHECK_STR(corRest.out.headerV[count].key, "Link");
}
