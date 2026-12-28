#ifndef CORNGSILD_TEST_TESTNGSILD_B_H_
#define CORNGSILD_TEST_TESTNGSILD_B_H_

//
// FILE            testNgsild.B.h
//
// AUTHOR          Ken Zangelin
//
// Copyright 2026 Seamware
// SPDX-License-Identifier: Apache-2.0
//
// What the tests of entities, their formats and updates build and compare with
//
//   bTree("{'^P': {'type': 'Property', 'value': 1}}")   a tree from JSON text: ' for ", ^ for the default context's prefix
//   bText(treeP)                                        the same text, from a tree - "!tail" where a container's tail is wrong,
//                                                       the times B_NOW and B_NOW + 1 as T0 and T1
//   bSorted(treeP)                                      ... with the members of every object in order of name
//   bEntity(text)                                       an entity as a client sends it, as the broker prepares it: names
//                                                       expanded, normalized
//   bDb(text)                                           ... in the database's form, created at T0
//   bFragment(text)                                     the fragment of a merge or an update, in the database's form, at T1
//   bHeap(treeP)                                        a copy on the tree heap: its scalars are 32-byte nodes
//   bOom                                                an allocator that gets each allocation from calloc: callocMock fails it
//
#include <stdio.h>                      // snprintf
#include <stdlib.h>                     // malloc, free
#include <string.h>                     // strlen, memcpy

#include "corBase/corUnitTest.h"        // COR_TEST, COR_CHECK*
#include "corAlloc/CorAlloc.h"          // CorAlloc
#include "corAlloc/corAlloc.h"          // corAlloc
#include "corAlloc/corAllocBufferInit.h"  // corAllocBufferInit
#include "corAlloc/corAllocBufferReset.h" // corAllocBufferReset
#include "corJson/corJsonCreate.h"      // corJsonCreate
#include "corJson/corJsonParse.h"       // corJsonParse
#include "corJson/corJsonRender.h"      // corJsonFastRender
#include "corJson/corJsonRenderSize.h"  // corJsonFastRenderSize
#include "corJsonld/corLdCoreLookup.h"  // corLdCoreLookup
#include "corJsonld/corLdExpandTree.h"  // corLdExpandEntityTree
#include "corJsonld/corLdInit.h"        // corLdInit, corLdCoreTermsAdd
#include "corRest/CorRestState.h"       // corRest
#include "corRest/corRestStateInit.h"   // corRestStateInit
#include "corTree/CorNode.h"            // CorNode
#include "corTree/corTreeBuilder.h"     // corTree*
#include "corTree/corTreeClone.h"       // corTreeClone
#include "corTree/corTreeFree.h"        // corTreeFree
#include "corTree/corTreeLookup.h"      // corTreeLookup

#include "corNgsild/CorNgsild.h"        // corNgsild
#include "corNgsild/corNgsild.h"        // ldInit, ldNormalizeInput, ldApiEntityToDbModel
#include "corNgsild/CorTerm.h"          // CorTermLast
#include "corNgsild/ldCoreTermIds.h"    // ldCoreTermIdsInit, ldCoreTermNameV
#include "corNgsild/ldExtensionTerms.h" // ldExtensionTermsAdd, ldTemporalTermsAdd
#include "corNgsild/LdNormalizeInput.h" // ldNormalizeInput
#include "corNgsild/LdVocab.h"          // LD_VOCAB_*

#include "mocks.h"                      // callocMock, ...

#define B_PREFIX  "https://uri.etsi.org/ngsi-ld/default-context/"
#define B_NOW     1700000000000000000LL                   // the time of the request, in the tests



static __attribute__((unused)) CorAlloc  bContextArena;   // the @contexts - the process's
static __attribute__((unused)) char*     bDownloadBody;   // what the next download of an @context gives (NULL: it fails)

static inline char* bDownload(const char* url, int* statusP)
{
  (void) url;
  *statusP = (bDownloadBody != NULL) ? 200 : 404;
  return (bDownloadBody != NULL) ? strdup(bDownloadBody) : NULL;
}



