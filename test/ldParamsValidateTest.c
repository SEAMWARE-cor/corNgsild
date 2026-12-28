//
// FILE            ldParamsValidateTest.c
//
// AUTHOR          Ken Zangelin
//
// Copyright 2026 Seamware
// SPDX-License-Identifier: Apache-2.0
//
// The URL parameters together (ldParamsValidate), and expanded with the @context (ldExpandParams)
//
#include "testNgsild.A.h"               // test*

#include "corRest/CorRestService.h"     // CorRestService

#include "corNgsild/LdOp.h"             // LdOp*
#include "corNgsild/LdProj.h"           // LdProjItem
#include "corNgsild/LdQ.h"              // LdQNode
#include "corNgsild/ldExpandParams.h"   // ldExpandParams
#include "corNgsild/ldParamsValidate.h" // Own interface
#include "corNgsild/ldQueryParams.h"    // ldParamSplit



static CorRestService service;


// -----------------------------------------------------------------------------
//
// validate - GET <path>?<params> as operation op; true: refused
//
static bool validate(uint64_t op, const char* params)
{
  char url[512];

  snprintf(url, sizeof(url), "/ngsi-ld/v1/entities?%s", params);
  testParams(url);
  service.ldOp     = op;
  corRest.serviceP = &service;
  corRest.in.verb  = CorVerbGet;
  testAccepted();

  return ldParamsValidate();
}

static void refusedAt(uint64_t op, const char* params, const char* text, int line)
{
  corUnitTestCheck(validate(op, params) == true, params, __FILE__, line);
  if (testRejectedAt(400, LD_ERROR_BAD_REQUEST_DATA, text, __FILE__, line) == false)
    printf("  %s\n", params);
}
#define refused(op, params, text)  refusedAt(op, params, text, __LINE__)

static void acceptedAt(uint64_t op, const char* params, int line)
{
  corUnitTestCheck(validate(op, params) == false, params, __FILE__, line);
  corUnitTestCheckStr(corRest.out.problemType, NULL, params, __FILE__, line);
}
#define accepted(op, params)  acceptedAt(op, params, __LINE__)


COR_TEST(limitZero)
{
  refused(0, "limit=0", "limit=0 is only valid when count=true");
  refused(0, "limit=0&count=false", "limit=0 is only valid when count=true");
  accepted(0, "limit=0&count=true");
}


COR_TEST(contradictions)
{
  refused(0, "firstN=1&lastN=1", "cannot be combined");
  accepted(0, "firstN=1");
  accepted(0, "lastN=1");
  refused(0, "pick=a,b&omit=c,b", "'b' appears in both pick and omit");
  accepted(0, "pick=a,b&omit=c");
  accepted(0, "pick=a{b}&omit=a{c}");
  refused(0, "attrs=a&pick=b", "?attrs= cannot be combined");
  refused(0, "attrs=a&omit=b", "?attrs= cannot be combined");
}


COR_TEST(ids)
{
  char* idV[] = { (char*) "urn:a:b", NULL, NULL };

  accepted(0, "id=urn:a:b,urn:a:c");

  static const char* badV[] = { "", "abc", ":a", "urn:", "urn:a b", "urn:a\tb", "urn:a\nb", "urn:a\rb" };
  for (unsigned int ix = 0; ix < sizeof(badV) / sizeof(badV[0]); ix++)
  {
    testParams("/ngsi-ld/v1/entities");
    idV[1]        = (char*) badV[ix];
    corNgsild.idV = idV;
    COR_CHECK_INT(ldParamsValidate(), true);
    testBad("is not a valid URI");
  }
}


COR_TEST(attrsNamesAttributes)
{
  accepted(0, "attrs=a,b,ids");
  refused(0, "attrs=a,id",       "'id' is a reserved entity member");
  refused(0, "attrs=type",       "'type' is a reserved entity member");
  refused(0, "attrs=scope",      "'scope' is a reserved entity member");
  refused(0, "attrs=@context",   "'@context' is a reserved entity member");
}


COR_TEST(geoQuery)
{
  accepted(0, "georel=within&geometry=Polygon&coordinates=[[[0,0],[1,0],[1,1],[0,0]]]");
  refused(0, "georel=within",                      "missing geometry, coordinates");
  refused(0, "geometry=Point",                     "missing georel, coordinates");
  refused(0, "coordinates=[1,2]",                  "missing georel, geometry");
  refused(0, "georel=within&geometry=Point",       "missing coordinates");
  refused(0, "georel=within&coordinates=[1,2]",    "missing geometry");
  refused(0, "geometry=Point&coordinates=[1,2]",   "missing georel");
  refused(0, "georel=near;maxDistance==5&geometry=Point&coordinates=[[1,2]]", "GeoJSON position must have");
  refused(0, "georel=near;maxDistance==5&geometry=Point&coordinates=[1,2",    "coordinates");
  refused(0, "georel=near;maxDistance==5&geometry=Point&coordinates=[181,2]", "GeoJSON longitude");

  // the parser's own 400 stands
  testParams("/ngsi-ld/v1/entities?georel=inside&geometry=Point");
  COR_CHECK_INT(ldParamsValidate(), false);
  COR_CHECK(strstr(corRest.out.problemDetail, "incomplete") == NULL);
  testProblemClear();

  // "It shall be ignored unless a geoquery is present"
  accepted(0, "geoproperty=location");
  COR_CHECK(corNgsild.geoproperty == NULL);
  accepted(0, "geoproperty=location&georel=within&geometry=Point&coordinates=[1,2]");
  COR_CHECK_STR(corNgsild.geoproperty, "location");
}


