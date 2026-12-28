//
// FILE            ldInitTest.c
//
// AUTHOR          Ken Zangelin
//
// Copyright 2026 Seamware
// SPDX-License-Identifier: Apache-2.0
// The start of the library, its terms, and the checks it gives the @context library: ldInit.c, ldCoreTermIds.c, ...
#include "testNgsild.B.h"               // bInit, bTree, bText, bError

#include "corJsonld/corLdExpand.h"      // corLdExpand
#include "corJsonld/corLdCompactTree.h" // corLdCompactTree
#include "corNgsild/ldInit.h"           // ldInit, ldCleanup, ldTypedValueCheck
#include "corNgsild/ldServiceDescription.h"  // ldServiceDescription*
#include "corNgsild/ldTermClass.h"      // ldTermClass, LD_TC_*
#include "corNgsild/ldTermId.h"         // ldTermId



COR_TEST(init)
{
  bInit();
  COR_CHECK_INT(ldInit(), 0);                           // again
  ldCleanup();
  ldCleanup();
  COR_CHECK_INT(ldInit(), 0);
  COR_CHECK(corNgsildVersion[0] != 0);
}

COR_TEST(coreTermIdsOfAContextWithoutTheExtensions)     // the core context has no term without an id: also without them
{
  static CorAlloc arena;
  corAllocBufferInit(&arena, NULL, 0, 64 * 1024, NULL, "contexts");
  COR_CHECK_INT(ldCoreTermIdsInit(&arena), -1);         // no core context at all
  corLdInit(&arena, NULL, bDownload, NULL);
  COR_CHECK_INT(ldCoreTermIdsInit(&arena), 0);

  static const CorLdCoreTerm unknownV[] = { { "aTermWithoutId", NULL }, { NULL, NULL } };
  corLdCoreTermsAdd(unknownV, &arena);
  COR_CHECK_INT(ldCoreTermIdsInit(&arena), -1);         // found at the start, not by a request
}

COR_TEST(coreTermWithoutName)
{
  const char* savedP = ldCoreTermNameV[CorTermValue];

  ldCoreTermNameV[CorTermValue] = NULL;
  COR_CHECK_INT(ldCoreTermIdsInit(NULL), -1);
  ldCoreTermNameV[CorTermValue] = savedP;
}

COR_TEST(coreTermNamesAreDifferent)
{
  COR_CHECK_STR(ldCoreTermNameV[CorTermId], "id");
  for (int a = 1; a < CorTermLast; a++)
  {
    for (int b = a + 1; b < CorTermLast; b++)
    {
      if (strcmp(ldCoreTermNameV[a], ldCoreTermNameV[b]) == 0)
        COR_CHECK_STR(ldCoreTermNameV[a], "only once");
    }
  }
}

COR_TEST(extensionTerms)
{
  static CorAlloc arena;
  corAllocBufferInit(&arena, NULL, 0, 64 * 1024, NULL, "contexts");
  COR_CHECK_INT(ldExtensionTermsAdd(&arena), -1);       // no core context yet
  COR_CHECK_INT(ldTemporalTermsAdd(&arena), -1);
  COR_CHECK(ldTemporalProperty == false);
  corLdInit(&arena, NULL, bDownload, NULL);
  COR_CHECK(corLdCoreLookup("oneshot") == NULL);
  COR_CHECK_INT(ldExtensionTermsAdd(&arena), 0);
  COR_CHECK_INT(ldExtensionTermsAdd(&arena), 0);
  COR_CHECK(corLdCoreLookup("oneshot") != NULL);
  COR_CHECK_INT(ldTemporalTermsAdd(&arena), 0);
  COR_CHECK(ldTemporalProperty);
  COR_CHECK_STR(corLdCoreLookup("dateTimeValue")->type, "DateTime");
}

COR_TEST(termClasses)
{
  bInit();
#define CLASS(term)  ldTermClass[ldTermId(bTree("{'" term "':1}")->value.head)]
  COR_CHECK_INT(CLASS("id"),          LD_TC_ENTITY_MEMBER);
  COR_CHECK_INT(CLASS("type"),        LD_TC_ENTITY_MEMBER);
  COR_CHECK_INT(CLASS("scope"),       LD_TC_ENTITY_MEMBER);
  COR_CHECK_INT(CLASS("createdAt"),   LD_TC_ENTITY_MEMBER | LD_TC_SYS_ATTR);
  COR_CHECK_INT(CLASS("modifiedAt"),  LD_TC_ENTITY_MEMBER | LD_TC_SYS_ATTR);
  COR_CHECK_INT(CLASS("expiresAt"),   LD_TC_ENTITY_MEMBER);
  COR_CHECK_INT(CLASS("objectList"),  LD_TC_VALUE_KEY);
  COR_CHECK_INT(CLASS("timeValue"),   LD_TC_VALUE_KEY);
  COR_CHECK_INT(CLASS("unitCode"),    LD_TC_SUBATTR_ONLY);
  COR_CHECK_INT(CLASS("location"),    LD_TC_WELL_KNOWN_GEO);
  COR_CHECK_INT(CLASS("description"), 0);
}



