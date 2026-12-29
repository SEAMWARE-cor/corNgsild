//
// FILE            ldLanguageKeyTest.c
//
// AUTHOR          Ken Zangelin
//
// Copyright 2026 Seamware
// SPDX-License-Identifier: Apache-2.0
//
// The keys of a languageMap: in the database as the @context expands them, to the client as they were sent
//
#include "testNgsild.A.h"               // test*

#include "corNgsild/ldLanguageKey.h"    // Own interface
#include "corNgsild/ldUrlPathShown.h"   // ldUrlPathShown



COR_TEST(languageKeys)
{
  testRequest("/");

  const char* keyP = ldLanguageKey("en", NULL, &corRest.kalloc);
  COR_CHECK_STR(keyP, VOCAB "en");
  COR_CHECK_STR(ldLanguageTag(keyP, NULL, &corRest.kalloc), "en");
  COR_CHECK_STR(ldLanguageKey("en", corLdCoreContext(), &corRest.kalloc), VOCAB "en");
  COR_CHECK_STR(ldLanguageTag(keyP, corLdCoreContext(), &corRest.kalloc), "en");

  COR_CHECK_STR(ldLanguageKey("@none", NULL, &corRest.kalloc), "@none");
  COR_CHECK_STR(ldLanguageTag("@none", NULL, &corRest.kalloc), "@none");
  COR_CHECK_STR(ldLanguageKey(NULL, NULL, &corRest.kalloc), NULL);
  COR_CHECK_STR(ldLanguageTag(NULL, NULL, &corRest.kalloc), NULL);
  COR_CHECK_STR(ldLanguageTag("https://example.org/en", NULL, &corRest.kalloc), "https://example.org/en");
}


COR_TEST(aUrlInTheLog)
{
  char buf[64];

  COR_CHECK_STR(ldUrlPathShown("http://user:secret@a.b:80/c?token=x", buf, sizeof(buf)), "http://user:***@a.b:80/c");
  COR_CHECK_STR(ldUrlPathShown("http://a.b/c", buf, sizeof(buf)), "http://a.b/c");
  COR_CHECK_STR(ldUrlPathShown("http://a.b/c?d", buf, 9), "http://a");
  COR_CHECK_STR(ldUrlPathShown(NULL, buf, sizeof(buf)), "");
}
