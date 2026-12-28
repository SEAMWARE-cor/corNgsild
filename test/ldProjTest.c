//
// FILE            ldProjTest.c
//
// AUTHOR          Ken Zangelin
//
// Copyright 2026 Seamware
// SPDX-License-Identifier: Apache-2.0
//
// The attribute projection language (ldProj.c), and what it keeps of an entity (ldPickOmit.c)
//
#include "testNgsild.B.h"               // bInit, bTree, bText

#include "corNgsild/LdProj.h"           // ldProjectionParse, ldProjectionTopLevelNames, ldProjectionFindChild
#include "corNgsild/ldPickOmit.h"       // ldPickOmit, ldAttrsFilter



static void projText(LdProjItem* itemP, char* buf, int size)
{
  for (; itemP != NULL; itemP = itemP->next)
  {
    snprintf(&buf[strlen(buf)], size - strlen(buf), "%s", itemP->name);
    if (itemP->child != NULL)
    {
      strcat(buf, "{");
      projText(itemP->child, buf, size);
      strcat(buf, "}");
    }
    if (itemP->next != NULL)
      strcat(buf, " ");
  }
}

static const char* parsed(const char* text)
{
  static char buf[1024];
  const char* error = "untouched";

  bInit();
  buf[0] = 0;
  LdProjItem* treeP = ldProjectionParse((text == NULL) ? NULL : corAllocStrdup(&corRest.kalloc, text), &corRest.kalloc, &error);
  if (error != NULL)
  {
    COR_CHECK(treeP == NULL);
    return error;
  }
  projText(treeP, buf, sizeof(buf));
  return buf;
}



// -----------------------------------------------------------------------------
//
// TS 104-175 § 7.3.2: ProjectionTerm = AttrName *1(LinkedEntityTerm) *(orOp ProjectionTerm)
//
COR_TEST(projection)
{
  COR_CHECK_STR(parsed("temperature"),                                "temperature");
  COR_CHECK_STR(parsed("id,temperature,humidity"),                    "id temperature humidity");
  COR_CHECK_STR(parsed("id|temperature,humidity"),                    "id temperature humidity");
  COR_CHECK_STR(parsed("observation{temperature,humidity}"),          "observation{temperature humidity}");
  COR_CHECK_STR(parsed("a,b{c{d|e},f},g"),                            "a b{c{d e} f} g");
  COR_CHECK_STR(parsed(" a,\tb"),                                     "a b");
  COR_CHECK_STR(parsed(""),                                           "");
  COR_CHECK_STR(parsed(NULL),                                         "");
}

#if defined(__linux__)    // mocks
COR_TEST(projectionErrors)
{
#define EMPTY    "empty attribute name in projection"
#define MISSING  "missing '}' in linked-entity projection"
#define TRAILING "trailing characters in projection"
  COR_CHECK_STR(parsed(","),          EMPTY);
  COR_CHECK_STR(parsed("a,,b"),       EMPTY);
  COR_CHECK_STR(parsed(",a"),         EMPTY);
  COR_CHECK_STR(parsed("{a}"),        EMPTY);
  COR_CHECK_STR(parsed("a,"),         EMPTY);           // an orOp is followed by a term
  COR_CHECK_STR(parsed("a|"),         EMPTY);
  COR_CHECK_STR(parsed("a{b,}"),      EMPTY);
  COR_CHECK_STR(parsed("a,}"),        EMPTY);
  COR_CHECK_STR(parsed("a{b,,c}"),    EMPTY);
  COR_CHECK_STR(parsed("a{}"),        "empty linked-entity projection");
  COR_CHECK_STR(parsed("a{b"),        MISSING);
  COR_CHECK_STR(parsed("a{b{c}"),     MISSING);
  COR_CHECK_STR(parsed("a}"),         TRAILING);
  COR_CHECK_STR(parsed("a{b}c"),      TRAILING);
  COR_CHECK_STR(parsed("}"),          TRAILING);    // without its {
  COR_CHECK_STR(parsed("}a"),         TRAILING);    // without its {

  bInit();
  char bad[] = "a{";
  COR_CHECK(ldProjectionParse(bad, &corRest.kalloc, NULL) == NULL);          // no place for the error
}

COR_TEST(projectionDepth)                               // each level is a call: a request must not be able to use up the stack
{
  char* text = (char*) malloc(4 * 100000 + 1);
  int   len  = 0;

  for (int i = 0; i < 100000; i++)
    len += sprintf(&text[len], "a%c", 0x7b);
  len += sprintf(&text[len], "b");
  for (int i = 0; i < 100000; i++)
    len += sprintf(&text[len], "%c", 0x7d);
  COR_CHECK_STR(parsed(text), "too many levels in projection");

  len = 0;
  for (int i = 0; i < 20; i++)
    len += sprintf(&text[len], "a%c", 0x7b);
  len += sprintf(&text[len], "b");
  for (int i = 0; i < 20; i++)
    len += sprintf(&text[len], "%c", 0x7d);
  COR_CHECK_STR(parsed(text), text);
  free(text);
}

