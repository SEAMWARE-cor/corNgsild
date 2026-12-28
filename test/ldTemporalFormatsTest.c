//
// FILE            ldTemporalFormatsTest.c
//
// AUTHOR          Ken Zangelin
//
// Copyright 2026 Seamware
// SPDX-License-Identifier: Apache-2.0
// The simplified and aggregated temporal representations (TS 104-175 § 5.3.2.6, § 5.3.2.7): ldToTemporalValues, ldToAggregatedValues
#include "testNgsild.B.h"               // bTree, bText

#include "corNgsild/ldToAggregatedValues.h"  // ldToAggregatedValues, ldIso8601DurationParse, ldAggrMethodValid
#include "corNgsild/ldToTemporalValues.h"    // ldToTemporalValues, ldTemporalEmptyAttrsAdd



// -----------------------------------------------------------------------------
//
// ldToTemporalValues
//
static const char* values(const char* instances)        // the attribute P
{
  char text[2048];
  snprintf(text, sizeof(text), "{'id':'urn:E1','type':'T','^P':%s}", instances);
  CorNode* entityP = bTree(text);
  ldToTemporalValues(entityP, NULL, &corRest.kalloc, &corRest.kalloc);
  return bText(corTreeLookup(entityP, B_PREFIX "P"));
}

#define T1 "'2026-01-01T00:00:01Z'"
#define T2 "'2026-01-01T00:00:02Z'"

COR_TEST(temporalValues)
{
#define ONE(type, member)  "[{'type':'" type "'," member ",'observedAt':" T1 "}]"
#define BOTH(type, key, v1, v2)  "[{'type':'" type "','" key "':" v1 ",'observedAt':" T1 "},{'type':'" type "','" key "':" v2 ",'observedAt':" T2 "}]"
  COR_CHECK_STR(values(BOTH("Property", "value", "1", "'x'")),         "{'type':'Property','values':[[1," T1 "],['x'," T2 "]]}");
  COR_CHECK_STR(values(BOTH("Property", "value", "[1,2]", "{'a':1}")), "{'type':'Property','values':[[[1,2]," T1 "],[{'a':1}," T2 "]]}");
  COR_CHECK_STR(values(ONE("GeoProperty", "'value':{'type':'Point','coordinates':[1,2]}")), "{'type':'GeoProperty','values':[[{'type':'Point','coordinates':[1,2]}," T1 "]]}");
  COR_CHECK_STR(values(BOTH("Relationship", "object", "'urn:a:b'", "['urn:a:b','urn:c:d']")), "{'type':'Relationship','objects':[['urn:a:b'," T1 "],[['urn:a:b','urn:c:d']," T2 "]]}");
  COR_CHECK_STR(values(ONE("LanguageProperty", "'languageMap':{'en':'x'}")),  "{'type':'LanguageProperty','languageMaps':[[{'languageMap':{'en':'x'}}," T1 "]]}");
  COR_CHECK_STR(values(ONE("JsonProperty", "'json':[1]")),                    "{'type':'JsonProperty','jsons':[[{'json':[1]}," T1 "]]}");
  COR_CHECK_STR(values(BOTH("VocabProperty", "vocab", "'^a'", "['^a',7,'^b']")), "{'type':'VocabProperty','vocabs':[[{'vocab':'a'}," T1 "],[{'vocab':['a',7,'b']}," T2 "]]}");
  COR_CHECK_STR(values(ONE("VocabProperty", "'vocab':7")),                    "{'type':'VocabProperty','vocabs':[[{'vocab':7}," T1 "]]}");
  COR_CHECK_STR(values(BOTH("ListProperty", "valueList", "[1,2]", "'urn:ngsi-ld:null'")),         "{'type':'ListProperty','valueLists':[[[1,2]," T1 "],[['urn:ngsi-ld:null']," T2 "]]}");
  COR_CHECK_STR(values(BOTH("ListRelationship", "objectList", "['urn:a:b']", "'urn:ngsi-ld:null'")), "{'type':'ListRelationship','objectLists':[[['urn:a:b']," T1 "],[['urn:ngsi-ld:null']," T2 "]]}");
  COR_CHECK_STR(values(ONE("TemporalProperty", "'dateTimeValue':" T2)),       "{'type':'TemporalProperty','dateTimeValues':[[{'dateTimeValue':" T2 "}," T1 "]]}");
  COR_CHECK_STR(values(ONE("TemporalProperty", "'dateValue':'2026-01-01'")),  "{'type':'TemporalProperty','dateValues':[[{'dateValue':'2026-01-01'}," T1 "]]}");
  COR_CHECK_STR(values(ONE("TemporalProperty", "'timeValue':'00:00:01Z'")),   "{'type':'TemporalProperty','timeValues':[[{'timeValue':'00:00:01Z'}," T1 "]]}");
  COR_CHECK_STR(values(ONE("TemporalProperty", "'x':1")),                     "{'type':'TemporalProperty','dateTimeValues':[[null," T1 "]]}");
  COR_CHECK_STR(values("[{'type':'Property','value':1}]"),                    "{'type':'Property','values':[[1,null]]}");
  COR_CHECK_STR(values("[{'value':1,'observedAt':" T1 "}]"),                  "{'type':'Property','values':[[1," T1 "]]}");
  COR_CHECK_STR(values("[]"),                                                 "{'type':'Property','values':[]}");
  COR_CHECK_STR(values("[7]"),                                                "{'type':'Property','values':[]}");
  COR_CHECK_STR(values("[7,{'type':'Property','value':1,'observedAt':" T1 "},8]"), "{'type':'Property','values':[[1," T1 "]]}");
  COR_CHECK_STR(values("{'type':'Property'}"),                                "{'type':'Property'}");
}