// -----------------------------------------------------------------------------
//
// bInit - what the broker does at its start, and at the start of a request
//
static inline void bInit(void)
{
  static bool done = false;

  if (done)
    return;
  done = true;

  setenv("COR_TREE_HEAP", "malloc", 0);
  corAllocBufferInit(&bContextArena, NULL, 0, 64 * 1024, NULL, "contexts");
  corLdInit(&bContextArena, NULL, bDownload, NULL);
  ldExtensionTermsAdd(&bContextArena);
  ldTemporalTermsAdd(&bContextArena);

  for (int id = 1; id < CorTermLast; id++)                // the terms the broker's other parts add
  {
    const char*   json     = (id == CorTermInputSchema) || (id == CorTermOutputSchema) ? "@json" : NULL;   // the user's JSON
    CorLdCoreTerm termV[2] = { { ldCoreTermNameV[id], json }, { NULL, NULL } };

    if (corLdCoreLookup(ldCoreTermNameV[id]) == NULL)
      corLdCoreTermsAdd(termV, &bContextArena);
  }

  COR_CHECK_INT(ldCoreTermIdsInit(&bContextArena), 0);
  COR_CHECK_INT(ldInit(), 0);

  corRestStateInit(NULL, "/ngsi-ld/v1/entities", "GET");
  corRest.requestStartTime = B_NOW;
  memset(&corNgsild, 0, sizeof(corNgsild));
  corNgsild.limit = 20;
}



// -----------------------------------------------------------------------------
//
// bTree - a tree from JSON text, in the request's arena
//
static inline CorNode* bTree(const char* text)
{
  bInit();

  int size = 1;
  for (const char* p = text; *p != 0; p++)
    size += (*p == '^') ? sizeof(B_PREFIX) - 1 : 1;

  char* json = corAlloc(&corRest.kalloc, size);
  char* outP = json;
  for (const char* p = text; *p != 0; p++)
  {
    if (*p == '^')
    {
      memcpy(outP, B_PREFIX, sizeof(B_PREFIX) - 1);
      outP += sizeof(B_PREFIX) - 1;
    }
    else
      *outP++ = (*p == '\'') ? '"' : *p;
  }
  *outP = 0;

  CorJson* corJsonP = (CorJson*) corAlloc(&corRest.kalloc, sizeof(CorJson));
  corJsonCreate(corJsonP, &corRest.kalloc);
  CorNode* treeP = corJsonParse(corJsonP, json);
  if (treeP == NULL)
    COR_CHECK_STR(text, "valid JSON");
  return treeP;
}



// -----------------------------------------------------------------------------
//
// bTailsOk - does each container's tail point to its last child?
//
static inline bool bTailsOk(CorNode* nodeP)
{
  if ((nodeP->type != CorObject) && (nodeP->type != CorArray))
    return true;

  CorNode* lastP = NULL;
  for (CorNode* childP = nodeP->value.head; childP != NULL; childP = childP->next)
  {
    if (bTailsOk(childP) == false)
      return false;
    lastP = childP;
  }
  return (lastP == NULL) || (nodeP->value.tail == lastP);
}



// -----------------------------------------------------------------------------
//
// bText - a tree as text: the last eight calls' texts are valid at a time
//
static inline const char* bText(CorNode* nodeP)
{
  static char* textV[8];
  static int   ix = 0;

  if (nodeP == NULL)
    return "(null)";

  char* json = (char*) malloc(corJsonFastRenderSize(nodeP) + 64);
  corJsonFastRender(nodeP, json);
  if (bTailsOk(nodeP) == false)
    strcat(json, "!tail");

  char* outP = json;
  for (char* p = json; *p != 0; )
  {
    if (strncmp(p, B_PREFIX, sizeof(B_PREFIX) - 1) == 0)
    {
      *outP++ = '^';
      p += sizeof(B_PREFIX) - 1;
    }
    else if ((strncmp(p, "170000000000000000", 18) == 0) && ((p[18] == '0') || (p[18] == '1')))
    {
      *outP++ = 'T';
      *outP++ = p[18];
      p += 19;
    }
    else
    {
      *outP++ = (*p == '"') ? '\'' : *p;
      ++p;
    }
  }
  *outP = 0;

  ix = (ix + 1) % 8;
  if (textV[ix] != NULL)
    free(textV[ix]);
  textV[ix] = json;
  return json;
}



// -----------------------------------------------------------------------------
//
// bSort - the members of every object in order of name, as bText shows it: attributes ('^P') before 'createdAt'
//
static inline int bNameCompare(const char* a, const char* b)
{
  bool aPrefix = (strncmp(a, B_PREFIX, sizeof(B_PREFIX) - 1) == 0);
  bool bPrefix = (strncmp(b, B_PREFIX, sizeof(B_PREFIX) - 1) == 0);

  if (aPrefix == bPrefix)
    return strcmp(a, b);
  return aPrefix ? strcmp("^", b) : strcmp(a, "^");
}

