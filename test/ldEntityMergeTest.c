//
// FILE            ldEntityMergeTest.c
//
// AUTHOR          Ken Zangelin
//
// Copyright 2026 Seamware
// SPDX-License-Identifier: Apache-2.0
//
#include "testNgsild.B.h"               // bDb, bFragment, bSorted, ...

#include "corNgsild/ldEntityMerge.h"    // ldEntityMerge, ldEntityFragmentApply, ldEntityReplaceReport



static LdMergeReport report;



// -----------------------------------------------------------------------------
//
// merged - the entity after a Merge Entity at T1, as text; reported - the changes of it: "<attribute> <reason>, ..."
//
static const char* mergedTree(CorNode* targetP, CorNode* fragmentP)
{
  if (ldEntityMerge(targetP, fragmentP, &report, B_NOW + 1, corRest.kallocP) == false)
    return bError();
  return bSorted(targetP);
}

static const char* merged(const char* entity, const char* fragment)
{
  CorNode* targetP = bDb(entity);
  return mergedTree(targetP, bFragment(fragment));
}

static const char* applied(const char* entity, const char* fragment)
{
  CorNode* targetP   = bDb(entity);
  CorNode* fragmentP = bFragment(fragment);

  if (ldEntityFragmentApply(targetP, fragmentP, &report, B_NOW + 1, corRest.kallocP) == false)
    return bError();
  return bSorted(targetP);
}

static const char* reported(void)
{
  static char buf[1024];
  int         len = 0;

  buf[0] = 0;
  if (report.changes != NULL)
  {
    for (CorNode* cP = report.changes->value.head; cP != NULL; cP = cP->next)
    {
      const char* attr = corTreeLookup(cP, "attr")->value.s;

      if (strncmp(attr, B_PREFIX, sizeof(B_PREFIX) - 1) == 0)
        attr += sizeof(B_PREFIX) - 1;
      len += snprintf(&buf[len], sizeof(buf) - len, "%s%s %s%s", (len > 0) ? ", " : "", attr, corTreeLookup(cP, "reason")->value.s,
                      (corTreeLookup(cP, "preValue") != NULL) ? "+pre" : "");
    }
  }
  return buf;
}

#define E(attrs)  "{'id':'urn:E1','type':'T'" attrs "}"
#define HEAD(m)   "'createdAt':T0,'id':'urn:E1','modifiedAt':" m ",'type':'^T'}"
#define P(c, m)   "'createdAt':" c ",'modifiedAt':" m ",'type':'Property'"
#define CHANGE    "400 Attribute Type Change"
#define TWO       ",'P':[{'type':'Property','value':1},{'type':'Property','value':2,'datasetId':'urn:d:1'}]"



// -----------------------------------------------------------------------------
//
// TS 104-175 § 8.4.3, the two examples
//
COR_TEST(specExample1)
{
  COR_CHECK_STR(merged(E(",'temperature':{'type':'Property','value':25,'unitCode':'CEL','observedAt':'2022-03-14T01:59:26.535Z'}"),
                       "{'temperature':{'type':'Property','value':100,'observedAt':'2022-03-14T13:00:00.000Z'}}"),
                "{'^temperature':{'@none':{'createdAt':T0,'modifiedAt':T1,'observedAt':1647262800000000000,'type':'Property','unitCode':'CEL',"
                "'value':100}}," HEAD("T1"));
  COR_CHECK_STR(reported(), "temperature attributeModified+pre");
  COR_CHECK_STR(bSorted(corTreeLookup(report.changes->value.head, "preValue")),
                "{'@none':{'createdAt':T0,'modifiedAt':T0,'observedAt':1647223166535000000,'type':'Property','unitCode':'CEL','value':25}}");
}

COR_TEST(specExample2)
{
  COR_CHECK_STR(merged(E(",'address':{'type':'Property','value':{'street':'Strasse des 17. Juni','city':'Berlin','country':'Germany'}}"),
                       "{'address':{'type':'Property','value':{'street':'Pariser Platz','country':'urn:ngsi-ld:null'}}}"),
                "{'^address':{'@none':{" P("T0", "T1") ",'value':{'^city':'Berlin','^street':'Pariser Platz'}}}," HEAD("T1"));
}