#define INST(n, type, member, t)  "{'type':'" type "'," member ",'datasetId':'urn:d:" n "','observedAt':" t "}"

COR_TEST(temporalValuesOfInstances)                     // "an array of JSON-LD objects separated by datasetId"
{
  COR_CHECK_STR(values("[" INST("1", "Property", "'value':1", T1) "," INST("1", "Property", "'value':2", T2) "]"),
                "{'type':'Property','datasetId':'urn:d:1','values':[[1," T1 "],[2," T2 "]]}");
  COR_CHECK_STR(values("[{'type':'Property','value':0,'observedAt':" T1 "}," INST("1", "Property", "'value':1", T1) ",{'type':'Property','value':3,'observedAt':" T2 "}," INST("1", "Property", "'value':2", T2) "]"),
                "[{'type':'Property','values':[[0," T1 "],[3," T2 "]]},{'type':'Property','datasetId':'urn:d:1','values':[[1," T1 "],[2," T2 "]]}]");
  COR_CHECK_STR(values("[{'type':'Property','value':1,'observedAt':" T1 "},{'type':'Relationship','object':'urn:a:b','observedAt':" T2 "}]"),        // replaced by one of another type
                "{'type':'Property','values':[[1," T1 "],['urn:a:b'," T2 "]]}");
  COR_CHECK_STR(values("[" INST("1", "Property", "'value':1", T1) "," INST("2", "Relationship", "'object':'urn:a:b'", T1) "," INST("3", "LanguageProperty", "'languageMap':{'en':'x'}", T1) "]"),
                "[{'type':'Property','datasetId':'urn:d:1','values':[[1," T1 "]]},{'type':'Relationship','datasetId':'urn:d:2','objects':[['urn:a:b'," T1 "]]},"
                "{'type':'LanguageProperty','datasetId':'urn:d:3','languageMaps':[[{'languageMap':{'en':'x'}}," T1 "]]}]");
}

static CorNode* manyInstances(void)                     // of 50 datasetIds, two each
{
  bInit();
  CorNode* entityP = corTreeObject(&corRest.kalloc, NULL);
  CorNode* attrP   = corTreeArray(&corRest.kalloc, "P");

  corTreeChildAdd(entityP, attrP);
  for (int i = 0; i < 100; i++)
  {
    char datasetId[32];
    snprintf(datasetId, sizeof(datasetId), "urn:d:%d", i % 50);
    CorNode* instP = corTreeObject(&corRest.kalloc, NULL);
    corTreeChildAdd(instP, corTreeString(&corRest.kalloc,  "type", "Property"));
    corTreeChildAdd(instP, corTreeInteger(&corRest.kalloc, "value", i));
    corTreeChildAdd(instP, corTreeString(&corRest.kalloc,  "datasetId", datasetId));
    corTreeChildAdd(instP, corTreeString(&corRest.kalloc,  "observedAt", "2026-01-01T00:00:01Z"));
    corTreeChildAdd(attrP, instP);
  }
  return entityP;
}

static int childCount(CorNode* containerP)
{
  int n = 0;
  for (CorNode* p = containerP->value.head; p != NULL; p = p->next)
    ++n;
  return n;
}

COR_TEST(temporalValuesOfManyInstances)
{
  CorNode* entityP = manyInstances();
  ldToTemporalValues(entityP, "", &corRest.kalloc, &corRest.kalloc);
  COR_CHECK_INT(childCount(entityP->value.head), 50);
  COR_CHECK_STR(bText(entityP->value.head->value.tail), "{'type':'Property','datasetId':'urn:d:49','values':[[49," T1 "],[99," T1 "]]}");
}