static inline void bSort(CorNode* nodeP)
{
  if ((nodeP->type != CorObject) && (nodeP->type != CorArray))
    return;

  CorNode* childP = nodeP->value.head;

  if (nodeP->type == CorObject)
    nodeP->value.head = nodeP->value.tail = NULL;

  while (childP != NULL)
  {
    CorNode* nextP = childP->next;

    bSort(childP);
    if (nodeP->type == CorObject)
    {
      CorNode** pP = &nodeP->value.head;
      while ((*pP != NULL) && (bNameCompare((*pP)->name, childP->name) <= 0))
        pP = &(*pP)->next;
      childP->next = *pP;
      *pP          = childP;
      if (childP->next == NULL)
        nodeP->value.tail = childP;
    }
    childP = nextP;
  }
}

static inline const char* bSorted(CorNode* nodeP)
{
  if (nodeP == NULL)
    return "(null)";
  if (bTailsOk(nodeP) == false)
    return "!tail";

  CorNode* cloneP = corTreeClone(&corRest.kalloc, nodeP);
  bSort(cloneP);
  return bText(cloneP);
}



// -----------------------------------------------------------------------------
//
// bEntityAs, bEntity, bDb - an entity as a client sends it: as the broker has it after the parse, and as it stores it
//
static inline CorNode* bEntityAs(const char* text, bool mergeMode, bool simplified)
{
  CorNode* entityP = bTree(text);

  corNgsild.contextP = corLdExpandEntityTree(entityP, corNgsild.contextP, &corRest.kalloc);
  if (ldNormalizeInput(entityP, &corRest.kalloc, mergeMode, simplified) == false)
    return NULL;
  return entityP;
}

static inline CorNode* bEntity(const char* text)
{
  return bEntityAs(text, false, false);
}

static inline CorNode* bDb(const char* text)
{
  bInit();
  corRest.requestStartTime = B_NOW;

  CorNode* entityP = bEntity(text);
  if (entityP != NULL)
    ldApiEntityToDbModel(entityP, &corRest.kalloc, 0);
  return entityP;
}

static inline CorNode* bFragmentAs(const char* text, bool simplified)
{
  bInit();
  corRest.requestStartTime = B_NOW + 1;

  CorNode* fragmentP = bEntityAs(text, true, simplified);
  if (fragmentP != NULL)
    ldApiEntityToDbModel(fragmentP, &corRest.kalloc, 0);
  return fragmentP;
}

static inline CorNode* bFragment(const char* text)
{
  return bFragmentAs(text, false);
}



// -----------------------------------------------------------------------------
//
// bHeap - a copy on the tree heap
//
static inline CorNode* bHeap(CorNode* treeP)
{
  return corTreeClone(NULL, treeP);
}



// -----------------------------------------------------------------------------
//
// bOomInit, bOomMock - every allocation of the arena bOom is a calloc, and all but the first 'n' fail
//
#if defined(__linux__)                                    // mocks
static __attribute__((unused)) CorAlloc bOom;
static __attribute__((unused)) int      bOomLeft;

static inline void* bOomCalloc(size_t n, size_t size)
{
  return (bOomLeft-- > 0) ? __real_calloc(n, size) : NULL;
}

static inline CorAlloc* bOomMock(int n)
{
  corAllocBufferInit(&bOom, NULL, 0, sizeof(CorAllocBuffer) + 1, NULL, "out of memory");   // everything is oversized
  bOomLeft   = n;
  callocMock = bOomCalloc;
  return &bOom;
}

static inline bool bOomDoneMock(void)                         // true: an allocation failed since bOomMock
{
  callocMock = NULL;
  corAllocBufferReset(&bOom, false);
  return (bOomLeft < 0);
}
#endif



// -----------------------------------------------------------------------------
//
// bError - the request's error so far, "<status> <title>" - and none again
//
static inline const char* bError(void)
{
  static char buf[256];

  if (corRest.out.problemTitle == NULL)
    snprintf(buf, sizeof(buf), "none");
  else
    snprintf(buf, sizeof(buf), "%d %s", corRest.out.httpStatusCode, corRest.out.problemTitle);

  corRest.out.httpStatusCode = 200;
  corRest.out.problemType    = NULL;
  corRest.out.problemTitle   = NULL;
  corRest.out.problemDetail[0] = 0;
  corRest.out.problemExtras  = NULL;
  return buf;
}

#endif  // CORNGSILD_TEST_TESTNGSILD_B_H_