// -----------------------------------------------------------------------------
//
// The value of a Property is the user's JSON: no member of it means anything to NGSI-LD (§ 5.2.2.5), whatever its name
//
COR_TEST(valueMembersNamedLikeAttributeMembers)
{
  COR_CHECK_STR(merged(E(",'doc':{'value':{'name':'a','createdAt':'monday','modifiedAt':'tuesday'}}"),
                       "{'doc':{'type':'Property','value':{'createdAt':'friday','modifiedAt':'saturday'}}}"),
                "{'^doc':{'@none':{" P("T0", "T1") ",'value':{'^name':'a','createdAt':'friday','modifiedAt':'saturday'}}}," HEAD("T1"));

  COR_CHECK_STR(merged(E(",'doc':{'value':{'release':{'modifiedAt':'tuesday','n':1}}}"),
                       "{'doc':{'type':'Property','value':{'release':{'n':2}}}}"),
                "{'^doc':{'@none':{" P("T0", "T1") ",'value':{'^release':{'^n':2,'modifiedAt':'tuesday'}}}}," HEAD("T1"));

  COR_CHECK_STR(merged(E(",'doc':{'value':{'cell':{'type':'number','value':3,'width':10}}}"),
                       "{'doc':{'type':'Property','value':{'cell':{'value':'urn:ngsi-ld:null'}}}}"),
                "{'^doc':{'@none':{" P("T0", "T1") ",'value':{'^cell':{'^width':10,'type':'^number'}}}}," HEAD("T1"));
}



// -----------------------------------------------------------------------------
//
// An NGSI-LD Null removes (§ 5.4.1). Where there is nothing to remove it is not stored either (RFC 7396: what a patch
// adds is that patch applied to nothing)
//
COR_TEST(nullIsNeverStored)
{
  COR_CHECK_STR(merged(E(",'P':{'value':{'a':1}}"), "{'P':{'type':'Property','value':{'b':{'c':2,'d':'urn:ngsi-ld:null'}}}}"),
                "{'^P':{'@none':{" P("T0", "T1") ",'value':{'^a':1,'^b':{'^c':2}}}}," HEAD("T1"));
  COR_CHECK_STR(merged(E(",'P':{'value':{'a':1}}"), "{'P':{'type':'Property','value':{'a':{'c':2,'d':'urn:ngsi-ld:null'}}}}"),
                "{'^P':{'@none':{" P("T0", "T1") ",'value':{'^a':{'^c':2}}}}," HEAD("T1"));
  COR_CHECK_STR(merged(E(""), "{'P':{'type':'Property','value':{'c':2,'d':'urn:ngsi-ld:null'}}}"),
                "{'^P':{'@none':{" P("T1", "T1") ",'value':{'^c':2}}}," HEAD("T1"));
  COR_CHECK_STR(merged(E(""), "{'P':{'type':'Property','value':1,'providedBy':'urn:ngsi-ld:null','unitCode':'urn:ngsi-ld:null'}}"),
                "{'^P':{'@none':{" P("T1", "T1") ",'value':1}}," HEAD("T1"));
  COR_CHECK_STR(merged(E(",'P':1"), "{'P':{'type':'Property','value':1,'s':{'type':'Property','value':'urn:ngsi-ld:null'}}}"),
                "{'^P':{'@none':{" P("T0", "T1") ",'value':1}}," HEAD("T1"));
  COR_CHECK_STR(merged(E(",'P':1"), "{'P':{'type':'Property','value':1,'datasetId':'urn:d:1','s':{'type':'Property','value':2,'t':'urn:ngsi-ld:null'}}}"),
                "{'^P':{'@none':{" P("T0", "T0") ",'value':1},'urn:d:1':{'^s':{" P("T1", "T1") ",'value':2}," P("T1", "T1") ",'value':1}}," HEAD("T1"));
}

COR_TEST(nullInAnArrayIsAValue)                         // RFC 7396: an array is replaced, and nothing looks into it
{
  COR_CHECK_STR(merged(E(",'P':{'value':[1,2]}"), "{'P':{'type':'Property','value':['urn:ngsi-ld:null',3]}}"),
                "{'^P':{'@none':{" P("T0", "T1") ",'value':['urn:ngsi-ld:null',3]}}," HEAD("T1"));
}