COR_TEST(temporalValuesOfEntities)
{
  CorNode* treeP = bTree("[{'id':'x','type':['A','B'],'scope':[{'type':'Property','value':'/a','modifiedAt':" T1 "}],'^P':7},8]");
  ldToTemporalValues(treeP, "modifiedAt", &corRest.kalloc, &corRest.kalloc);
  COR_CHECK_STR(bText(treeP), "[{'id':'x','type':['A','B'],'scope':{'type':'Property','values':[['/a'," T1 "]]},'^P':7},8]");
  ldToTemporalValues(NULL, NULL, &corRest.kalloc, &corRest.kalloc);
}

static const char* empties(void)
{
  CorNode* entityP = bTree("{'id':'x','^P':1}");
  ldTemporalEmptyAttrsAdd(entityP, bTree("{'^P':'Property','^Q':'Property','^R':'Relationship','^L':'LanguageProperty','^X':7}"), &corRest.kalloc);
  return bText(entityP);
}

COR_TEST(attributesWithoutInstances)
{
  char* methodV[] = { (char*) "avg", (char*) "max", NULL };
  bInit();
  COR_CHECK_STR(empties(), "{'id':'x','^P':1,'^Q':[],'^R':[],'^L':[]}");
  corNgsild.format = LdFormatTemporalValues;
  COR_CHECK_STR(empties(), "{'id':'x','^P':1,'^Q':{'type':'Property','values':[]},'^R':{'type':'Relationship','objects':[]},'^L':{'type':'LanguageProperty','languageMaps':[]}}");
  corNgsild.format = LdFormatAggregatedValues;
  COR_CHECK_STR(empties(), "{'id':'x','^P':1,'^Q':[],'^R':[],'^L':[]}");
  corNgsild.aggrMethodsV = methodV;
  COR_CHECK_STR(empties(), "{'id':'x','^P':1,'^Q':{'type':'Property','avg':[],'max':[]},'^R':{'type':'Relationship','avg':[],'max':[]},'^L':[]}");
  ldTemporalEmptyAttrsAdd(NULL, bTree("{}"), &corRest.kalloc);
  ldTemporalEmptyAttrsAdd(bTree("[]"), bTree("{}"), &corRest.kalloc);
  ldTemporalEmptyAttrsAdd(bTree("{}"), NULL, &corRest.kalloc);
}



// -----------------------------------------------------------------------------
//
// aggrPeriodDuration: P[n]Y[n]M[n]DT[n]H[n]M[n]S, P[n]W - § 5.3.2.7
//
static const char* duration(const char* text)
{
  static char buf[64];
  LdDuration  d;

  if (ldIso8601DurationParse(text, &d) == false)
    return "refused";
  snprintf(buf, sizeof(buf), "%u months, %llu s", d.months, (unsigned long long) (d.ns / 1000000000ULL));
  return buf;
}

COR_TEST(periods)
{
  COR_CHECK_STR(duration("P3Y6M4DT12H30M5S"), "42 months, 390605 s");
  COR_CHECK_STR(duration("PT4M"),             "0 months, 240 s");
  COR_CHECK_STR(duration("P2W"),              "0 months, 1209600 s");
  COR_CHECK_STR(duration("P1M"),              "1 months, 0 s");
  COR_CHECK_STR(duration("PT0S"),             "0 months, 0 s");
  COR_CHECK_STR(duration("P0D"),              "0 months, 0 s");
  COR_CHECK_STR(duration("PT0010S"),          "0 months, 10 s");
  const char* badV[] = { "", "P", "PT", "1D", "banana", "P1", "PT1", "P-1D", "P1X", "PT1D", "P1H", "P1DT1HT1M", "P1DT", "P+1D", "P 1D", "P1D1D", "P1D1Y", "PT1S1M", "P1.D", "P1DT ", "P1D " };
  for (int i = 0; i < (int) (sizeof(badV) / sizeof(badV[0])); i++)
  {
    if (strcmp(duration(badV[i]), "refused") != 0)
      COR_CHECK_STR(badV[i], "refused");
  }
  COR_CHECK_STR(duration(NULL), "refused");
}

COR_TEST(methods)
{
  const char* methodV[] = { "totalCount", "count", "distinctCount", "sum", "sumsq", "avg", "min", "max", "stddev" };
  for (int i = 0; i < 9; i++)
    COR_CHECK(ldAggrMethodValid(methodV[i]));
  COR_CHECK(ldAggrMethodValid("median") == false);
  COR_CHECK(ldAggrMethodValid("")       == false);
}



