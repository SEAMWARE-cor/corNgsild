//
// FILE            ldNameContentCheckTest.c
//
// AUTHOR          Ken Zangelin
//
// Copyright 2026 Seamware
// SPDX-License-Identifier: Apache-2.0
//
// Names: TS 104-175 § 5.2.2.3 - a letter, then letters, numbers and '_'; or a URI (prefix:name is one)
//
#include "testNgsild.A.h"               // test*

#include "corNgsild/ldNameContentCheck.h" // Own interface



COR_TEST(names)
{
  COR_CHECK(ldIsValidName("temperature"));
  COR_CHECK(ldIsValidName("a"));
  COR_CHECK(ldIsValidName("Z_9"));
  COR_CHECK(ldIsValidName("prefix:name"));
  COR_CHECK(ldIsValidName("https://uri.etsi.org/ngsi-ld/name"));
  COR_CHECK(ldIsValidName("urn:ngsi-ld:Building"));

  COR_CHECK(ldIsValidName(NULL)      == false);
  COR_CHECK(ldIsValidName("")        == false);
  COR_CHECK(ldIsValidName("1a")      == false);
  COR_CHECK(ldIsValidName("_a")      == false);
  COR_CHECK(ldIsValidName("a.b")     == false);
  COR_CHECK(ldIsValidName("a-b")     == false);
  COR_CHECK(ldIsValidName("a b")     == false);
  COR_CHECK(ldIsValidName("a:")      == false);
  COR_CHECK(ldIsValidName("@a")      == false);
}


COR_TEST(everyCharacter)
{
  for (int c = 1; c < 128; c++)
  {
    char first[2] = { (char) c, 0 };
    char later[4] = { 'a', (char) c, 'b', 0 };
    bool letter   = ((c >= 'a') && (c <= 'z')) || ((c >= 'A') && (c <= 'Z'));

    COR_CHECK_INT(ldIsValidName(first), letter);
    COR_CHECK_INT(ldIsValidName(later), letter || ((c >= '0') && (c <= '9')) || (c == '_') || (c == ':'));
  }
}


COR_TEST(utf8)
{
  COR_CHECK(ldIsValidName("\xc3\xa9tage"));                                    // 2, 3 and 4 bytes a letter
  COR_CHECK(ldIsValidName("a\xe6\xb8\xa9\x62"));
  COR_CHECK(ldIsValidName("a\xf0\xa0\x80\x80"));
  COR_CHECK(ldIsValidName("a\x80"));                                           // no UTF-8: not this function's to refuse
}


COR_TEST(aCutCharacterHidesNothing)
{
  char* p;

  COR_CHECK(ldIsValidName("a\xc3=")       == false);
  COR_CHECK(ldIsValidName("a\xe6\"b")     == false);
  COR_CHECK(ldIsValidName("a\xf0&?x")     == false);
  COR_CHECK(ldIsValidName("a\xe6\xb8 ")   == false);

  p = testExact("a\xf0");                                                      // and nothing is read past the end
  COR_CHECK(ldIsValidName(p));
  free(p);
}