COR_TEST(nullOfAnAttribute)
{
  COR_CHECK_STR(merged(E(",'P':1,'Q':2"), "{'P':'urn:ngsi-ld:null'}"), "{'^Q':{'@none':{" P("T0", "T0") ",'value':2}}," HEAD("T1"));
  COR_CHECK_STR(reported(), "P attributeDeleted+pre");

  COR_CHECK_STR(merged(E(",'P':1"), "{'P':{'type':'Property','value':'urn:ngsi-ld:null'}}"), "{" HEAD("T1"));
  COR_CHECK_STR(reported(), "P attributeDeleted+pre");

  COR_CHECK_STR(merged(E(",'P':{'type':'Relationship','object':'urn:x:1'}"), "{'P':{'type':'Relationship','object':'urn:ngsi-ld:null'}}"), "{" HEAD("T1"));
  COR_CHECK_STR(merged(E(",'P':{'type':'LanguageProperty','languageMap':{'en':'hi','es':'hola'}}"),
                       "{'P':{'type':'LanguageProperty','languageMap':{'@none':'urn:ngsi-ld:null'}}}"), "{" HEAD("T1"));
  COR_CHECK_STR(reported(), "P attributeDeleted+pre");

  COR_CHECK_STR(merged(E(""), "{'P':'urn:ngsi-ld:null'}"), "{" HEAD("T0"));                                      // nothing changed
  COR_CHECK_STR(reported(), "");
  COR_CHECK_STR(merged(E(""), "{'P':{'type':'Property','value':'urn:ngsi-ld:null'}}"), "{" HEAD("T0"));
  COR_CHECK_STR(reported(), "");
}

COR_TEST(nullOfAnInstance)
{
  COR_CHECK_STR(merged(E(TWO), "{'P':{'type':'Property','value':'urn:ngsi-ld:null','datasetId':'urn:d:1'}}"),
                "{'^P':{'@none':{" P("T0", "T0") ",'value':1}}," HEAD("T1"));
  COR_CHECK_STR(reported(), "P attributeModified+pre");
  COR_CHECK_STR(merged(E(TWO), "{'P':{'type':'Property','value':'urn:ngsi-ld:null'}}"),
                "{'^P':{'urn:d:1':{" P("T0", "T0") ",'value':2}}," HEAD("T1"));
  COR_CHECK_STR(merged(E(TWO), "{'P':{'type':'Property','value':'urn:ngsi-ld:null','datasetId':'urn:d:2'}}"),    // not there
                "{'^P':{'@none':{" P("T0", "T0") ",'value':1},'urn:d:1':{" P("T0", "T0") ",'value':2}}," HEAD("T0"));
  COR_CHECK_STR(mergedTree(bDb(E(TWO)), bTree("{'^P':{'urn:d:1':'urn:ngsi-ld:null','urn:d:2':'urn:ngsi-ld:null'}}")),
                "{'^P':{'@none':{" P("T0", "T0") ",'value':1}}," HEAD("T1"));
}

COR_TEST(nullOfASubAttribute)
{
#define SUBS  ",'P':{'value':1,'unitCode':'CEL','observedAt':'2022-03-14T13:00:00Z','s':{'type':'Property','value':2,'t':3},'r':{'type':'Relationship','object':'urn:x:1'}}"
  COR_CHECK_STR(merged(E(SUBS), "{'P':{'type':'Property','unitCode':'urn:ngsi-ld:null','observedAt':'urn:ngsi-ld:null','s':'urn:ngsi-ld:null',"
                                "'r':{'type':'Relationship','object':'urn:ngsi-ld:null'},'none':'urn:ngsi-ld:null'}}"),
                "{'^P':{'@none':{" P("T0", "T1") ",'value':1}}," HEAD("T1"));
  COR_CHECK_STR(merged(E(",'P':{'value':1,'s':{'type':'Property','value':2,'t':3}}"), "{'P':{'s':{'type':'Property','t':{'type':'Property','value':'urn:ngsi-ld:null'}}}}"),
                "{'^P':{'@none':{'^s':{" P("T0", "T1") ",'value':2}," P("T0", "T1") ",'value':1}}," HEAD("T1"));
}