// -----------------------------------------------------------------------------
//
// ldToAggregatedValues
//
static long long at(const char* time)                   // "hh:mm:ss" of 2026-01-01
{
  int h, m, s;
  sscanf(time, "%d:%d:%d", &h, &m, &s);
  return (1767225600LL + h * 3600 + m * 60 + s) * 1000000000LL;
}

static const char* aggregated(const char* instances, const char* method, const char* period, long long from, long long to)
{
  static char text[8192];
  char*       methodV[] = { (char*) method, NULL };
  LdDuration  d         = { 0, 0 };

  COR_CHECK(ldIso8601DurationParse(period, &d));
  snprintf(text, sizeof(text), "{'id':'urn:E1','^P':%s}", instances);
  CorNode* entityP = bTree(text);
  ldToAggregatedValues(entityP, methodV, d.months, d.ns, from, to, NULL, &corRest.kalloc, &corRest.kalloc);
  return bText(corTreeLookup(entityP, B_PREFIX "P"));
}

#define V(value, time)  "{'type':'Property','value':" value ",'observedAt':'2026-01-01T" time "Z'}"
#define DAY(time)       "'2026-01-01T" time "Z'"
#define NUMBERS         "[" V("1", "00:00:10") "," V("2", "00:00:20") "," V("2", "00:00:30") "," V("7.5", "00:01:10") "]"

COR_TEST(numbers)
{
#define AGGR(method)  aggregated(NUMBERS, method, "PT1M", at("0:0:0"), at("0:3:0"))
#define ROW(method, one, two)  "{'type':'Property','" method "':[[" one "," DAY("00:00:00") "," DAY("00:01:00") "],[" two "," DAY("00:01:00") "," DAY("00:02:00") "]]}"
  COR_CHECK_STR(AGGR("totalCount"),    ROW("totalCount",    "3", "1"));
  COR_CHECK_STR(AGGR("count"),         ROW("count",         "3", "1"));
  COR_CHECK_STR(AGGR("distinctCount"), ROW("distinctCount", "2", "1"));
  COR_CHECK_STR(AGGR("sum"),           ROW("sum",           "5", "7.5"));
  COR_CHECK_STR(AGGR("sumsq"),         ROW("sumsq",         "9", "56.25"));
  COR_CHECK_STR(AGGR("min"),           ROW("min",           "1", "7.5"));
  COR_CHECK_STR(AGGR("max"),           ROW("max",           "2", "7.5"));
  COR_CHECK_STR(aggregated(NUMBERS, "avg", "PT2M", at("0:0:0"), at("0:3:0")), "{'type':'Property','avg':[[3.125," DAY("00:00:00") "," DAY("00:02:00") "]]}");
  COR_CHECK_STR(aggregated("[" V("2", "00:00:10") "," V("4", "00:00:20") "," V("4", "00:00:21") "," V("6", "00:00:22") "," V("5", "00:01:22") "]", "stddev", "PT1M", at("0:0:0"), 0),
                "{'type':'Property','stddev':[[1.414213562," DAY("00:00:00") "," DAY("00:01:00") "]]}");
  COR_CHECK_STR(aggregated("[" V("7", "00:00:10") "," V("7", "00:00:20") "]", "stddev", "PT0S", at("0:0:0"), at("0:1:0")), "{'type':'Property','stddev':[[0," DAY("00:00:00") "," DAY("00:01:00") "]]}");
  COR_CHECK_STR(aggregated("[" V("5", "00:00:10") "," V("3", "00:00:20") "]", "min", "PT0S", at("0:0:0"), at("0:1:0")), "{'type':'Property','min':[[3," DAY("00:00:00") "," DAY("00:01:00") "]]}");
}

COR_TEST(deviationOfLargeNumbers)                       // close to each other: 500 on both sides of the mean
{
  COR_CHECK_STR(aggregated("[" V("1700000000000", "00:00:10") "," V("1700000001000", "00:00:20") "]", "stddev", "PT0S", at("0:0:0"), at("0:1:0")),
                "{'type':'Property','stddev':[[500," DAY("00:00:00") "," DAY("00:01:00") "]]}");
}