COR_TEST(projectionNames)
{
  bInit();
  const char* error;
  char        text[] = "a,b{c},d";
  LdProjItem* treeP  = ldProjectionParse(text, &corRest.kalloc, &error);
  char**      all    = ldProjectionTopLevelNames(treeP, &corRest.kalloc, true);
  char**      leaves = ldProjectionTopLevelNames(treeP, &corRest.kalloc, false);

  COR_CHECK_STR(all[0], "a");
  COR_CHECK_STR(all[1], "b");
  COR_CHECK_STR(all[2], "d");
  COR_CHECK_STR(all[3], NULL);
  COR_CHECK_STR(leaves[0], "a");
  COR_CHECK_STR(leaves[1], "d");
  COR_CHECK_STR(leaves[2], NULL);
  COR_CHECK(ldProjectionTopLevelNames(NULL, &corRest.kalloc, true)         == NULL);
  COR_CHECK(ldProjectionTopLevelNames(treeP->next->child, &corRest.kalloc, false)[1] == NULL);

  LdProjItem nestedOnly = *treeP->next;
  nestedOnly.next = NULL;
  COR_CHECK(ldProjectionTopLevelNames(&nestedOnly, &corRest.kalloc, false) == NULL);

  COR_CHECK_STR(ldProjectionFindChild(treeP, "b")->name, "c");
  COR_CHECK(ldProjectionFindChild(treeP, "a")  == NULL);
  COR_CHECK(ldProjectionFindChild(treeP, "x")  == NULL);
  COR_CHECK(ldProjectionFindChild(NULL,  "x")  == NULL);
  COR_CHECK(ldProjectionFindChild(treeP, NULL) == NULL);
}

COR_TEST(projectionOutOfMemory)
{
  bInit();
  const char* error;
  char        text[] = "a{b},c";
  int         n      = 0;
  LdProjItem* treeP;

  do
  {
    treeP = ldProjectionParse(text, bOomMock(n), &error);
    COR_CHECK_STR(error, (bOomLeft < 0) ? "out of memory parsing projection" : NULL);
    COR_CHECK((treeP == NULL) == (bOomLeft < 0));
    n++;
  } while (bOomDoneMock());
  COR_CHECK_INT(n, 7);                                  // three items, each with its name

  treeP = ldProjectionParse(text, &corRest.kalloc, &error);
  COR_CHECK(ldProjectionTopLevelNames(treeP, bOomMock(0), true) == NULL);
  bOomDoneMock();
}



// -----------------------------------------------------------------------------
//
// ldPickOmit, ldAttrsFilter
//
#define ENTITY "{'id':'urn:E1','type':'T','scope':'/a','@context':'http://a','createdAt':1,'^P':1,'^Q':2}"

static const char* picked(char** pickV, char** omitV)
{
  CorNode* entityP = bTree(ENTITY);
  ldPickOmit(entityP, pickV, omitV);
  return bText(entityP);
}

static const char* filtered(char** attrsV)
{
  CorNode* entityP = bTree(ENTITY);
  ldAttrsFilter(entityP, attrsV);
  return bText(entityP);
}

COR_TEST(pickOmit)
{
  char* p[]     = { (char*) B_PREFIX "P", NULL };
  char* idAndP[] = { (char*) "id", (char*) B_PREFIX "P", NULL };

  COR_CHECK_STR(picked(p, NULL),       "{'@context':'http://a','^P':1}");                             // the members listed, and no other
  COR_CHECK_STR(picked(idAndP, NULL),  "{'id':'urn:E1','@context':'http://a','^P':1}");
  COR_CHECK_STR(picked(idAndP, p),     "{'id':'urn:E1','@context':'http://a'}");
  COR_CHECK_STR(picked(NULL, idAndP),  "{'type':'T','scope':'/a','@context':'http://a','createdAt':1,'^Q':2}");
  COR_CHECK_STR(picked(NULL, NULL),    ENTITY);

  corNgsild.geometryPropertyExpanded = (char*) B_PREFIX "Q";                                          // the geometry of a GeoJSON response
  COR_CHECK_STR(picked(p, NULL),       "{'@context':'http://a','^P':1,'^Q':2}");
  COR_CHECK_STR(filtered(p),           ENTITY);

  ldPickOmit(NULL, p, NULL);
  CorNode* namelessP = bTree("[1]");
  ldPickOmit(namelessP, p, NULL);
  COR_CHECK_STR(bText(namelessP), "[1]");
}

COR_TEST(attrsFilter)
{
  char* p[] = { (char*) B_PREFIX "P", NULL };

  COR_CHECK_STR(filtered(p),    "{'id':'urn:E1','type':'T','scope':'/a','@context':'http://a','createdAt':1,'^P':1}");
  COR_CHECK_STR(filtered(NULL), ENTITY);
  ldAttrsFilter(NULL, p);
}
#endif  // mocks