// -----------------------------------------------------------------------------
//
// Instances: only the one with the same datasetId is merged, another is added (§ 8.4.3) - with its value
//
COR_TEST(instances)
{
  COR_CHECK_STR(merged(E(TWO), "{'P':{'type':'Property','value':5,'datasetId':'urn:d:1'}}"),
                "{'^P':{'@none':{" P("T0", "T0") ",'value':1},'urn:d:1':{" P("T0", "T1") ",'value':5}}," HEAD("T1"));
  COR_CHECK_STR(merged(E(TWO), "{'P':[{'type':'Property','value':6,'datasetId':'urn:d:2'},{'type':'Property','value':7}]}"),
                "{'^P':{'@none':{" P("T0", "T1") ",'value':7},'urn:d:1':{" P("T0", "T0") ",'value':2},'urn:d:2':{" P("T1", "T1") ",'value':6}}," HEAD("T1"));
  COR_CHECK_STR(merged(E(TWO), "{'P':{'type':'Property','unitCode':'CEL','datasetId':'urn:d:2'}}"), "400 Missing Value");
  COR_CHECK_STR(merged(E(TWO), "{'Q':{'type':'Property','unitCode':'CEL'}}"), "400 Missing Value");
  COR_CHECK_STR(merged(E(TWO), "{'Q':{'type':'Property','unitCode':'CEL','datasetId':'urn:d:2'}}"), "400 Missing Value");
}

COR_TEST(newAttribute)
{
  COR_CHECK_STR(merged(E(""), "{'P':{'type':'Property','value':5,'s':{'object':'urn:x:1'}}}"),
                "{'^P':{'@none':{'^s':{'createdAt':T1,'modifiedAt':T1,'type':'Relationship','value':'urn:x:1'}," P("T1", "T1") ",'value':5}}," HEAD("T1"));
  COR_CHECK_STR(reported(), "P attributeCreated");
}

COR_TEST(typeOfAnAttributeNeverChanges)                 // § 10.2.5.4
{
  COR_CHECK_STR(merged(E(",'P':1"), "{'P':{'type':'Relationship','object':'urn:x:1'}}"), "400 Attribute Type Change");
  COR_CHECK_STR(mergedTree(bTree("{'^P':{'a':1,'b':{},'c':{'type':'What'}}}"),
                           bTree("{'^P':{'a':{'type':'Property','value':1},'b':{'type':'Property','value':1},'c':{'type':'Property','value':1}}}")),
                "{'^P':{'a':{'type':'Property','value':1},'b':{'modifiedAt':T1,'type':'Property','value':1},'c':{'modifiedAt':T1,'type':'Property','value':1}},"
                "'modifiedAt':T1}");
}



// -----------------------------------------------------------------------------
//
// A ServiceDescription has no value, and its schemas are the user's JSON
//
COR_TEST(serviceDescription)
{
#define SERVICE(schema) "{'type':'ServiceDescription','endpoint':'http://a.b/c','inputSchema':" schema "}"
#define STORED(schema)  "{'^S':{'@none':{'createdAt':T0,'endpoint':'http://a.b/c','inputSchema':" schema ",'modifiedAt':T1,'type':'ServiceDescription'}},"
  COR_CHECK_STR(merged(E(",'S':" SERVICE("{'type':'object','modifiedAt':'x','properties':{'a':{'value':1}}}")),
                       "{'S':" SERVICE("{'type':'object','modifiedAt':'y','properties':{'a':{'value':'urn:ngsi-ld:null'}}}") "}"),
                STORED("{'modifiedAt':'y','properties':{'a':{}},'type':'object'}") HEAD("T1"));
  COR_CHECK_STR(reported(), "S attributeModified+pre");

  COR_CHECK_STR(merged(E(""), "{'S':" SERVICE("{'a':{'value':'urn:ngsi-ld:null'}}") "}"),
                "{'^S':{'@none':{'createdAt':T1,'endpoint':'http://a.b/c','inputSchema':{'a':{}},'modifiedAt':T1,'type':'ServiceDescription'}}," HEAD("T1"));
  COR_CHECK_STR(reported(), "S attributeCreated");

  COR_CHECK_STR(merged(E(",'S':" SERVICE("true")), "{'S':'urn:ngsi-ld:null'}"),               "{" HEAD("T1"));
  COR_CHECK_STR(merged(E(",'S':" SERVICE("true")), "{'S':{'type':'Property','value':1}}"),    CHANGE);
  COR_CHECK_STR(merged(E(",'S':1"),                "{'S':" SERVICE("true") "}"),              CHANGE);
}



