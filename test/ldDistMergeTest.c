//
// FILE            ldDistMergeTest.c
//
// AUTHOR          Ken Zangelin
//
// Copyright 2026 Seamware
// SPDX-License-Identifier: Apache-2.0
//
// ldDistMerge.c - TS 104-175 § 8.5.3 and § 5.2.7
//
#include "corNgsild/ldDistMerge.h"                       // ldDistMergeSourceInto

#include "testNgsild.C.h"                                // testInit, J, S



#define NOW  1000
#define PAST "'expiresAt':'1970-01-01T00:00:00.000000500Z'"
#define SOON "'expiresAt':'1970-01-01T00:00:00.000005Z'"



// The latest observedAt, else the latest modifiedAt; an expired instance is out; a tie keeps what is there
COR_TEST(whichInstance)
{
  static const struct { const char* have; const char* new; bool replaces; } v[] =
  {
    { NULL,                                 "{}",                                    true  },
    { "{}",                                 NULL,                                    false },
    { "{}",                                 "{}",                                    false },
    { "{'modifiedAt':5}",                   "{'modifiedAt':6}",                      true  },
    { "{'modifiedAt':6}",                   "{'modifiedAt':6}",                      false },
    { "{'modifiedAt':6}",                   "{'modifiedAt':5}",                      false },
    { "{'modifiedAt':6}",                   "{'modifiedAt':'1970-01-01T00:00:01Z'}", true  },   // text or integer
    { "{'modifiedAt':6}",                   "{'modifiedAt':true}",                   false },
    { "{'observedAt':1,'modifiedAt':1}",    "{'modifiedAt':9}",                      false },   // observedAt goes first
    { "{'modifiedAt':9}",                   "{'observedAt':1,'modifiedAt':1}",       true  },
    { "{'observedAt':3,'modifiedAt':1}",    "{'observedAt':4}",                      true  },
    { "{'observedAt':4,'modifiedAt':1}",    "{'observedAt':4,'modifiedAt':9}",       false },
    { "{'observedAt':4}",                   "{'observedAt':3}",                      false },
    { "{'expiresAt':999,'observedAt':9}",   "{'observedAt':1}",                      true  },   // expired
    { "{'observedAt':1}",                   "{'expiresAt':1000,'observedAt':9}",     false },
    { "{'expiresAt':1001,'observedAt':1}",  "{'expiresAt':1001,'observedAt':2}",     true  },
    { "{" PAST "}",                         "{" SOON "}",                            true  }
  };

  testInit();
  for (int i = 0; i < (int) (sizeof(v) / sizeof(v[0])); i++)
    COR_CHECK_INT(100 * i + ldDistInstanceShouldReplace((v[i].have != NULL) ? J(v[i].have) : NULL, (v[i].new != NULL) ? J(v[i].new) : NULL, NOW), 100 * i + v[i].replaces);

  COR_CHECK(ldDistInstanceIsExpired(NULL, NOW)       == false);
  COR_CHECK(ldDistInstanceIsExpired(J("{}"), NOW)    == false);
  testRequestEnd();
}



// The Entity's own expiresAt: gone if one version has none, else the furthest in the future
COR_TEST(theEntitysExpiresAt)
{
  static const struct { const char* have; const char* new; const char* out; } v[] =
  {
    { "{'expiresAt':5}",                      "{'expiresAt':7}",                      "{'expiresAt':7}" },
    { "{'expiresAt':7}",                      "{'expiresAt':5}",                      "{'expiresAt':7}" },
    { "{'expiresAt':7}",                      "{'expiresAt':'1970-01-01T00:00:01Z'}", "{'expiresAt':'1970-01-01T00:00:01Z'}" },
    { "{'expiresAt':7}",                      "{}",                                   "{}" },
    { "{}",                                   "{'expiresAt':7}",                      "{}" }
  };

  testInit();
  for (int i = 0; i < (int) (sizeof(v) / sizeof(v[0])); i++)
  {
    CorNode* destP = J(v[i].have);
    ldDistExpiresAtReconcile(destP, J(v[i].new));
    COR_CHECK_STR(S(destP), v[i].out);
  }
  ldDistExpiresAtReconcile(NULL, J("{}"));
  ldDistExpiresAtReconcile(J("{}"), NULL);
  testRequestEnd();
}