// -----------------------------------------------------------------------------
//
// Names - TS 104-175 § 5.2.2.3
//
static const char* nameOf(const char* name)
{
  char text[256];

  snprintf(text, sizeof(text), "{'id':'urn:E1','type':'T','%s':{'type':'Property','value':1}}", name);
  bEntity(text);
  return bError();
}

COR_TEST(attributeNames)
{
#define BAD_NAME "400 Invalid Attribute Name"
  COR_CHECK_STR(nameOf("P"),            "none");
  COR_CHECK_STR(nameOf("zA0_9"),        "none");
  COR_CHECK_STR(nameOf("a:b"),          "none");
  COR_CHECK_STR(nameOf("\xc3\xa5r"),    "none");
  COR_CHECK_STR(nameOf("a\xc3\xa5"),    "none");
  COR_CHECK_STR(nameOf("9a"),           BAD_NAME);
  COR_CHECK_STR(nameOf("_a"),           BAD_NAME);
  COR_CHECK_STR(nameOf("[a"),           BAD_NAME);
  COR_CHECK_STR(nameOf("a b"),          BAD_NAME);
  COR_CHECK_STR(nameOf("a-b"),          BAD_NAME);
  COR_CHECK_STR(nameOf("a.b"),          BAD_NAME);
  COR_CHECK_STR(nameOf("a["),           BAD_NAME);
  COR_CHECK_STR(nameOf("a{"),           BAD_NAME);
  COR_CHECK_STR(nameOf("a;"),           BAD_NAME);
  COR_CHECK_STR(nameOf("a=1"),          BAD_NAME);
  COR_CHECK_STR(nameOf("@a"),           "400 Invalid Member Name");
}

COR_TEST(typeSelectionIsNoName)                         // § 7.2.2: checked by the parser of type selections
{
  bInit();
  corLdExpand(NULL, "(A|B)&C", &corRest.kalloc, NULL, NULL);
  COR_CHECK_STR(bError(), "none");
  corLdExpand(NULL, "A,B", &corRest.kalloc, NULL, NULL);
  COR_CHECK_STR(bError(), "none");
}



// -----------------------------------------------------------------------------
//
// ldTypedValueCheck - the lexical forms of XML Schema Part 2
//
static const char* typed(const char* datatype, const char* value)
{
  static char buf[256];
  char        prefixed[128];
  CorNode*    valueP = bTree(value);

  snprintf(prefixed, sizeof(prefixed), "xsd:%s", datatype);
  bool ok1 = ldTypedValueCheck("P", prefixed, valueP, true);
  snprintf(buf, sizeof(buf), "%s", ok1 ? "OK" : strchr(corRest.out.problemDetail, '@'));
  COR_CHECK_STR(bError(), ok1 ? "none" : "400 Invalid Value Object");
  snprintf(prefixed, sizeof(prefixed), "http://www.w3.org/2001/XMLSchema#%s", datatype);
  COR_CHECK(ldTypedValueCheck("P", prefixed, valueP, false) == ok1);
  COR_CHECK_STR(bError(), ok1 ? "none" : "400 Invalid Value");
  return buf;
}

COR_TEST(typedTimes)
{
#define NOT_DATETIME "@value' is not a valid ISO 8601 dateTime"
#define NOT_DATE     "@value' is not a valid xsd:date (YYYY-MM-DD)"
#define NOT_TIME     "@value' is not a valid xsd:time (HH:MM:SS)"
  COR_CHECK_STR(typed("dateTime",      "'2026-01-02T03:04:05Z'"),  "OK");
  COR_CHECK_STR(typed("dateTimeStamp", "'2026-01-02T03:04:05Z'"),  "OK");
  COR_CHECK_STR(typed("dateTime",      "'2026-01-02'"),            NOT_DATETIME);
  COR_CHECK_STR(typed("dateTime",      "7"),                       NOT_DATETIME);

  COR_CHECK_STR(typed("date", "'2026-01-02'"),    "OK");
  COR_CHECK_STR(typed("date", "'2024-02-29'"),    "OK");
  COR_CHECK_STR(typed("date", "'2026-1-2'"),      NOT_DATE);
  COR_CHECK_STR(typed("date", "'2026/01/02'"),    NOT_DATE);
  COR_CHECK_STR(typed("date", "7"),               NOT_DATE);
  COR_CHECK_STR(typed("date", "'2026-99-99'"),    NOT_DATE);
  COR_CHECK_STR(typed("date", "'2026-02-29'"),    NOT_DATE);
  COR_CHECK_STR(typed("date", "'abcd-ef-gh'"),    NOT_DATE);

  COR_CHECK_STR(typed("time", "'03:04:05'"),        "OK");
  COR_CHECK_STR(typed("time", "'03:04:05.123Z'"),   "OK");
  COR_CHECK_STR(typed("time", "'03:04:05+02:00'"),  "OK");
  COR_CHECK_STR(typed("time", "'03:04'"),           NOT_TIME);
  COR_CHECK_STR(typed("time", "'03-04-05'"),        NOT_TIME);
  COR_CHECK_STR(typed("time", "7"),                 NOT_TIME);
  COR_CHECK_STR(typed("time", "'99:99:99'"),        NOT_TIME);
  COR_CHECK_STR(typed("time", "'ab:cd:ef'"),        NOT_TIME);
  COR_CHECK_STR(typed("time", "'03:04:05 noon'"),   NOT_TIME);
}