COR_TEST(otherTypes)                                    // the two tables of § 5.3.2.7
{
#define OF(instances, method, value)  COR_CHECK_STR(aggregated(instances, method, "PT0S", at("0:0:0"), at("0:1:0")), "{'type':'Property','" method "':[[" value "," DAY("00:00:00") "," DAY("00:01:00") "]]}")
#define NONE(instances, method)       COR_CHECK_STR(aggregated(instances, method, "PT0S", at("0:0:0"), at("0:1:0")), "{'type':'Property','" method "':[]}")
#define BOOLS    "[" V("true", "00:00:10") "," V("false", "00:00:20") "," V("true", "00:00:30") "," V("true", "00:00:31") "]"
#define STRINGS  "[" V("'b'", "00:00:10") "," V("'a'", "00:00:20") "," V("'c'", "00:00:30") "," V("'a'", "00:00:31") "]"
#define ARRAYS   "[" V("[1,2]", "00:00:10") "," V("[]", "00:00:20") "," V("[1,2]", "00:00:30") "," V("[1,2,3,4]", "00:00:31") "]"
#define OBJECTS  "[" V("{'a':1}", "00:00:10") "," V("{'a':2}", "00:00:20") "," V("{'a':1}", "00:00:30") "]"
  OF(BOOLS,   "avg", "0.75");  OF(BOOLS,   "sum", "3");       OF(BOOLS,   "sumsq", "3");  OF(BOOLS,   "min", "0");  OF(BOOLS,   "max", "1");
  OF(BOOLS,   "distinctCount", "2");                          OF(BOOLS,   "totalCount", "4");
  OF(STRINGS, "min", "'a'");   OF(STRINGS, "max", "'c'");     OF(STRINGS, "distinctCount", "3");  OF(STRINGS, "totalCount", "4");
  NONE(STRINGS, "avg");        NONE(STRINGS, "sum");          NONE(STRINGS, "sumsq");  NONE(STRINGS, "stddev");
  OF(ARRAYS,  "avg", "2");     OF(ARRAYS,  "sum", "8");       OF(ARRAYS,  "min", "0");  OF(ARRAYS,  "max", "4");  OF(ARRAYS, "distinctCount", "3");
  NONE(ARRAYS, "stddev");      NONE(ARRAYS, "sumsq");
  OF(OBJECTS, "totalCount", "3");  OF(OBJECTS, "distinctCount", "2");
  NONE(OBJECTS, "avg");        NONE(OBJECTS, "min");          NONE(OBJECTS, "max");
  NONE(NUMBERS, "median");
  OF("[" V("null", "00:00:10") "," V("1", "00:00:20") ",{'type':'Property','observedAt':'2026-01-01T00:00:21Z'},{'type':'Property','value':1},7," V("1", "00:05:00") "," V("1", "00:01:00") "]", "totalCount", "1");
  OF("[" V("[3,4]", "00:00:10") "," V("1", "00:00:20") "," V("3", "00:00:21") "]", "sumsq", "10");      // of the numbers among them
  OF("[" V("1", "00:00:10") "," V("'1'", "00:00:20") "," V("true", "00:00:21") "," V("'true'", "00:00:22") "]", "distinctCount", "4");
  OF("[" V("9007199254740993", "00:00:10") "," V("9007199254740992", "00:00:20") "," V("2.0", "00:00:21") "," V("2", "00:00:22") "," V("2.5", "00:00:23") "," V("2.5", "00:00:24") "]", "distinctCount", "4");
}

COR_TEST(relationships)
{
#define R(object, time)  "{'type':'Relationship','object':" object ",'observedAt':'2026-01-01T" time "Z'}"
#define OBJ "[" R("'urn:a:b'", "00:00:10") "," R("'urn:a:c'", "00:00:20") "," R("'urn:a:b'", "00:00:30") "]"
#define REL(method)  aggregated(OBJ, method, "PT0S", at("0:0:0"), at("0:1:0"))
  COR_CHECK_STR(REL("totalCount"),    "{'type':'Relationship','totalCount':[[3," DAY("00:00:00") "," DAY("00:01:00") "]]}");
  COR_CHECK_STR(REL("distinctCount"), "{'type':'Relationship','distinctCount':[[2," DAY("00:00:00") "," DAY("00:01:00") "]]}");
  COR_CHECK_STR(REL("max"),           "{'type':'Relationship','max':[]}");
  COR_CHECK_STR(aggregated("[" R("['urn:a:b']", "00:00:10") "]", "totalCount", "PT0S", at("0:0:0"), at("0:1:0")), "{'type':'Relationship','totalCount':[[1," DAY("00:00:00") "," DAY("00:01:00") "]]}");
}