COR_TEST(theScopes)
{
  static const struct { const char* have; const char* new; const char* out; } v[] =
  {
    { "{'scope':'/a'}",        "{'scope':'/b'}",            "{'scope':['/a','/b']}" },
    { "{'scope':'/a'}",        "{'scope':'/a'}",            "{'scope':'/a'}" },
    { "{'scope':'/a'}",        "{}",                        "{'scope':'/a'}" },
    { "{}",                    "{'scope':['/a','/b']}",     "{'scope':['/a','/b']}" },
    { "{'scope':['/b','/a']}", "{'scope':['/c','/a',7]}",   "{'scope':['/b','/a','/c']}" },
    { "{'scope':[]}",          "{'scope':[]}",              "{'scope':[]}" }
  };

  testInit();
  for (int i = 0; i < (int) (sizeof(v) / sizeof(v[0])); i++)
  {
    CorNode* destP = J(v[i].have);
    ldDistScopeMerge(destP, J(v[i].new), &corRest.kalloc);
    COR_CHECK_STR(S(destP), v[i].out);
  }
  ldDistScopeMerge(NULL, J("{}"), &corRest.kalloc);
  ldDistScopeMerge(J("{}"), NULL, &corRest.kalloc);
  testRequestEnd();
}



COR_TEST(aWholeVersion)
{
  static const struct { const char* have; const char* new; const char* out; } v[] =
  {
    // Another attribute, another datasetId, a newer and an older instance
    { "{'id':'urn:B1','type':'B','expiresAt':7,'t':{'@none':{'value':1,'modifiedAt':1}},'h':{'@none':{'value':1,'modifiedAt':9}}}",
      "{'id':'urn:B2','_id':'x','type':'C','@k':{},'expiresAt':9,'scope':'/a','n':7,'t':{'@none':{'value':2,'modifiedAt':2},'urn:ds:1':{'value':3}},'h':{'@none':{'value':2,'modifiedAt':2}},'c':{'@none':{'value':4}}}",
      "{'id':'urn:B1','type':'B','expiresAt':9,'t':{'@none':{'value':2,'modifiedAt':2},'urn:ds:1':{'value':3}},'h':{'@none':{'value':1,'modifiedAt':9}},'scope':'/a','c':{'@none':{'value':4}}}" },
    // Expired: not taken, and out if it is there
    { "{'id':'urn:B1'}",
      "{'t':{'@none':{" PAST "}}}",
      "{'id':'urn:B1'}" },
    { "{'t':{'@none':{" PAST ",'value':1}}}",
      "{'t':{'@none':{'value':2}}}",
      "{'t':{'@none':{'value':2}}}" },
    { "{'t':{'@none':{" PAST ",'value':1},'urn:ds:1':{'value':3}}}",
      "{'t':{'@none':{" PAST ",'value':2}}}",
      "{'t':{'urn:ds:1':{'value':3}}}" },
    { "{'id':'urn:B1','t':{'@none':{" PAST ",'value':1}}}",
      "{'t':{'@none':{" PAST ",'value':2}}}",
      "{'id':'urn:B1'}" },
    { "[]", "{}", "[]" },
    { "{}", "[]", "{}" }
  };

  testInit();
  for (int clone = 0; clone < 2; clone++)
  {
    for (int i = 0; i < (int) (sizeof(v) / sizeof(v[0])); i++)
    {
      CorNode* destP = J(v[i].have);
      CorNode* srcP  = J(v[i].new);
      ldDistMergeSourceInto(destP, srcP, NOW, &corRest.kalloc, clone == 1);
      COR_CHECK_STR(S(destP), v[i].out);
      if (clone == 1)
        COR_CHECK_STR(S(srcP), v[i].new);           // whole
    }
  }
  ldDistMergeSourceInto(NULL, J("{}"), NOW, &corRest.kalloc, false);
  ldDistMergeSourceInto(J("{}"), NULL, NOW, &corRest.kalloc, false);
  testRequestEnd();
}
