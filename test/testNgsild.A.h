#ifndef CORNGSILD_TEST_TESTNGSILD_A_H_
#define CORNGSILD_TEST_TESTNGSILD_A_H_

//
// FILE            testNgsild.A.h
//
// AUTHOR          Ken Zangelin
//
// Copyright 2026 Seamware
// SPDX-License-Identifier: Apache-2.0
//
// What the tests of the checks, the parsers and the URL parameters need: a request, prepared as the broker does
//
//   testRequest(url)            a request's state (corRest, corNgsild), with the libraries initialized
//   testParams(url)             ... and its URL parameters, through the hook, as corRest gives them
//   testTree(json)              a tree, from JSON written with ' for "; its core terms carry their ids, as those of a body
//   testExpanded(json)          the same, its names and types expanded with the core @context
//   testRejected(status, type, text)   the request was refused so, and the detail has the text; the problem is then cleared
//   testAccepted()              it was not refused (the problem, if any, is printed and cleared)
//   testExact(s)                a malloc'd copy with not one byte to spare: a read past the end is an error under ASan
//   testSmallStack(func, arg)   func(arg) in a thread with the 256 KiB stack of the broker's coroutines
//
#include <pthread.h>                    // pthread_*
#include <stdio.h>                      // printf
#include <stdlib.h>                     // malloc, free
#include <string.h>                     // strlen, memcpy, strstr, memset
#include <time.h>                       // clock_gettime

#include "corAlloc/corAlloc.h"          // corAlloc, CorAlloc
#include "corAlloc/corAllocBufferInit.h" // corAllocBufferInit
#include "corBase/corUnitTest.h"        // COR_TEST, COR_CHECK*
#include "corJson/corJsonParse.h"       // corJsonParse
#include "corJson/corJsonCreate.h"      // corJsonCreate
#include "corJsonld/corLdExpandTree.h"  // corLdExpandTree
#include "corJsonld/corLdInit.h"        // corLdInit, corLdCoreContext
#include "corLog/corLog.h"              // corLog*
#include "corRest/CorRestState.h"       // corRest
#include "corRest/corRestParamRegistry.h" // corRestParamLookup
#include "corRest/corRestStateInit.h"   // corRestStateInit
#include "corTree/CorNode.h"            // CorNode
#include "corTree/corTreeBuilder.h"     // corTree*
#include "corTree/corTreeLookup.h"      // corTreeLookup

#include "corNgsild/CorNgsild.h"        // corNgsild
#include "corNgsild/LdProblem.h"        // LD_ERROR_*
#include "corNgsild/ldCoreTermIds.h"    // ldCoreTermIdsInit
#include "corNgsild/ldExtensionTerms.h" // ldTemporalTermsAdd
#include "corNgsild/ldInit.h"           // ldInit
#include "corNgsild/ldParse.h"          // ldParseKeyHook, ldParseAliasesApply



#define VOCAB  "https://uri.etsi.org/ngsi-ld/default-context/"          // a name that no @context has expands to this + the name
#define CORE   "https://uri.etsi.org/ngsi-ld/"                          // ... and a core term's IRI starts with this

extern void corRestUriParamsParse(void);                                 // corRest's own: splits and decodes the query string
extern void ldParamHook(const char* name, const char* value);

static CorNgsild     testState;
static const char*   testContext;                                        // what every remote @context holds - NULL: none can be had
static __thread int  testStateUsed;                                      // the thread has a request to release



// -----------------------------------------------------------------------------
//
// testDownload - the download of a remote @context
//
static inline char* testDownload(const char* url, int* statusP)
{
  *statusP = (testContext != NULL) ? 200 : 404;
  return (testContext != NULL) ? strdup(testContext) : NULL;
}



// -----------------------------------------------------------------------------
//
// testLibraries - what the broker does once, at its start
//
static inline void testLibraries(void)
{
  static bool     done = false;
  static CorAlloc arena;
  static char     buf[4096];

  if (done == true)
    return;
  done = true;

  corAllocBufferInit(&arena, buf, sizeof(buf), 256 * 1024, NULL, "core context");
  COR_CHECK_INT(corLdInit(&arena, NULL, testDownload, NULL), 0);
  COR_CHECK_INT(ldExtensionTermsAdd(&arena), 0);
  COR_CHECK_INT(ldTemporalTermsAdd(&arena), 0);
  COR_CHECK_INT(ldCoreTermIdsInit(&arena), 0);
  COR_CHECK_INT(ldInit(), 0);
}



// -----------------------------------------------------------------------------
//
// testRequest -
//
static inline void testRequest(const char* url)
{
  testLibraries();
  if (testStateUsed != 0)
    corRestStateRelease();
  testStateUsed = 1;

  corRestStateInit(NULL, url, "GET");
  memset(&testState, 0, sizeof(testState));
  corRest.userData   = &testState;
  corNgsild.limit    = 20;
  corNgsild.contextP = corLdCoreContext();

  struct timespec now;
  clock_gettime(CLOCK_REALTIME, &now);
  corRest.requestStartTime = (uint64_t) now.tv_sec * 1000000000ULL + (uint64_t) now.tv_nsec;
}



