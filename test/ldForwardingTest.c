//
// FILE            ldForwardingTest.c
//
// AUTHOR          Ken Zangelin
//
// Copyright 2026 Seamware
// SPDX-License-Identifier: Apache-2.0
//
#include "corNgsild/ldForwarding.h"                      // ldForwardingRegister

#include "testNgsild.C.h"                                // COR_TEST



static int sendNothing(LdForwardRequest* reqP, LdForwardResponse* respP) { return 0; }

static const char* const httpV[] = { "http", "https", NULL };
static const char* const corV[]  = { "cor", NULL };
static const char* const mixV[]  = { "new", "HTTPS", NULL };



COR_TEST(transportsBySchemeAnyCase)
{
  LdForwardingPlugin http = { "http", httpV, sendNothing };
  LdForwardingPlugin cor  = { "cor",  corV,  sendNothing };
  LdForwardingPlugin mix  = { "mix",  mixV,  sendNothing };
  LdForwardingPlugin mute = { "mute", corV,  NULL };
  LdForwardingPlugin none = { "none", NULL,  sendNothing };

  COR_CHECK(ldForwardingForScheme("http") == NULL);

  COR_CHECK(ldForwardingRegister(NULL)  == false);
  COR_CHECK(ldForwardingRegister(&mute) == false);
  COR_CHECK(ldForwardingRegister(&none) == false);
  COR_CHECK(ldForwardingRegister(&http) == true);
  COR_CHECK(ldForwardingRegister(&cor)  == true);
  COR_CHECK(ldForwardingRegister(&mix)  == false);       // one of its schemes is taken: none of them is registered
  COR_CHECK(ldForwardingForScheme("new") == NULL);

  COR_CHECK(ldForwardingForScheme(NULL)    == NULL);
  COR_CHECK(ldForwardingForScheme("HTTPS") == &http);
  COR_CHECK(ldForwardingForScheme("cor")   == &cor);

  COR_CHECK(ldForwardingForEndpoint(NULL)                      == NULL);
  COR_CHECK(ldForwardingForEndpoint("no-scheme")               == NULL);
  COR_CHECK(ldForwardingForEndpoint("://x")                    == NULL);
  COR_CHECK(ldForwardingForEndpoint("ftp://x")                 == NULL);
  COR_CHECK(ldForwardingForEndpoint("fifteen-letters://x")     == NULL);
  COR_CHECK(ldForwardingForEndpoint("sixteen-letters-://x")    == NULL);
  COR_CHECK(ldForwardingForEndpoint("http://127.0.0.1:1026")   == &http);
  COR_CHECK(ldForwardingForEndpoint("COR:x")                   == &cor);
}



COR_TEST(eightTransportsAndNoMore)
{
  static const char*        nameV[9][2] = { { "a" }, { "b" }, { "c" }, { "d" }, { "e" }, { "f" }, { "g" }, { "h" }, { "i" } };
  static LdForwardingPlugin pluginV[9];

  for (int i = 0; i < 9; i++)
  {
    pluginV[i] = (LdForwardingPlugin) { "x", nameV[i], sendNothing };
    COR_CHECK(ldForwardingRegister(&pluginV[i]) == (i < 8));
  }

  COR_CHECK(ldForwardingForScheme("h") == &pluginV[7]);
  COR_CHECK(ldForwardingForScheme("i") == NULL);
}