// -----------------------------------------------------------------------------
//
// The members of an Entity: types are added, a scope is replaced (§ 10.2.9.4), expiresAt replaced
//
COR_TEST(entityType)
{
#define TYPED(t, m)  "{'createdAt':T0,'id':'urn:E1','modifiedAt':" m ",'type':" t "}"
  COR_CHECK_STR(merged(E(""), "{'type':'U'}"),            TYPED("['^T','^U']", "T1"));
  COR_CHECK_STR(reported(), "type entityModified");
  COR_CHECK_STR(merged(E(""), "{'type':'T'}"),            TYPED("'^T'", "T0"));
  COR_CHECK_STR(reported(), "");
  COR_CHECK_STR(merged(E(""), "{'type':['U','T','V']}"),  TYPED("['^T','^U','^V']", "T1"));
  COR_CHECK_STR(merged(E(""), "{'type':['U','U']}"),      TYPED("['^T','^U']", "T1"));                       // a set: each once
  COR_CHECK_STR(merged("{'id':'urn:E1','type':['T','U']}", "{'type':['U','V']}"),  TYPED("['^T','^U','^V']", "T1"));

  CorNode* targetP = bTree("{'id':'urn:E1'}");                                                                  // no type yet
  CorNode* typesP  = bTree("{'type':['^U',1]}");                                                                // and one that is no string
  COR_CHECK_STR(mergedTree(targetP, bTree("{'type':'^U'}")), "{'id':'urn:E1','modifiedAt':T1,'type':'^U'}");
  COR_CHECK_STR(mergedTree(targetP, typesP),                 "{'id':'urn:E1','modifiedAt':T1,'type':'^U'}");
}

COR_TEST(manyTypes)                                     // every one is added
{
  char fragment[2048];
  int  len = snprintf(fragment, sizeof(fragment), "{'type':[");

  for (int i = 0; i < 100; i++)
    len += snprintf(&fragment[len], sizeof(fragment) - len, "%s'T%d'", (i == 0) ? "" : ",", i);
  snprintf(&fragment[len], sizeof(fragment) - len, "]}");

  CorNode* targetP = bDb(E(""));
  mergedTree(targetP, bFragment(fragment));

  int n = 0;
  for (CorNode* tP = corTreeLookup(targetP, "type")->value.head; tP != NULL; tP = tP->next)
    ++n;
  COR_CHECK_INT(n, 101);
}

COR_TEST(entityScope)
{
#define SCOPED(s, m)  "{'createdAt':T0,'id':'urn:E1','modifiedAt':" m "," s "'type':'^T'}"
  COR_CHECK_STR(merged(E(",'scope':'/a'"), "{'scope':['/b','/c']}"),        SCOPED("'scope':['/b','/c'],", "T1"));
  COR_CHECK_STR(reported(), "scope entityModified");
  COR_CHECK_STR(merged(E(""), "{'scope':'/b'}"),                            SCOPED("'scope':'/b',", "T1"));
  COR_CHECK_STR(merged(E(",'scope':'/a'"), "{'scope':'urn:ngsi-ld:null'}"), SCOPED("", "T1"));
  COR_CHECK_STR(reported(), "scope attributeDeleted");
  COR_CHECK_STR(merged(E(""), "{'scope':'urn:ngsi-ld:null'}"),              SCOPED("", "T0"));
  COR_CHECK_STR(reported(), "");
}

COR_TEST(entityExpiresAt)
{
#define EXPIRES(e, m)  "{'createdAt':T0," e "'id':'urn:E1','modifiedAt':" m ",'type':'^T'}"
#define AT(year)       "'expiresAt':'" year "-01-01T00:00:00Z'"
  COR_CHECK_STR(merged(E(""), "{" AT("2030") "}"),              EXPIRES("'expiresAt':1893456000000000000,", "T1"));
  COR_CHECK_STR(reported(), "expiresAt entityModified");
  COR_CHECK_STR(merged(E("," AT("2030")), "{" AT("2031") "}"),  EXPIRES("'expiresAt':1924992000000000000,", "T1"));
  COR_CHECK_STR(merged(E("," AT("2030")), "{'expiresAt':'urn:ngsi-ld:null'}"), EXPIRES("", "T1"));
  COR_CHECK_STR(reported(), "expiresAt attributeDeleted");
  COR_CHECK_STR(merged(E(""), "{'expiresAt':'urn:ngsi-ld:null'}"), EXPIRES("", "T0"));
}

COR_TEST(idAndTimesAreNotMerged)
{
  CorNode* targetP = bDb(E(""));
  COR_CHECK_STR(mergedTree(targetP, bTree("{'id':'urn:E2','createdAt':3,'modifiedAt':4,'@context':'http://x'}")), "{" HEAD("T0"));

  CorNode* fragmentP = bTree("{'x':1}");                // a member without a name
  fragmentP->value.head->name = NULL;
  COR_CHECK_STR(mergedTree(targetP, fragmentP), "{" HEAD("T0"));
}