COR_TEST(aggregatedInstances)                           // "separated by datasetId"
{
#define D(n, value, time)  "{'type':'Property','value':" value ",'datasetId':'urn:d:" n "','observedAt':'2026-01-01T" time "Z'}"
#define MAXROW(value)      "'max':[[" value "," DAY("00:00:00") "," DAY("00:01:00") "]]"
  COR_CHECK_STR(aggregated("[" V("1", "00:00:10") "," D("1", "5", "00:00:10") "," V("3", "00:00:20") "," D("1", "4", "00:00:30") "]", "max", "PT0S", at("0:0:0"), at("0:1:0")),
                "[{'type':'Property'," MAXROW("3") "},{'type':'Property','datasetId':'urn:d:1'," MAXROW("5") "}]");
  COR_CHECK_STR(aggregated("[" D("1", "5", "00:00:10") "]", "max", "PT0S", at("0:0:0"), at("0:1:0")), "{'type':'Property','datasetId':'urn:d:1'," MAXROW("5") "}");

  COR_CHECK_STR(aggregated("[{'type':'LanguageProperty','languageMap':{'en':'x'},'datasetId':'urn:d:2'}," V("1", "00:00:10") ",{'type':'LanguageProperty','languageMap':{'en':'y'},'datasetId':'urn:d:2'}]",
                           "max", "PT0S", at("0:0:0"), at("0:1:0")),
                "[{'type':'Property'," MAXROW("1") "},{'type':'LanguageProperty','languageMap':{'en':'x'},'datasetId':'urn:d:2'},{'type':'LanguageProperty','languageMap':{'en':'y'},'datasetId':'urn:d:2'}]");

  char*    methodV[] = { (char*) "sum", (char*) "max", NULL };
  CorNode* entityP   = manyInstances();
  ldToAggregatedValues(entityP, methodV, 0, 0, at("0:0:0"), at("0:1:0"), "observedAt", &corRest.kalloc, &corRest.kalloc);
  COR_CHECK_INT(childCount(entityP->value.head), 50);
  COR_CHECK_STR(bText(entityP->value.head->value.tail), "{'type':'Property','datasetId':'urn:d:49','sum':[[148," DAY("00:00:00") "," DAY("00:01:00") "]]," MAXROW("99") "}");
}

COR_TEST(manyDistinctValues)
{
  bInit();
  char* text = (char*) malloc(1000 * 100);
  int   len  = sprintf(text, "{'P':[");
  for (int i = 0; i < 1000; i++)
    len += sprintf(&text[len], "%s" V("%d", "00:00:10"), (i == 0) ? "" : ",", i % 500);
  sprintf(&text[len], "]}");

  char*    methodV[] = { (char*) "distinctCount", NULL };
  CorNode* entityP   = bTree(text);
  ldToAggregatedValues(entityP, methodV, 0, 0, at("0:0:0"), at("0:1:0"), "observedAt", &corRest.kalloc, &corRest.kalloc);
  COR_CHECK_STR(bText(entityP), "{'P':{'type':'Property','distinctCount':[[500," DAY("00:00:00") "," DAY("00:01:00") "]]}}");
  free(text);
}

#define ON(value, day)  "{'type':'Property','value':" value ",'observedAt':'" day "T12:00:00Z'}"

COR_TEST(calendarPeriods)                               // months and years are not of one length
{
  long long jan31 = at("0:0:0") + 30 * 86400LL * 1000000000LL;
  COR_CHECK_STR(aggregated("[" ON("1", "2026-02-01") "," ON("2", "2026-02-28") "," ON("4", "2026-03-28") "]", "sum", "P1M", jan31, 0),
                "{'type':'Property','sum':[[1,'2026-01-31T00:00:00Z','2026-02-28T00:00:00Z'],[2,'2026-02-28T00:00:00Z','2026-03-28T00:00:00Z'],[4,'2026-03-28T00:00:00Z','2026-04-28T00:00:00Z']]}");
  COR_CHECK_STR(aggregated("[" ON("1", "2024-03-01") "," ON("2", "2025-03-02") "]", "sum", "P1Y", 0, 0),
                "{'type':'Property','sum':[[1,'2024-03-01T12:00:00Z','2025-03-01T12:00:00Z'],[2,'2025-03-01T12:00:00Z','2026-03-01T12:00:00Z']]}");
  COR_CHECK_STR(aggregated("[" ON("1", "2024-01-31") "," ON("2", "2024-03-02") "]", "sum", "P1M1D", at("0:0:0") - 701 * 86400LL * 1000000000LL, 0),
                "{'type':'Property','sum':[[1,'2024-01-31T00:00:00Z','2024-03-01T00:00:00Z'],[2,'2024-03-01T00:00:00Z','2024-04-02T00:00:00Z']]}");
}