COR_TEST(typedNumbers)
{
#define NOT_INTEGER "@value' is not a valid integer"
#define NOT_NUMBER  "@value' is not a valid number"
  const char* integerV[] = { "integer", "int", "long", "short", "byte", "nonNegativeInteger", "positiveInteger" };
  const char* numberV[]  = { "double", "decimal", "float" };

  for (int i = 0; i < 7; i++)
  {
    COR_CHECK_STR(typed(integerV[i], "7"),      "OK");
    COR_CHECK_STR(typed(integerV[i], "'7'"),    "OK");
    COR_CHECK_STR(typed(integerV[i], "'+07'"),  "OK");
    COR_CHECK_STR(typed(integerV[i], "7.5"),    NOT_INTEGER);
    COR_CHECK_STR(typed(integerV[i], "''"),     NOT_INTEGER);
    COR_CHECK_STR(typed(integerV[i], "'-'"),    NOT_INTEGER);
    COR_CHECK_STR(typed(integerV[i], "'7a'"),   NOT_INTEGER);
    COR_CHECK_STR(typed(integerV[i], "'7 '"),   NOT_INTEGER);
    COR_CHECK_STR(typed(integerV[i], "'7.0'"),  NOT_INTEGER);
    COR_CHECK_STR(typed(integerV[i], "true"),   NOT_INTEGER);
  }

  for (int i = 0; i < 3; i++)
  {
    COR_CHECK_STR(typed(numberV[i], "7"),         "OK");
    COR_CHECK_STR(typed(numberV[i], "7.5"),       "OK");
    COR_CHECK_STR(typed(numberV[i], "'-7.5'"),    "OK");
    COR_CHECK_STR(typed(numberV[i], "'.5'"),      "OK");
    COR_CHECK_STR(typed(numberV[i], "'5.'"),      "OK");
    COR_CHECK_STR(typed(numberV[i], "'+1.5e-3'"), "OK");
    COR_CHECK_STR(typed(numberV[i], "'1E3'"),     "OK");
    COR_CHECK_STR(typed(numberV[i], "'1e+3'"),    "OK");
    COR_CHECK_STR(typed(numberV[i], "''"),        NOT_NUMBER);
    COR_CHECK_STR(typed(numberV[i], "'.'"),       NOT_NUMBER);
    COR_CHECK_STR(typed(numberV[i], "'e3'"),      NOT_NUMBER);
    COR_CHECK_STR(typed(numberV[i], "'1e'"),      NOT_NUMBER);
    COR_CHECK_STR(typed(numberV[i], "'1ex'"),     NOT_NUMBER);
    COR_CHECK_STR(typed(numberV[i], "'1.2.3'"),   NOT_NUMBER);
    COR_CHECK_STR(typed(numberV[i], "'0x10'"),    NOT_NUMBER);
    COR_CHECK_STR(typed(numberV[i], "[]"),        NOT_NUMBER);
  }
}

COR_TEST(typedOthers)
{
  COR_CHECK_STR(typed("boolean", "true"),           "OK");
  COR_CHECK_STR(typed("boolean", "'false'"),        "OK");
  COR_CHECK_STR(typed("boolean", "'true'"),         "OK");
  COR_CHECK_STR(typed("boolean", "'yes'"),          "@value' is not 'true' or 'false'");
  COR_CHECK_STR(typed("boolean", "7"),              "@value' is not 'true' or 'false'");
  COR_CHECK_STR(typed("anyURI",  "'urn:a:b'"),      "OK");
  COR_CHECK_STR(typed("anyURI",  "7"),              "@value' is not a valid URI");
  COR_CHECK_STR(typed("anyURI",  "'no uri'"),       "@value' is not a valid URI");
  COR_CHECK_STR(typed("hexBinary", "'zz'"),         "OK");                     // not one that is checked

  CorNode* valueP = bTree("'x'");
  COR_CHECK(ldTypedValueCheck("P", "http://a.b/Schema#integer", valueP, true));    // not XML Schema's
  COR_CHECK(ldTypedValueCheck("P", "integer", valueP, true));
  COR_CHECK(ldTypedValueCheck("P", "http://a.b/XMLSchema", valueP, true));
  COR_CHECK(ldTypedValueCheck("P", "xsd:integer", NULL, true));
  COR_CHECK(ldTypedValueCheck(NULL, "xsd:integer", valueP, true));
  COR_CHECK(ldTypedValueCheck("P", NULL, valueP, true));
}