COR_TEST(order)
{
  accepted(0, "orderBy=a;dist-asc&orderFrom=[1,2]");
  accepted(0, "orderBy=a;dist-asc&orderFrom=[[1,2],[3,4]]&orderGeometry=LineString");
  refused(0, "orderBy=a;dist-asc&orderFrom=[1]", "GeoJSON position must have");
  refused(0, "orderBy=a;dist-asc&orderFrom=[1,2]&orderGeometry=LineString", "GeoJSON position must be an array");

  refused(LdOpQueryEntities, "type=T&orderBy=a", "'orderBy' needs 'local=true'");
  refused(LdOpQueryTemporal, "type=T&orderBy=a", "'orderBy' needs 'local=true'");
  refused(LdOpBatchQuery,    "type=T&orderBy=a", "'orderBy' needs 'local=true'");
  accepted(LdOpQueryEntities, "type=T&orderBy=a&local=true");
  accepted(0, "orderBy=a");

  ldOrderDistributed = true;
  accepted(LdOpQueryEntities, "type=T&orderBy=a");
  ldOrderDistributed = false;

  // a Snapshot is local
  testParams("/ngsi-ld/v1/entities?type=T&orderBy=a");
  corRest.serviceP                = &service;
  service.ldOp                    = LdOpQueryEntities;
  corRest.in.httpHeaderV[0].key   = (char*) "NGSILD-Snapshot";
  corRest.in.httpHeaderV[0].value = (char*) "urn:s:1";
  corRest.in.httpHeaderCount      = 1;
  COR_CHECK_INT(ldParamsValidate(), false);
  testAccepted();
}


COR_TEST(geometryProperty)
{
  refused(0, "geometryProperty=a", "only valid with Accept: application/geo+json");
  testParams("/ngsi-ld/v1/entities?geometryProperty=a");
  corRest.in.accept = (char*) "application/geo+json";
  COR_CHECK_INT(ldParamsValidate(), false);
  testAccepted();
}


// -----------------------------------------------------------------------------
//
// § 10.4.3.4: "at least one of" - and an empty one is not one
//
COR_TEST(tooWide)
{
  accepted(LdOpQueryEntities, "type=T");
  accepted(LdOpQueryEntities, "attrs=a");
  accepted(LdOpQueryEntities, "q=a");
  accepted(LdOpQueryTemporal, "georel=within&geometry=Point&coordinates=[1,2]");
  accepted(LdOpQueryTemporal, "local=true");
  accepted(LdOpQueryEntities, "entityMap=urn:map:1");
  accepted(LdOpRetrieveEntity, "id=urn:a:b");
  refused(LdOpQueryEntities, "", "too wide query");
  refused(LdOpQueryEntities, "id=urn:a:b", "too wide query");
  refused(LdOpQueryEntities, "idPattern=a", "too wide query");
  refused(LdOpQueryTemporal, "pick=a", "too wide query");
  refused(LdOpQueryTemporal, "scopeQ=/a", "too wide query");
  refused(LdOpQueryEntities, "local=false", "too wide query");

  // in a POST the selectors are in the body
  validate(LdOpQueryEntities, "");
  testProblemClear();
  corRest.in.verb = CorVerbPost;
  COR_CHECK_INT(ldParamsValidate(), false);
  testAccepted();
}


COR_TEST(anEmptySelectorIsNone)
{
  refused(LdOpQueryEntities, "q=",     "too wide query");
  refused(LdOpQueryEntities, "attrs=", "too wide query");
}


COR_TEST(split)
{
  char a[] = "a,b,,c";

  testRequest("/");
  char** v = ldParamSplit(a, &corRest.kalloc);
  COR_CHECK_STR(v[0], "a");
  COR_CHECK_STR(v[1], "b");
  COR_CHECK_STR(v[2], "");
  COR_CHECK_STR(v[3], "c");
  COR_CHECK(v[4] == NULL);
  COR_CHECK_STR(a, "a,b,,c");
  COR_CHECK(ldParamSplit(NULL, &corRest.kalloc) == NULL);
  a[0] = 0;
  COR_CHECK(ldParamSplit(a, &corRest.kalloc) == NULL);
}


// -----------------------------------------------------------------------------
//
// ldExpandParams, twice: it runs again for a POST Query
//
static void expanded(const char* params)
{
  char url[512];

  snprintf(url, sizeof(url), "/ngsi-ld/v1/entities?%s", params);
  testParams(url);
  ldExpandParams(&corRest.kalloc);
  ldExpandParams(&corRest.kalloc);
  testAccepted();
}


