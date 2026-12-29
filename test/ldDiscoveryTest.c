//
// FILE            ldDiscoveryTest.c
//
// AUTHOR          Ken Zangelin
//
// Copyright 2026 Seamware
// SPDX-License-Identifier: Apache-2.0
//
#include "corNgsild/ldRegCache.h"                        // ldRegCacheItemAdd
#include "corNgsild/ldDiscovery.h"                       // ldDiscoveryRegAugmentTypes

#include "testNgsild.C.h"                                // testInit, J, S



static LdRegCache* cacheWith(const char* const* regV)
{
  LdRegCache* cacheP = ldRegCacheCreate();

  for (int i = 0; regV[i] != NULL; i++)
    ldRegCacheItemAdd(cacheP, J(regV[i]), &corRest.kalloc);

  return cacheP;
}

static const char* const regV[] =
{
  "{'id':'urn:R1','type':'ContextSourceRegistration','endpoint':'http://a','information':["
    "{'entities':[{'type':'https://example.org/Building'},{'type':'https://example.org/Tower'}],'attributeNames':['https://example.org/name','https://example.org/humidity']},"
    "{'entities':[{'type':'https://example.org/Room'}]}]}",
  "{'id':'urn:R2','type':'ContextSourceRegistration','endpoint':'http://b','mode':'auxiliary','information':["
    "{'attributeNames':['https://example.org/temperature']},"
    "{'entities':[{'type':'https://example.org/Building'}],'attributeNames':['https://example.org/name']}]}",
  NULL
};

#define LOCAL_TYPES "[{'typeIri':'https://example.org/Building','attrs':['https://example.org/name'],'attrTypes':{'https://example.org/name':['LanguageProperty']},'entityCount':3}]"
#define LOCAL_ATTRS "[{'attrIri':'https://example.org/name','typeNames':['https://example.org/Building'],'attrTypes':['LanguageProperty'],'attrCount':3}]"



COR_TEST(typesOfTheRegistrations)
{
  testInit();

  LdRegCache* cacheP = cacheWith(regV);
  CorNode*    aggP   = J("[]");

  ldDiscoveryRegAugmentTypes(NULL, cacheP, false);
  ldDiscoveryRegAugmentTypes(aggP, NULL, false);
  COR_CHECK_STR(S(aggP), "[]");

  ldDiscoveryRegAugmentTypes(aggP, cacheP, false);
  COR_CHECK_STR(S(aggP),
                "[{'typeIri':'https://example.org/Building','attrs':['https://example.org/name','https://example.org/humidity']},"
                "{'typeIri':'https://example.org/Tower','attrs':['https://example.org/name','https://example.org/humidity']},"
                "{'typeIri':'https://example.org/Room','attrs':[]}]");

  aggP = J(LOCAL_TYPES);
  ldDiscoveryRegAugmentTypes(aggP, cacheP, true);
  COR_CHECK_STR(S(M(aggP, "0")),
                "{'typeIri':'https://example.org/Building','attrs':['https://example.org/name','https://example.org/humidity'],"
                "'attrTypes':{'https://example.org/name':['LanguageProperty','Property'],'https://example.org/humidity':['Property']},'entityCount':3}");
  COR_CHECK_STR(S(M(aggP, "2")), "{'typeIri':'https://example.org/Room','attrs':[],'attrTypes':{},'entityCount':0}");

  // An entry without the attribute types: the names alone
  aggP = J("[{'typeIri':'https://example.org/Tower','attrs':[]}]");
  ldDiscoveryRegAugmentTypes(aggP, cacheP, true);
  COR_CHECK_STR(S(M(aggP, "0")), "{'typeIri':'https://example.org/Tower','attrs':['https://example.org/name','https://example.org/humidity']}");

  ldRegCacheRelease(cacheP);
}



COR_TEST(attributesOfTheRegistrations)
{
  testInit();

  LdRegCache* cacheP = cacheWith(regV);
  CorNode*    aggP   = J("[]");

  ldDiscoveryRegAugmentAttrs(NULL, cacheP, false);
  ldDiscoveryRegAugmentAttrs(aggP, NULL, false);
  ldDiscoveryRegAugmentAttrs(aggP, cacheP, false);
  COR_CHECK_STR(S(aggP), "[{'attrIri':'https://example.org/name'},{'attrIri':'https://example.org/humidity'},{'attrIri':'https://example.org/temperature'}]");

  aggP = J(LOCAL_ATTRS);
  ldDiscoveryRegAugmentAttrs(aggP, cacheP, true);
  COR_CHECK_STR(S(aggP),
                "[{'attrIri':'https://example.org/name','typeNames':['https://example.org/Building','https://example.org/Tower'],'attrTypes':['LanguageProperty','Property'],'attrCount':3},"
                "{'attrIri':'https://example.org/humidity','typeNames':['https://example.org/Building','https://example.org/Tower'],'attrTypes':['Property'],'attrCount':0},"
                "{'attrIri':'https://example.org/temperature','typeNames':[],'attrTypes':['Property'],'attrCount':0}]");

  ldRegCacheRelease(cacheP);
}



//
// A registration names as many attributes as it has: every one is available
//
COR_TEST(manyAttributes)
{
  testInit();

  CorNode* regP  = J("{'id':'urn:R1','endpoint':'http://a','information':[{'entities':[{'type':'https://example.org/Building'}],'attributeNames':[]}]}");
  CorNode* namesP = M(regP, "information|0|attributeNames");

  for (int i = 0; i < 300; i++)
  {
    char name[64];
    snprintf(name, sizeof(name), "https://example.org/a%d", i);
    corTreeChildAdd(namesP, corTreeString(corRest.kallocP, NULL, name));
  }

  LdRegCache* cacheP = ldRegCacheCreate();
  CorNode*    aggP   = J("[]");

  ldRegCacheItemAdd(cacheP, regP, &corRest.kalloc);
  ldDiscoveryRegAugmentAttrs(aggP, cacheP, true);
  COR_CHECK(M(aggP, "299") != NULL);
  COR_CHECK_STR(V(M(aggP, "299"), "attrIri"), "https://example.org/a299");

  ldRegCacheRelease(cacheP);
}



//
// TS 104-175 5.2.6.5.3: past expiresAt the registration is invalid - what it names is not available
//
COR_TEST(anExpiredRegistrationNamesNothing)
{
  static const char* const expiredV[] =
  {
    "{'id':'urn:R1','endpoint':'http://a','expiresAt':'2020-01-01T00:00:00Z','information':[{'entities':[{'type':'https://example.org/Building'}],"
    "'attributeNames':['https://example.org/name']}]}",
    NULL
  };

  testInit();

  LdRegCache* cacheP = cacheWith(expiredV);
  CorNode*    aggP   = J("[]");

  ldDiscoveryRegAugmentTypes(aggP, cacheP, true);
  ldDiscoveryRegAugmentAttrs(aggP, cacheP, true);
  COR_CHECK_STR(S(aggP), "[]");

  ldRegCacheRelease(cacheP);
}