COR_TEST(theTimeRange)                                  // the client's, else that of the samples
{
#define THREE "[" V("1", "00:00:10") "," V("2", "00:00:20") "," V("3", "00:02:20") "]"
  COR_CHECK_STR(aggregated(THREE, "sum", "PT1M", 0, 0),
                "{'type':'Property','sum':[[3," DAY("00:00:10") "," DAY("00:01:10") "],[3," DAY("00:02:10") "," DAY("00:03:10") "]]}");
  COR_CHECK_STR(aggregated(THREE, "sum", "PT1M", at("0:0:0"), at("0:2:30")),              // the last period ends with the range
                "{'type':'Property','sum':[[3," DAY("00:00:00") "," DAY("00:01:00") "],[3," DAY("00:02:00") "," DAY("00:02:30") "]]}");
  COR_CHECK_STR(aggregated(THREE, "sum", "PT0S", at("0:0:15"), at("0:0:25")), "{'type':'Property','sum':[[2," DAY("00:00:15") "," DAY("00:00:25") "]]}");
  COR_CHECK_STR(aggregated("[{'type':'Property','value':1,'observedAt':'2026-01-01T00:00:01Z'}]", "sum", "PT1M", at("0:1:0"), at("0:0:30")),
                "[{'type':'Property','value':1,'observedAt':'2026-01-01T00:00:01Z'}]");
  COR_CHECK_STR(aggregated("[{'type':'Property','value':1}]", "sum", "PT1M", at("0:0:0"), 0), "[{'type':'Property','value':1}]");
  COR_CHECK_STR(aggregated("[{'type':'Property','value':1,'observedAt':'2026-01-01T00:00:01.250Z'}]", "sum", "PT1S", 0, 0),
                "{'type':'Property','sum':[[1,'2026-01-01T00:00:01.250Z','2026-01-01T00:00:02.250Z']]}");
}

COR_TEST(beforeTheEpoch)
{
  COR_CHECK_STR(aggregated("[" ON("1", "1965-01-31") "," ON("2", "1965-02-01") "," ON("4", "1965-03-01") "]", "sum", "P1M", 0, 0),
                "{'type':'Property','sum':[[3,'1965-01-31T12:00:00Z','1965-02-28T12:00:00Z'],[4,'1965-02-28T12:00:00Z','1965-03-28T12:00:00Z']]}");
  COR_CHECK_STR(aggregated("[" ON("1", "1965-01-31") "," ON("2", "1975-02-01") "]", "sum", "P5Y", 0, 0),
                "{'type':'Property','sum':[[1,'1965-01-31T12:00:00Z','1970-01-31T12:00:00Z'],[2,'1975-01-31T12:00:00Z','1980-01-31T12:00:00Z']]}");
}

COR_TEST(notAggregated)
{
  COR_CHECK_STR(aggregated("[{'type':'LanguageProperty','languageMap':{'en':'x'}}]", "max", "PT0S", 0, 0), "[{'type':'LanguageProperty','languageMap':{'en':'x'}}]");
  COR_CHECK_STR(aggregated("[]", "max", "PT0S", 0, 0),  "[]");
  COR_CHECK_STR(aggregated("[7]", "max", "PT0S", 0, 0), "[7]");
  COR_CHECK_STR(aggregated("7", "max", "PT0S", 0, 0),   "7");

  char*    methodV[] = { (char*) "max", NULL };
  CorNode* treeP     = bTree("[{'id':'x','scope':[1],'expiresAtHistory':[1],'type':'T','P':[" V("1", "00:00:10") "]},7]");
  ldToAggregatedValues(treeP, methodV, 0, 0, at("0:0:0"), at("0:1:0"), "", &corRest.kalloc, &corRest.kalloc);
  COR_CHECK_STR(bText(treeP), "[{'id':'x','type':'T','P':{'type':'Property'," MAXROW("1") "}},7]");
  ldToAggregatedValues(NULL, methodV, 0, 0, 0, 0, NULL, &corRest.kalloc, &corRest.kalloc);
  ldToAggregatedValues(treeP, NULL, 0, 0, 0, 0, NULL, &corRest.kalloc, &corRest.kalloc);
  ldToAggregatedValues(treeP, &methodV[1], 0, 0, 0, 0, NULL, &corRest.kalloc, &corRest.kalloc);
}

#if defined(__linux__)    // mocks
COR_TEST(temporalValuesOutOfMemory)                     // the attribute stays as it is
{
  CorNode* entityP = bTree("{'^P':[{'type':'Property','value':1}]}");
  ldToTemporalValues(entityP, NULL, &corRest.kalloc, bOomMock(0));
  COR_CHECK(bOomDoneMock());
  COR_CHECK_STR(bText(entityP), "{'^P':[{'type':'Property','value':1}]}");
}
COR_TEST(aggregationOutOfMemory)
{
  char* methodV[] = { (char*) "distinctCount", NULL };
  int   n         = 0;

  bInit();
  do
  {
    CorNode* entityP = bTree("{'^P':[" V("'a'", "00:00:10") "," V("1", "00:00:20") "," D("1", "2", "00:00:30") "]}");
    ldToAggregatedValues(entityP, methodV, 0, 0, at("0:0:0"), at("0:1:0"), NULL, &corRest.kalloc, bOomMock(n++));
    COR_CHECK(entityP->value.head->value.head != NULL);
  } while (bOomDoneMock() && (n < 100));
  COR_CHECK(n > 5);
}
#endif  // mocks