COR_TEST(expandNames)
{
  expanded("type=T,urn:t:1&pick=id,type,scope,a{b{c}}&omit=createdAt,d{e}&geometryProperty=f&geoproperty=g");
  COR_CHECK_STR(corNgsild.typeV[0], VOCAB "T");
  COR_CHECK_STR(corNgsild.typeV[1], "urn:t:1");
  COR_CHECK_STR(corNgsild.pickV[0], "id");
  COR_CHECK_STR(corNgsild.pickV[1], "type");
  COR_CHECK_STR(corNgsild.pickV[2], "scope");
  COR_CHECK_STR(corNgsild.pickV[3], VOCAB "a");
  COR_CHECK_STR(corNgsild.omitV[0], "createdAt");

  LdProjItem* aP = corNgsild.pickTree->next->next->next;
  COR_CHECK_STR(aP->name, VOCAB "a");
  COR_CHECK_STR(aP->child->name, VOCAB "b");
  COR_CHECK_STR(aP->child->child->name, VOCAB "c");
  COR_CHECK_STR(corNgsild.omitTree->next->child->name, VOCAB "e");
  COR_CHECK_STR(corNgsild.geometryProperty, VOCAB "f");
  COR_CHECK_STR(corNgsild.geoproperty, VOCAB "g");

  expanded("attrs=a,b&geoproperty=*");
  COR_CHECK_STR(corNgsild.attrsV[1], VOCAB "b");
  COR_CHECK_STR(corNgsild.geoproperty, "*");
}


COR_TEST(expandWithQ)
{
  expanded("q=c==\"x\";l[en]==\"y\";j[k]==1;p[m]==1&expandValues=c&langProperties=l&jsonKeys=j");

  LdQNode** termV = corNgsild.qExpr->group.childV;
  COR_CHECK_STR(termV[0]->term.value.s, VOCAB "x");
  COR_CHECK_STR(termV[1]->term.value.s, "y");
  COR_CHECK_STR(termV[1]->term.valuePathV[0], "en");
  COR_CHECK_STR(termV[2]->term.valuePathV[0], "k");
  COR_CHECK_STR(termV[3]->term.valuePathV[0], VOCAB "m");
}


COR_TEST(expandOrderBy)
{
  expanded("orderBy=a.b,createdAt,c[d.e]");

  LdOrderTerm* v = corNgsild.orderByV;
  COR_CHECK_INT(v[0].pathSegN, 2);
  COR_CHECK_STR(v[0].pathSegV[0], VOCAB "a");
  COR_CHECK_STR(v[0].pathSegV[1], VOCAB "b");
  COR_CHECK(v[0].pathSegV[2] == NULL);
  COR_CHECK_STR(v[0].attrName, VOCAB "a." VOCAB "b");
  COR_CHECK_STR(v[1].pathSegV[0], "createdAt");
  COR_CHECK_STR(v[2].pathSegV[0], VOCAB "c");
  COR_CHECK_STR(v[2].valuePathV[0], VOCAB "d");
  COR_CHECK_STR(v[2].valuePathV[1], VOCAB "e");
}


COR_TEST(notExpandedAfterAnError)
{
  testParams("/ngsi-ld/v1/entities?attrs=a&limit=x");
  ldExpandParams(&corRest.kalloc);
  COR_CHECK_STR(corNgsild.attrsV[0], "a");
  testBad("limit");
}


// -----------------------------------------------------------------------------
//
// a0{b0{c0}},a1{b1{c1}}, ...
//
COR_TEST(expandWideAndDeepProjections)
{
  int   count = 200;
  char* url   = malloc(count * 20 + 100);
  int   len   = sprintf(url, "/ngsi-ld/v1/entities?pick=");

  for (int ix = 0; ix < count; ix++)
    len += sprintf(&url[len], "%sa%d{b{c}}", (ix == 0) ? "" : ",", ix);
  testParams(url);
  ldExpandParams(&corRest.kalloc);
  testAccepted();

  int notExpanded = 0;
  for (LdProjItem* itemP = corNgsild.pickTree; itemP != NULL; itemP = itemP->next)
  {
    if ((strcmp(itemP->child->name, VOCAB "b") != 0) || (strcmp(itemP->child->child->name, VOCAB "c") != 0))
      ++notExpanded;
  }
  COR_CHECK_INT(notExpanded, 0);
  free(url);
}


COR_TEST(expandALongOrderBy)
{
  int   count = 5000;
  char* url   = malloc(count * 10 + 100);
  int   len   = sprintf(url, "/ngsi-ld/v1/entities?orderBy=a");

  for (int ix = 0; ix < count; ix++)
    len += sprintf(&url[len], ".b%d", ix);
  testParams(url);
  ldExpandParams(&corRest.kalloc);
  testAccepted();
  COR_CHECK_INT(corNgsild.orderByV[0].pathSegN, count + 1);
  COR_CHECK_STR(corNgsild.orderByV[0].pathSegV[count], VOCAB "b4999");

  const char* end = &corNgsild.orderByV[0].attrName[strlen(corNgsild.orderByV[0].attrName) - 5];
  COR_CHECK_STR(end, "b4999");
  free(url);
}