// -----------------------------------------------------------------------------
//
// testParams -
//
static inline void testParams(const char* url)
{
  testRequest(url);
  corRestUriParamsParse();

  for (int ix = 0; ix < corRest.in.uriParamCount; ix++)
  {
    bool     ext;
    uint64_t bit = corRestParamLookup(corRest.in.uriParamV[ix].key, &ext);

    corRest.in.uriParamV[ix].bit = bit;
    corRest.in.uriParamMask     |= bit;
    ldParamHook(corRest.in.uriParamV[ix].key, corRest.in.uriParamV[ix].value);
  }
}



// -----------------------------------------------------------------------------
//
// testTree -
//
static inline CorNode* testTree(const char* json)
{
  if (testStateUsed == 0)
    testRequest("/ngsi-ld/v1/entities");

  char* text = corAlloc(&corRest.kalloc, strlen(json) + 1);

  strcpy(text, json);
  for (char* p = text; *p != 0; p++)
  {
    if (*p == '\'')
      *p = '"';
  }

  corRest.corJsonP       = corJsonCreate(&corRest.corJson, &corRest.kalloc);
  corNgsild.parseP       = (LdParseState*) corAlloc(&corRest.kalloc, sizeof(LdParseState));
  corRest.corJsonP->keyF = ldParseKeyHook;

  CorNode* treeP = corJsonParse(corRest.corJsonP, text);

  if (treeP == NULL)
    printf("the test's JSON is wrong: %s\n", json);
  COR_CHECK(treeP != NULL);
  corRest.in.requestTree = treeP;

  return treeP;
}



// -----------------------------------------------------------------------------
//
// testExpanded -
//
static inline CorNode* testExpanded(const char* json)
{
  CorNode* treeP = testTree(json);

  if (treeP != NULL)
  {
    corLdExpandTree(treeP, corLdCoreContext(), &corRest.kalloc);
    ldParseAliasesApply();
  }

  return treeP;
}



// -----------------------------------------------------------------------------
//
// testProblemClear -
//
static inline void testProblemClear(void)
{
  corRest.out.httpStatusCode   = 200;
  corRest.out.problemType      = NULL;
  corRest.out.problemTitle     = NULL;
  corRest.out.problemDetail[0] = 0;
  corRest.out.problemExtras    = NULL;
}



// -----------------------------------------------------------------------------
//
// testRejected -
//
static inline bool testRejectedAt(int status, const char* type, const char* text, const char* file, int line)
{
  bool ok = (corRest.out.httpStatusCode == status);

  ok &= (corRest.out.problemType != NULL) && (strcmp(corRest.out.problemType, type) == 0);
  ok &= (corRest.out.problemTitle != NULL) && (corRest.out.problemTitle[0] != 0);
  ok &= (strstr(corRest.out.problemDetail, text) != NULL);

  if (ok == false)
    printf("  %d %s '%s': '%s'\n", corRest.out.httpStatusCode, (corRest.out.problemType != NULL)? corRest.out.problemType : "-",
           (corRest.out.problemTitle != NULL)? corRest.out.problemTitle : "-", corRest.out.problemDetail);
  corUnitTestCheck(ok, text, file, line);
  testProblemClear();

  return ok;
}
#define testRejected(status, type, text)  testRejectedAt(status, type, text, __FILE__, __LINE__)
#define testBad(text)                     testRejectedAt(400, LD_ERROR_BAD_REQUEST_DATA, text, __FILE__, __LINE__)



// -----------------------------------------------------------------------------
//
// testAccepted -
//
static inline bool testAcceptedAt(const char* what, const char* file, int line)
{
  bool ok = (corRest.out.problemType == NULL);

  if (ok == false)
    printf("  %d %s: '%s'\n", corRest.out.httpStatusCode, corRest.out.problemType, corRest.out.problemDetail);
  corUnitTestCheck(ok, what, file, line);
  testProblemClear();

  return ok;
}
#define testAccepted()  testAcceptedAt("accepted", __FILE__, __LINE__)



// -----------------------------------------------------------------------------
//
// testExact -
//
static inline char* testExact(const char* s)
{
  size_t len = strlen(s);
  char*  p   = malloc(len + 1);

  memcpy(p, s, len + 1);
  return p;
}



// -----------------------------------------------------------------------------
//
// testSmallStack -
//
static inline void testSmallStack(void* (*func)(void*), void* arg)
{
  pthread_attr_t attr;
  pthread_t      thread;

  testLibraries();
  pthread_attr_init(&attr);
  pthread_attr_setstacksize(&attr, 256 * 1024);
  COR_CHECK_INT(pthread_create(&thread, &attr, func, arg), 0);
  pthread_join(thread, NULL);
  pthread_attr_destroy(&attr);
}

#endif  // CORNGSILD_TEST_TESTNGSILD_A_H_