// -----------------------------------------------------------------------------
//
// format=simplified: the value is of the type the attribute has (§ 10.2.9.4) - not possible: a change of its type
//
static const char* simplified(const char* attr, const char* value)
{
  char entity[512];
  char fragment[256];

  snprintf(entity,   sizeof(entity),   "{'id':'urn:E1','type':'T','P':%s}", attr);
  snprintf(fragment, sizeof(fragment), "{'P':%s}", value);

  CorNode* targetP = bDb(entity);
  if (ldEntityMerge(targetP, bFragmentAs(fragment, true), &report, B_NOW + 1, corRest.kallocP) == false)
    return bError();

  CorNode* instanceP = corTreeLookup(corTreeLookup(targetP, B_PREFIX "P"), "@none");
  corTreeChildRemove(instanceP, corTreeLookup(instanceP, "createdAt"));
  corTreeChildRemove(instanceP, corTreeLookup(instanceP, "modifiedAt"));
  return bSorted(instanceP);
}

#define IS(type, value)  "{'type':'" type "','value':" value "}"

COR_TEST(simplifiedProperty)
{
  COR_CHECK_STR(simplified("1", "2"),                                         IS("Property", "2"));
  COR_CHECK_STR(simplified("1", "[2,3]"),                                     IS("Property", "[2,3]"));
  COR_CHECK_STR(simplified("{'value':1,'unitCode':'CEL'}", "true"),           "{'type':'Property','unitCode':'CEL','value':true}");

  COR_CHECK_STR(mergedTree(bDb(E("")), bFragmentAs("{'P':2}", true)), "{'^P':{'@none':{" P("T1", "T1") ",'value':2}}," HEAD("T1"));
  COR_CHECK_STR(mergedTree(bDb(E(",'P':{'value':1,'datasetId':'urn:d:1'}")), bFragmentAs("{'P':2}", true)),
                "{'^P':{'@none':{" P("T1", "T1") ",'value':2},'urn:d:1':{" P("T0", "T0") ",'value':1}}," HEAD("T1"));
}

COR_TEST(simplifiedRelationship)
{
#define REL "{'type':'Relationship','object':'urn:x:1'}"
  COR_CHECK_STR(simplified(REL, "'urn:x:2'"),   IS("Relationship", "'urn:x:2'"));
  COR_CHECK_STR(simplified(REL, "2"),           CHANGE);
}

COR_TEST(simplifiedLanguageProperty)
{
#define LANG "{'type':'LanguageProperty','languageMap':{'en':'hi','es':'hola'}}"
  COR_CHECK_STR(simplified(LANG, "'hey'"),       "400 Missing lang");
  corNgsild.lang = "";
  COR_CHECK_STR(simplified(LANG, "'hey'"),       "400 Missing lang");
  corNgsild.lang = "@none";
  COR_CHECK_STR(simplified(LANG, "'hey'"),       IS("LanguageProperty", "{'@none':'hey','en':'hi','es':'hola'}"));
  corNgsild.lang = "en";
  COR_CHECK_STR(simplified(LANG, "'hey'"),       IS("LanguageProperty", "{'en':'hey','es':'hola'}"));
  COR_CHECK_STR(simplified(LANG, "['a','b']"),   IS("LanguageProperty", "{'en':['a','b'],'es':'hola'}"));
  COR_CHECK_STR(simplified(LANG, "1"),           CHANGE);
  COR_CHECK_STR(simplified(LANG, "['a',1]"),     CHANGE);
}

COR_TEST(simplifiedVocabProperty)
{
#define VOCAB "{'type':'VocabProperty','vocab':'go'}"
  COR_CHECK_STR(simplified(VOCAB, "'stop'"),     IS("VocabProperty", "'^stop'"));
  COR_CHECK_STR(simplified(VOCAB, "1"),          CHANGE);
}

COR_TEST(simplifiedJsonProperty)
{
#define JSON "{'type':'JsonProperty','json':{'a':1}}"
  COR_CHECK_STR(simplified(JSON, "'x'"),         IS("JsonProperty", "'x'"));
  COR_CHECK_STR(simplified(JSON, "[1,'x']"),     IS("JsonProperty", "[1,'x']"));
}

