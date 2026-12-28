//
// FILE            ldCheckUriTest.c
//
// AUTHOR          Ken Zangelin
//
// Copyright 2026 Seamware
// SPDX-License-Identifier: Apache-2.0
//
// A URI: a scheme (RFC 3986 § 3.1), ':', and something after it; no white space
//
#include "testNgsild.A.h"               // test*

#include "corNgsild/ldCheckUri.h"       // Own interface



COR_TEST(uris)
{
  COR_CHECK(ldUriValid("urn:ngsi-ld:Building:B1"));
  COR_CHECK(ldUriValid("http://a.b/c?d=e#f"));
  COR_CHECK(ldUriValid("a:b"));
  COR_CHECK(ldUriValid("A+1-2.z:b"));
  COR_CHECK(ldUriValid("urn:caf\xc3\xa9"));

  COR_CHECK(ldUriValid(NULL)       == false);
  COR_CHECK(ldUriValid("")         == false);
  COR_CHECK(ldUriValid("Building") == false);
  COR_CHECK(ldUriValid("urn:")     == false);
  COR_CHECK(ldUriValid(":x")       == false);
  COR_CHECK(ldUriValid("1a:b")     == false);
  COR_CHECK(ldUriValid("+a:b")     == false);
  COR_CHECK(ldUriValid("a_b:c")    == false);
  COR_CHECK(ldUriValid("a=urn:x")  == false);
  COR_CHECK(ldUriValid("\xc3\xa9:c") == false);
  COR_CHECK(ldUriValid("urn:a b")  == false);
  COR_CHECK(ldUriValid("urn:a\tb") == false);
  COR_CHECK(ldUriValid("urn:a\nb") == false);
  COR_CHECK(ldUriValid("urn:a\r")  == false);
}


COR_TEST(theProblem)
{
  testRequest("/");
  COR_CHECK(ldCheckUri("urn:a:b"));
  testAccepted();
  COR_CHECK(ldCheckUri("Building 1") == false);
  testBad("Not a valid URI: 'Building 1'");
}
