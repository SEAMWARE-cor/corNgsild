//
// FILE            ldQExpandValuesTest.c
//
// AUTHOR          Ken Zangelin
//
// Copyright 2026 Seamware
// SPDX-License-Identifier: Apache-2.0
//
// The values and value paths of a parsed q, adapted to expandValues, jsonKeys and langProperties; and the attributes a q
// names (ldQAttrs)
//
#include "testNgsild.A.h"               // test*
#include "testNgsildQ.A.h"              // treeText

#include "corNgsild/LdQ.h"              // LdQNode
#include "corNgsild/LdVocab.h"          // LD_VOCAB_SCOPE
#include "corNgsild/ldQParse.h"         // ldQParse
#include "corNgsild/ldQAttrs.h"         // ldQAttrs
#include "corNgsild/ldQExpandValues.h"  // Own interface



// -----------------------------------------------------------------------------
//
// expandedValues - q after expandValues, as text
//
static const char* expandedValues(const char* q, const char* expandValues)
{
  LdQNode* nodeP = ldQParse(q, &corRest.kalloc);

  ldQExpandValues(nodeP, ldAttrListExpand(expandValues, corLdCoreContext(), &corRest.kalloc), corLdCoreContext(), &corRest.kalloc);
  return treeText(nodeP);
}


COR_TEST(expandValues)
{
  testRequest("/");
  COR_CHECK_STR(expandedValues("a==\"barn\"", "a"), "a==S:" VOCAB "barn");
  COR_CHECK_STR(expandedValues("a==\"barn\"", "b,a"), "a==S:" VOCAB "barn");
  COR_CHECK_STR(expandedValues("a==\"barn\"", "b"), "a==S:barn");
  COR_CHECK_STR(expandedValues("a==\"barn\"", NULL), "a==S:barn");
  COR_CHECK_STR(expandedValues("a==\"barn\"", ""), "a==S:barn");
  COR_CHECK_STR(expandedValues("a==\"barn\",5,true,\"farm\"", "a"), "a==L:S:" VOCAB "barn:N:5:B:true:S:" VOCAB "farm");
  COR_CHECK_STR(expandedValues("a~=\"barn\";a!~=\"barn\";a>5;a;!a", "a"), "(a~=S:barn AND a!~=S:barn AND a>N:5 AND a AND !a)");
  COR_CHECK_STR(expandedValues("(b==\"x\"|a!=\"y\");c{a==\"z\"}", "a"), "((b==S:x OR a!=S:" VOCAB "y) AND c{a==S:" VOCAB "z})");
  COR_CHECK_STR(expandedValues("a==\"urn:x:y\"", "a"), "a==S:urn:x:y");
  testAccepted();

  ldQExpandValues(NULL, NULL, corLdCoreContext(), &corRest.kalloc);
}


// -----------------------------------------------------------------------------
//
// valueType and objectType are @type:@vocab: expanded as they are stored, expandValues or not
//
COR_TEST(valueTypeAndObjectType)
{
  testRequest("/");
  COR_CHECK_STR(expandedValues("a.valueType==\"MyType\"", NULL), "a.valueType(member)==S:" VOCAB "MyType");
  COR_CHECK_STR(expandedValues("a.objectType!=\"MyType\",\"\",5", NULL), "a.objectType(member)!=L:S:" VOCAB "MyType:S::N:5");
  COR_CHECK_STR(expandedValues("a.valueType==\"\"", NULL), "a.valueType(member)==S:");
  COR_CHECK_STR(expandedValues("a.valueType~=\"My\";a.valueType;a.valueType!~=\"x\"", NULL),
                "(a.valueType(member)~=S:My AND a.valueType(member) AND a.valueType(member)!~=S:x)");
  COR_CHECK_STR(expandedValues("a.unitCode==\"CEL\"|b{c.valueType==\"T\"}", NULL), "(a.unitCode(member)==S:CEL OR b{c.valueType(member)==S:" VOCAB "T})");
  testAccepted();
}


COR_TEST(attrListExpand)
{
  testRequest("/");

  char** v = ldAttrListExpand("a,scope,urn:x:y", corLdCoreContext(), &corRest.kalloc);
  COR_CHECK_STR(v[0], VOCAB "a");
  COR_CHECK_STR(v[1], LD_VOCAB_SCOPE);
  COR_CHECK_STR(v[2], "urn:x:y");
  COR_CHECK(v[3] == NULL);
  COR_CHECK(ldAttrListExpand(NULL, corLdCoreContext(), &corRest.kalloc) == NULL);
  COR_CHECK(ldAttrListExpand("", corLdCoreContext(), &corRest.kalloc) == NULL);
}


COR_TEST(rawValuePaths)
{
  char* attrV[] = { (char*) VOCAB "j", NULL };

  testRequest("/");

  LdQNode* nodeP = ldQParse("(j[k.*.l]==5|b[k]==5);c{j[m]==5};j;d", &corRest.kalloc);
  LdQTerm* jP    = &nodeP->group.childV[0]->group.childV[0]->term;
  LdQTerm* bP    = &nodeP->group.childV[0]->group.childV[1]->term;
  LdQTerm* cP    = &nodeP->group.childV[1]->linked.subQ->term;

  ldQRawValuePaths(nodeP, NULL);
  ldQRawValuePaths(NULL, attrV);
  COR_CHECK_STR(jP->valuePathV[0], VOCAB "k");

  ldQRawValuePaths(nodeP, attrV);
  COR_CHECK_STR(jP->valuePathV[0], "k");
  COR_CHECK_STR(jP->valuePathV[1], "*");
  COR_CHECK_STR(jP->valuePathV[2], "l");
  COR_CHECK_STR(bP->valuePathV[0], VOCAB "k");
  COR_CHECK_STR(cP->valuePathV[0], "m");
}


COR_TEST(attributesOfAQ)
{
  testRequest("/");

  char** v = ldQAttrs(ldQParse("(a==5|b.c;a>3);d{e;a{f}};!g", &corRest.kalloc), &corRest.kalloc);
  const char* wantV[] = { "a", "b", "d", "e", "f", "g" };
  for (int ix = 0; ix < 6; ix++)
  {
    COR_CHECK(v[ix] != NULL);
    COR_CHECK_STR(&v[ix][sizeof(VOCAB) - 1], wantV[ix]);
  }
  COR_CHECK(v[6] == NULL);
  COR_CHECK(ldQAttrs(NULL, &corRest.kalloc) == NULL);
}