COR_TEST(simplifiedLists)
{
#define LISTP "{'type':'ListProperty','valueList':[1,2]}"
#define LISTR "{'type':'ListRelationship','objectList':['urn:x:1','urn:x:2']}"
  COR_CHECK_STR(simplified(LISTP, "[3,4,5]"),                IS("ListProperty", "[3,4,5]"));
  COR_CHECK_STR(simplified(LISTP, "3"),                      CHANGE);
  COR_CHECK_STR(simplified(LISTR, "['urn:x:3','urn:x:4']"),  IS("ListRelationship", "['urn:x:3','urn:x:4']"));
  COR_CHECK_STR(simplified(LISTR, "'urn:x:3'"),              CHANGE);
  COR_CHECK_STR(simplified(LISTR, "[3,4]"),                  "400 Invalid ListRelationship");
}

COR_TEST(simplifiedGeoProperty)
{
#define GEO(lon) "{'type':'Point','coordinates':[" lon ",2]}"
  COR_CHECK_STR(simplified(GEO("1"), GEO("3")),  IS("GeoProperty", "{'coordinates':[3,2],'type':'Point'}"));
  COR_CHECK_STR(simplified(GEO("1"), "3"),       CHANGE);
}

COR_TEST(simplifiedTemporalProperty)
{
  COR_CHECK_STR(simplified("{'type':'TemporalProperty','dateTimeValue':'2030-01-01T00:00:00Z'}", "'2031-01-01T00:00:00Z'"),
                IS("TemporalProperty", "1924992000000000000"));
  COR_CHECK_STR(simplified("{'type':'TemporalProperty','dateValue':'2030-01-01'}", "'1970-01-02'"),
                "{'@form':'Date','type':'TemporalProperty','value':86400000000000}");
  COR_CHECK_STR(simplified("{'type':'TemporalProperty','dateValue':'2030-01-01'}", "'soon'"), CHANGE);
  COR_CHECK_STR(simplified("{'type':'TemporalProperty','dateValue':'2030-01-01'}", "1"),      CHANGE);
}

COR_TEST(simplifiedOntoAnUnknownType)                   // nothing to preserve: a Property
{
  COR_CHECK_STR(mergedTree(bTree("{'^P':{'@none':{'x':1}}}"), bTree("{'^P':2}")),
                "{'^P':{'@none':{'modifiedAt':T1,'type':'Property','value':2,'x':1}},'modifiedAt':T1}");
}



// -----------------------------------------------------------------------------
//
// ?observedAt= : for each instance that had an observedAt, unless the fragment gives one (TS 104-176 § 7.3.3.2)
//
COR_TEST(observedAtParameter)
{
#define OBS(y)  "'observedAt':'" y "-01-01T00:00:00Z'"
  CorNode* targetP = bDb(E(",'P':{'value':1," OBS("2030") "},'Q':1,'R':{'value':1," OBS("2030") "}"));

  corNgsild.observedAtNs = 1700000000000000001LL;
  COR_CHECK_STR(mergedTree(targetP, bFragment("{'P':{'value':2},'Q':{'value':2},'R':{'value':2," OBS("2031") "},'S':{'value':2}}")),
                "{'^P':{'@none':{'createdAt':T0,'modifiedAt':T1,'observedAt':T1,'type':'Property','value':2}},"
                "'^Q':{'@none':{" P("T0", "T1") ",'value':2}},"
                "'^R':{'@none':{'createdAt':T0,'modifiedAt':T1,'observedAt':1924992000000000000,'type':'Property','value':2}},"
                "'^S':{'@none':{" P("T1", "T1") ",'value':2}}," HEAD("T1"));
}



// -----------------------------------------------------------------------------
//
// Not an entity, not an attribute
//
COR_TEST(badTrees)
{
  bInit();
  CorNode* objP = bTree("{}");

  COR_CHECK(ldEntityMerge(NULL, objP, &report, 1, corRest.kallocP) == false);
  COR_CHECK(ldEntityMerge(objP, NULL, &report, 1, corRest.kallocP) == false);
  COR_CHECK(ldEntityMerge(bTree("[]"), objP, &report, 1, corRest.kallocP) == false);
  COR_CHECK(ldEntityMerge(objP, bTree("[]"), &report, 1, corRest.kallocP) == false);
  COR_CHECK_STR(mergedTree(bTree("{'^P':1}"), bTree("{'^P':{'@none':{'value':1}}}")), "400 Invalid Attribute");
  COR_CHECK(ldEntityMerge(objP, bTree("{'^P':{'@none':{'value':1}}}"), NULL, B_NOW, corRest.kallocP) == true);
  COR_CHECK_STR(bSorted(objP), "{'^P':{'@none':{'value':1}},'modifiedAt':T0}");

  corNgsild.observedAtNs = 1;                           // instances that are no objects, in the fragment and in the entity
  COR_CHECK_STR(mergedTree(bTree("{'^P':{'@none':{'value':1},'urn:d:1':3}}"), bTree("{'^P':{'@none':5,'urn:d:1':{'value':2}}}")),
                "{'^P':{'@none':5,'urn:d:1':{'value':2}},'modifiedAt':T1}");
}