COR_TEST(typedTermOfAContext)                           // the @type an @context gives a term
{
  bEntity("{'id':'urn:E1','type':'T','@context':{'P':{'@id':'http://a.b/P','@type':'xsd:integer'}},'P':{'type':'Property','value':1}}");
  COR_CHECK_STR(bError(), "none");
}



// -----------------------------------------------------------------------------
//
// ServiceDescription
//
static const char* service(const char* members)
{
  char text[512];
  snprintf(text, sizeof(text), "{'S':{'type':'ServiceDescription'%s}}", members);
  bool ok = ldServiceDescriptionCheck(bTree(text)->value.head);
  const char* error = bError();
  COR_CHECK_STR(ok ? "none" : "400 Invalid Attribute", error);
  return error;
}

COR_TEST(serviceDescription)
{
#define BAD_SERVICE "400 Invalid Attribute"
  COR_CHECK(ldServiceDescriptionCheck(bTree("{'S':{'type':'ServiceDescription','endpoint':'http://a'}}")->value.head) == false);
  COR_CHECK_STR(bError(), "400 Invalid Attribute Type");

  ldServiceDescriptionAccepted = true;
  COR_CHECK_STR(service(",'endpoint':'http://a'"), "none");
  COR_CHECK_STR(service(",'title':'t','description':'d','mode':'synchronous','inputSchema':{},'outputSchema':true,'endpoint':'http://a',"
                        "'serviceDescriptionInEntity':false,'createdAt':1,'modifiedAt':2"), "none");
  COR_CHECK_STR(service(",'endpoint':'http://a','mode':'asynchronous'"),           "none");
  COR_CHECK_STR(service(""),                                                       BAD_SERVICE);
  COR_CHECK_STR(service(",'endpoint':'no uri'"),                                   BAD_SERVICE);
  COR_CHECK_STR(service(",'endpoint':7"),                                          BAD_SERVICE);
  COR_CHECK_STR(service(",'endpoint':'http://a','title':7"),                       BAD_SERVICE);
  COR_CHECK_STR(service(",'endpoint':'http://a','description':7"),                 BAD_SERVICE);
  COR_CHECK_STR(service(",'endpoint':'http://a','mode':7"),                        BAD_SERVICE);
  COR_CHECK_STR(service(",'endpoint':'http://a','mode':'other'"),                  BAD_SERVICE);
  COR_CHECK_STR(service(",'endpoint':'http://a','inputSchema':'x'"),               BAD_SERVICE);
  COR_CHECK_STR(service(",'endpoint':'http://a','outputSchema':[]"),               BAD_SERVICE);
  COR_CHECK_STR(service(",'endpoint':'http://a','serviceDescriptionInEntity':1"),  BAD_SERVICE);
  COR_CHECK_STR(service(",'endpoint':'http://a','value':1"),                       BAD_SERVICE);

  COR_CHECK(ldServiceDescriptionIs(bTree("{'type':'ServiceDescription'}")));
  COR_CHECK(ldServiceDescriptionIs(bTree("{'type':'Property'}"))  == false);
  COR_CHECK(ldServiceDescriptionIs(bTree("{'type':7}"))           == false);
  COR_CHECK(ldServiceDescriptionIs(bTree("{}"))                   == false);
  COR_CHECK(ldServiceDescriptionIs(bTree("'ServiceDescription'")) == false);
  COR_CHECK(ldServiceDescriptionIs(NULL)                          == false);
}

COR_TEST(watchedInstances)                              // "attr@datasetId": the name is a term, the datasetId a URI
{
  bInit();
  CorNode* treeP = bTree("{'watchedAttributes':['P','P@urn:d:1','@urn:d:1','P@x']}");
  corLdExpandTree(treeP, NULL, &corRest.kalloc);
  COR_CHECK_STR(bText(treeP), "{'watchedAttributes':['^P','^P@urn:d:1','@urn:d:1','P@x']}");
  corLdCompactTree(treeP, &corRest.kalloc);
  COR_CHECK_STR(bText(treeP), "{'watchedAttributes':['P','P@urn:d:1','@urn:d:1','P@x']}");
}