COR_TEST(shortPeriodsInALongRange)                      // a request's: as many periods as it likes, with a sample in few
{
  COR_CHECK_STR(aggregated("[" V("1", "00:00:10") "," V("2", "00:00:10") "," V("4", "00:00:12") "]", "sum", "PT1S", 1000000000LL, at("0:1:0")),
                "{'type':'Property','sum':[[3," DAY("00:00:10") "," DAY("00:00:11") "],[4," DAY("00:00:12") "," DAY("00:00:13") "]]}");
  COR_CHECK_STR(aggregated("[" ON("1", "1970-01-02") "," ON("2", "2261-01-01") "]", "sum", "PT1S", 1000000000LL, 0),
                "{'type':'Property','sum':[[1,'1970-01-02T12:00:00Z','1970-01-02T12:00:01Z'],[2,'2261-01-01T12:00:00Z','2261-01-01T12:00:01Z']]}");
}

COR_TEST(longPeriods)                                   // to the end of the times there are
{
  const char* periodV[] = { "P9999999999Y", "P99999999999999999999M", "P2147483647M", "P178956970Y", "P300Y", "P300Y1D", "P213504D", "P99999999999999999999D", "P30500W", "PT9999999999999999H", "P1M213504D" };
  for (int i = 0; i < 11; i++)
  {
    const char* got = aggregated("[" ON("1", "2026-01-01") "," ON("2", "2026-06-01") "]", "sum", periodV[i], 0, 0);
    if (strcmp(got, "{'type':'Property','sum':[[3,'2026-01-01T12:00:00Z','2262-04-11T23:47:16.854Z']]}") != 0)
      COR_CHECK_STR(got, periodV[i]);
  }
  COR_CHECK_STR(aggregated("[" ON("1", "2026-01-01") "," ON("2", "2261-12-31") "]", "sum", "P1Y", 0, 0),
                "{'type':'Property','sum':[[1,'2026-01-01T12:00:00Z','2027-01-01T12:00:00Z'],[2,'2261-01-01T12:00:00Z','2262-01-01T12:00:00Z']]}");
  COR_CHECK_STR(aggregated("[" ON("1", "2262-04-01") "]", "sum", "P1Y", at("0:0:0"), 0), "{'type':'Property','sum':[[1,'2262-01-01T00:00:00Z','2262-04-11T23:47:16.854Z']]}");
  COR_CHECK_STR(aggregated("[" ON("1", "2026-01-01") "," ON("2", "2262-04-01") "]", "sum", "P100D", 0, INT64_MAX),
                "{'type':'Property','sum':[[1,'2026-01-01T12:00:00Z','2026-04-11T12:00:00Z'],[2,'2262-01-04T12:00:00Z','2262-04-11T23:47:16.854Z']]}");
}

COR_TEST(manyInstancesOfManyPeriods)                    // each its own: what is kept grows with the instances, not with their square
{
  char* methodV[] = { (char*) "sum", NULL };
  bInit();
  CorNode* entityP = corTreeObject(&corRest.kalloc, NULL);
  CorNode* attrP   = corTreeArray(&corRest.kalloc, "P");
  corTreeChildAdd(entityP, attrP);
  for (int i = 3000; i > 0; i--)
  {
    char datasetId[32];
    char observedAt[32];
    snprintf(datasetId,  sizeof(datasetId),  "urn:d:%d", i);
    snprintf(observedAt, sizeof(observedAt), "2026-01-01T%02d:%02d:%02dZ", i / 3600, (i / 60) % 60, i % 60);
    CorNode* instP = corTreeObject(&corRest.kalloc, NULL);
    corTreeChildAdd(instP, corTreeString(&corRest.kalloc,  "type", "Property"));
    corTreeChildAdd(instP, corTreeInteger(&corRest.kalloc, "value", i));
    corTreeChildAdd(instP, corTreeString(&corRest.kalloc,  "datasetId", datasetId));
    corTreeChildAdd(instP, corTreeString(&corRest.kalloc,  "observedAt", observedAt));
    corTreeChildAdd(attrP, instP);
  }
  ldToAggregatedValues(entityP, methodV, 0, 1000000000, at("0:0:0"), 0, NULL, &corRest.kalloc, &corRest.kalloc);
  COR_CHECK_INT(childCount(attrP), 3000);
  COR_CHECK_STR(bText(attrP->value.tail), "{'type':'Property','datasetId':'urn:d:1','sum':[[1," DAY("00:00:01") "," DAY("00:00:02") "]]}");
}
