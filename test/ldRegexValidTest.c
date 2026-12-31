//
// FILE            ldRegexValidTest.c
//
// AUTHOR          Ken Zangelin
//
// Copyright 2026 Seamware
// SPDX-License-Identifier: Apache-2.0
//
#include <regex.h>                                       // regcomp

#include "corNgsild/ldRegexValid.h"                      // ldRegexValid

#include "testNgsild.C.h"                                // COR_TEST



static bool valid(const char* pattern)
{
  char  err[128] = "";
  bool  ok       = ldRegexValid(pattern, err, sizeof(err));

  COR_CHECK(ok == (err[0] == 0));                        // said why, when refused
  return ok;
}



COR_TEST(whatPosixDefines)
{
  // The empty one is the system's to say: glibc matches everything with it, macOS refuses it
#if defined(__linux__)
  COR_CHECK(valid("") == true);
#endif

  const char* okV[] =
  {
    "a", ".*", "^urn:ngsi-ld:Building:.*$", "a+b?c*", "(ab)*", "(a|b)+", "a{2}", "a{2,}b", "a{2,3}|c", "\\*+", "[*+?]*", "[]*]+", "[^]]*",
    "[[:alpha:]]+", "[[.a.]]?", "[[=a=]]{1}", "[a[:digit:]b]*", "a\\{2", "()", "a|b", "$", "[a-z]", "a{1}b{2}", "x[[]y"
  };

  for (unsigned int i = 0; i < sizeof(okV) / sizeof(okV[0]); i++)
  {
    if (valid(okV[i]) == false)
      COR_CHECK_STR(okV[i], "valid");
  }
}



//
// Undefined by IEEE 1003.2 (glibc takes them, other systems do not), or no regular expression at all
//
COR_TEST(whatPosixDoesNot)
{
  const char* badV[] =
  {
    "*", "+a", "?", "{2}", "a**", "a+*", "a{2}{3}", "a{2}*", "(*a)", "a|*b", "(+", "a(", "a)b(", "[a", "[^", "[]", "[[:alpha:]", "[[:alpha", "[[:nosuch:]]",
    "a{2", "a{2,1}", "a\\"
  };

  for (unsigned int i = 0; i < sizeof(badV) / sizeof(badV[0]); i++)
  {
    if (valid(badV[i]) == true)
      COR_CHECK_STR(badV[i], "not valid");
  }

  char err[128];

  COR_CHECK(ldRegexValid("ab**", err, sizeof(err)) == false);
  COR_CHECK_STR(err, "a duplication symbol at offset 3 follows another one - undefined in a POSIX extended regular expression");
  COR_CHECK(ldRegexValid("a|*", err, sizeof(err)) == false);
  COR_CHECK_STR(err, "a duplication symbol at offset 2 has nothing to repeat - undefined in a POSIX extended regular expression");
}



//
// Every pattern of up to four of the characters that mean something: a string of its exact length (ASan), and nothing
// accepted that regcomp refuses
//
COR_TEST(everyShortPattern)
{
  const char alphabet[] = "a*{2}[]^:(|)\\,";
  int        n          = sizeof(alphabet) - 1;
  int        refused    = 0;

  for (int ix = 0; ix < n * n * n * n; ix++)
  {
    char* pattern = (char*) malloc(5);
    char  err[128];
    regex_t re;

    pattern[0] = alphabet[ix % n];
    pattern[1] = alphabet[(ix / n) % n];
    pattern[2] = alphabet[(ix / n / n) % n];
    pattern[3] = alphabet[ix / n / n / n];
    pattern[4] = 0;

    if (ldRegexValid(pattern, err, sizeof(err)) == true)
    {
      int rc = regcomp(&re, pattern, REG_EXTENDED | REG_NOSUB);

      if (rc != 0)
        COR_CHECK_STR(pattern, "not valid");
      else
        regfree(&re);
    }
    else
      refused++;

    free(pattern);
  }

  COR_CHECK(refused > 1000);
}
