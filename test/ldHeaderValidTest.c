//
// FILE            ldHeaderValidTest.c
//
// AUTHOR          Ken Zangelin
//
// Copyright 2026 Seamware
// SPDX-License-Identifier: Apache-2.0
//
// What a request makes the broker send in a header: a Subscription's receiverInfo, a registration's contextSourceInfo and tenant
//
#include "corNgsild/ldHeaderIsTransport.h"  // ldHeaderValid
#include "corNgsild/ldCheckSubscription.h"  // ldCheckSubscription, ldSubEntityTypeExprsRelease
#include "corNgsild/ldCheckRegistration.h"  // ldCheckRegistration

#include "testNgsild.A.h"                   // test*


COR_TEST(names)
{
  for (int c = 1; c < 256; c++)
  {
    char name[4] = { 'a', (char) c, 'b', 0 };
    bool token   = ((c >= '0') && (c <= '9')) || ((c >= 'A') && (c <= 'Z')) || ((c >= 'a') && (c <= 'z')) || (strchr("!#$%&'*+-.^_`|~", c) != NULL);

    COR_CHECK_INT(ldHeaderValid(name, "v"), token);
    COR_CHECK_INT(ldHeaderValid(&name[1], "v"), token);
  }
  COR_CHECK_INT(ldHeaderValid("", "v"), false);
}


COR_TEST(values)
{
  for (int c = 1; c < 256; c++)
  {
    char value[4] = { 'a', (char) c, 'b', 0 };

    COR_CHECK_INT(ldHeaderValid("X-A", value), (c == '\t') || ((c >= ' ') && (c != 0x7f)));
    COR_CHECK_INT(ldHeaderValid("X-A", &value[1]), (c == '\t') || ((c >= ' ') && (c != 0x7f)));
  }
  COR_CHECK_INT(ldHeaderValid("X-A", ""), true);
}


static const struct { const char* key; const char* value; bool ok; } itemV[] =
{
  { "X-Site",        "a b/c, d=\\'e\\'",   true  },
  { "X-Site",        "a\\r\\nX-Other: b",  false },
  { "X-Site",        "a\\nb",              false },
  { "X-Site",        "\\r",                false },
  { "X-Site: a\\r\\nX-Other", "b",         false },
  { "X Site",        "a",                  false },
  { "Host ",         "a",                  false },
  { "",              "a",                  false }
};


COR_TEST(receiverInfo)
{
  testRequest("/");
  for (unsigned int ix = 0; ix < sizeof(itemV) / sizeof(itemV[0]); ix++)
  {
    char json[512];

    snprintf(json, sizeof(json), "{'entities': [{'type': 'A'}], 'notification': {'endpoint': {'uri': 'http://a.b', 'receiverInfo': [{'key': '%s', 'value': '%s'}]}}}",
             itemV[ix].key, itemV[ix].value);
    COR_CHECK_INT(ldCheckSubscription(testTree(json), LdOpCreateSubscription, false, NULL, &corRest.kalloc), itemV[ix].ok);
    if (itemV[ix].ok == false)
      testRejected(400, LD_ERROR_BAD_REQUEST_DATA, "'notification.endpoint.receiverInfo': a key is the name of an HTTP header");
  }
  ldSubEntityTypeExprsRelease();
}


COR_TEST(contextSourceInfo)
{
  testRequest("/");
  for (unsigned int ix = 0; ix < sizeof(itemV) / sizeof(itemV[0]); ix++)
  {
    char json[512];

    snprintf(json, sizeof(json), "{'information': [{'entities': [{'type': 'A'}]}], 'endpoint': 'http://a.b', 'contextSourceInfo': [{'key': '%s', 'value': '%s'}]}",
             itemV[ix].key, itemV[ix].value);
    COR_CHECK_INT(ldCheckRegistration(testTree(json), LdOpCreateRegistration, false, &corRest.kalloc), itemV[ix].ok);
    if (itemV[ix].ok == false)
      testRejected(400, LD_ERROR_BAD_REQUEST_DATA, "'contextSourceInfo': a key is the name of an HTTP header");
  }
}


COR_TEST(tenant)
{
  testRequest("/");
  COR_CHECK_INT(ldCheckRegistration(testTree("{'tenant': 't1\\r\\nX-Other: b'}"), LdOpUpdateRegistration, false, &corRest.kalloc), false);
  testRejected(400, LD_ERROR_BAD_REQUEST_DATA, "'tenant' must not have control characters");
  COR_CHECK_INT(ldCheckRegistration(testTree("{'tenant': 't1'}"), LdOpUpdateRegistration, false, &corRest.kalloc), true);
}