// -----------------------------------------------------------------------------
//
// ldEntityFragmentApply - as a merge, but the value is replaced whole (§ 8.4.2)
//
COR_TEST(applyReplacesTheValue)
{
  COR_CHECK_STR(applied(E(",'P':{'value':{'a':1,'b':2},'unitCode':'CEL','s':{'value':{'x':1}}}"), "{'P':{'type':'Property','value':{'c':3},'s':{'value':{'y':2}}}}"),
                "{'^P':{'@none':{'^s':{" P("T0", "T1") ",'value':{'^y':2}},'createdAt':T0,'modifiedAt':T1,'type':'Property','unitCode':'CEL','value':{'^c':3}}},"
                HEAD("T1"));
  COR_CHECK_STR(applied(E(",'P':1"), "{'P':{'type':'Property','value':'urn:ngsi-ld:null'}}"), "{" HEAD("T1"));
  COR_CHECK_STR(applied(E(",'P':{'value':1,'s':2}"), "{'P':{'s':{'type':'Property','value':'urn:ngsi-ld:null'}}}"),
                "{'^P':{'@none':{" P("T0", "T1") ",'value':1}}," HEAD("T1"));
  COR_CHECK_STR(applied(E(",'P':1"), "{'P':{'s':{'type':'Property','value':'urn:ngsi-ld:null'}}}"),
                "{'^P':{'@none':{" P("T0", "T0") ",'value':1}}," HEAD("T0"));
}



// -----------------------------------------------------------------------------
//
// ldEntityReplaceReport - what a Replace Entity changed
//
COR_TEST(replaceReport)
{
#define OLD "{'_id':'x','id':'urn:E1','type':'T','createdAt':1,'^P':{'@none':{'value':1}},'^Q':{'@none':{'value':2}}}"
  CorNode* oldP = bTree(OLD);
  CorNode* newP = bTree("{'_id':'x','id':'urn:E1','type':'T','createdAt':1,'^Q':{'@none':{'value':3}},'^R':{'@none':{'value':4}}}");

  report.changes = NULL;
  ldEntityReplaceReport(oldP, newP, &report);
  COR_CHECK_STR(reported(), "Q attributeModified+pre, R attributeCreated, P attributeDeleted+pre");
  COR_CHECK_STR(bText(corTreeLookup(report.changes->value.head, "preValue")), "{'@none':{'value':2}}");
  COR_CHECK_STR(bText(oldP), OLD);

  report.changes = NULL;
  ldEntityReplaceReport(NULL, newP, &report);
  ldEntityReplaceReport(oldP, NULL, &report);
  COR_CHECK(report.changes == NULL);
  ldEntityReplaceReport(oldP, newP, NULL);
}

COR_TEST(onTheHeap)                                     // a store in RAM: what is copied and not used is freed
{
  CorNode* targetP = bHeap(bDb("{'id':'urn:E1','type':'T','P':{'type':'Property','value':1}}"));

  COR_CHECK(ldEntityMerge(targetP, bFragment("{'X':{'type':'Property','value':'urn:ngsi-ld:null'}}"), NULL, B_NOW + 1, NULL));
  COR_CHECK_STR(bSorted(targetP), "{'^P':{'@none':{'createdAt':T0,'modifiedAt':T0,'type':'Property','value':1}},'createdAt':T0,'id':'urn:E1','modifiedAt':T0,'type':'^T'}");
  corTreeFree(targetP);
}

COR_TEST(entityWithoutType)                             // a tree of the caller's own: the fragment's type is added
{
  bInit();
  CorNode* targetP = bTree("{'id':'urn:E1'}");
  COR_CHECK(ldEntityMerge(targetP, bTree("{'type':'^T'}"), NULL, B_NOW + 1, &corRest.kalloc));
  COR_CHECK_STR(bSorted(targetP), "{'id':'urn:E1','modifiedAt':T1,'type':'^T'}");
}
