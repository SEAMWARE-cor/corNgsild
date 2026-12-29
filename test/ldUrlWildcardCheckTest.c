//
// FILE            ldUrlWildcardCheckTest.c
//
// AUTHOR          Ken Zangelin
//
// Copyright 2026 Seamware
// SPDX-License-Identifier: Apache-2.0
//
// The ids and names in the path of a request
//
#include "testNgsild.A.h"               // test*

#include "corRest/CorRestService.h"     // CorRestService

#include "corNgsild/ldUrlWildcardCheck.h" // Own interface



static CorRestService service;


// -----------------------------------------------------------------------------
//
// options - what the pattern asks for: 1 - uriAt0, 2 - nameAt1, 4 - uriAt2
//
static int options(const char* url)
{
  memset(&service, 0, sizeof(service));
  service.url = (char*) url;
  for (const char* p = url; *p != 0; p++)
    service.wildcards += (*p == '*');
  ldUrlWildcardOptionsInit(&service);

  return service.options.wildcards.uriAt0 + 2 * service.options.wildcards.nameAt1 + 4 * service.options.wildcards.uriAt2;
}


static bool check(const char* w0, const char* w1, const char* w2)
{
  testRequest("/");
  corRest.serviceP       = &service;
  corRest.in.wildcard[0] = (char*) w0;
  corRest.in.wildcard[1] = (char*) w1;
  corRest.in.wildcard[2] = (char*) w2;

  return ldUrlWildcardCheck();
}


COR_TEST(patterns)
{
  COR_CHECK_INT(options("/ngsi-ld/v1/entities"), 0);
  COR_CHECK_INT(options("/ngsi-ld/v1/entities/*"), 1);
  COR_CHECK_INT(options("/ngsi-ld/v1/entities/*/attrs"), 1);
  COR_CHECK_INT(options("/ngsi-ld/v1/entities/*/attrs/*"), 3);
  COR_CHECK_INT(options("/ngsi-ld/v1/temporal/entities/*/attrs/*/*"), 7);
  COR_CHECK_INT(options("/ngsi-ld/v1/subscriptions/*"), 1);
  COR_CHECK_INT(options("/ngsi-ld/v1/csourceRegistrations/*"), 1);
  COR_CHECK_INT(options("/ngsi-ld/v1/csourceSubscriptions/*"), 1);
  COR_CHECK_INT(options("/ngsi-ld/v1/entityMaps/*"), 1);
  COR_CHECK_INT(options("/ngsi-ld/v1/snapshots/*"), 1);
  COR_CHECK_INT(options("/ngsi-ld/v1/snapshots/*/clone/*"), 1);
  COR_CHECK_INT(options("/ngsi-ld/v1/types/*"), 0);
  COR_CHECK_INT(options("/ngsi-ld/v1/attributes/*"), 0);
  COR_CHECK_INT(options("/ngsi-ld/v1/jsonldContexts/*"), 0);
  COR_CHECK_INT(options("/admin/entities/*"), 0);

  ldUrlWildcardOptionsInit(NULL);
  memset(&service, 0, sizeof(service));
  ldUrlWildcardOptionsInit(&service);
  COR_CHECK_INT(service.options.wildcards.uriAt0, 0);
}


COR_TEST(checks)
{
  options("/ngsi-ld/v1/temporal/entities/*/attrs/*/*");
  COR_CHECK(check("urn:ngsi-ld:Building:B1", "temperature", "urn:i:1"));
  COR_CHECK(check("urn:ngsi-ld:Building:B1", "https://example.org/temperature", "urn:i:1"));
  COR_CHECK(check(NULL, NULL, NULL));

  static const char* noUriV[] = { "", "B1", ":B1", "urn:", "urn:B 1", "urn:B\t1", "urn:B\n", "urn:\r1" };
  for (unsigned int ix = 0; ix < sizeof(noUriV) / sizeof(noUriV[0]); ix++)
  {
    COR_CHECK(check(noUriV[ix], "a", "urn:i:1") == false);
    testBad("is not a valid URI");
    COR_CHECK(check("urn:a:b", "a", noUriV[ix]) == false);
    testBad("instanceId");
  }

  COR_CHECK(check("urn:a:b", "a.b", "urn:i:1") == false);
  testBad("invalid attribute name 'a.b'");
  COR_CHECK(check("urn:a:b", "", "urn:i:1") == false);
  testBad("invalid attribute name ''");
}


COR_TEST(noCheck)
{
  options("/ngsi-ld/v1/types/*");
  COR_CHECK(check("Building", NULL, NULL));
  corRest.serviceP = NULL;
  COR_CHECK(ldUrlWildcardCheck());
}
