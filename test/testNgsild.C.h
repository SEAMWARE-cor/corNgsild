#ifndef CORNGSILD_TEST_TESTNGSILD_C_H_
#define CORNGSILD_TEST_TESTNGSILD_C_H_

//
// FILE            testNgsild.C.h
//
// AUTHOR          Ken Zangelin
//
// Copyright 2026 Seamware
// SPDX-License-Identifier: Apache-2.0
//
// What the tests of the subscriptions, the registrations and the distributed operations share: the library set up as the
// broker sets it up, trees out of JSON and back, and an HTTP receiver on a port of its own
//
#include <arpa/inet.h>                                   // htons, inet_addr
#include <netinet/in.h>                                  // sockaddr_in
#include <pthread.h>                                     // pthread_create
#include <stdbool.h>                                     // bool
#include <stdint.h>                                      // uint64_t
#include <stdio.h>                                       // snprintf
#include <stdlib.h>                                      // malloc, free
#include <string.h>                                      // strcmp, strdup
#include <strings.h>                                     // strncasecmp
#include <sys/socket.h>                                  // socket, bind, listen
#include <unistd.h>                                      // close, read, usleep

#include "corBase/corUnitTest.h"                         // COR_TEST, COR_CHECK*
#include "corAlloc/corAlloc.h"                           // corAlloc
#include "corAlloc/corAllocBufferInit.h"                 // corAllocBufferInit
#include "corAlloc/corAllocBufferReset.h"                // corAllocBufferReset
#include "corAlloc/corAllocStrdup.h"                     // corAllocStrdup
#include "corTree/CorNode.h"                             // CorNode
#include "corTree/corTreeClone.h"                        // corTreeClone
#include "corTree/corTreeFree.h"                         // corTreeFree
#include "corTree/corTreeLookup.h"                       // corTreeLookup
#include "corTree/corTreeBuilder.h"                      // corTreeChildAdd
#include "corJson/corJsonCreate.h"                       // corJsonCreate
#include "corJson/corJsonParse.h"                        // corJsonParse
#include "corJson/corJsonRender.h"                       // corJsonFastRender
#include "corJson/corJsonRenderSize.h"                   // corJsonFastRenderSize
#include "corJsonld/corLdInit.h"                         // corLdInit
#include "corJsonld/corLdDownload.h"                     // corLdContextFromUrl
#include "corJsonld/corLdExpandTree.h"                   // corLdExpandTree
#include "corRest/corRest.h"                             // corRest
#include "corRest/corRestClient.h"                       // corRestClientInit

#include "corNgsild/CorNgsild.h"                         // corNgsild
#include "corNgsild/ldCoreTermIds.h"                     // ldCoreTermIdsInit
#include "corNgsild/ldExtensionTerms.h"                  // ldExtensionTermsAdd
#include "corNgsild/ldForwarding.h"                      // ldForwardingRegister
#include "corNgsild/ldInit.h"                            // ldInit
#include "corNgsild/LdSubCache.h"                        // LdSubCache
#include "corNgsild/ldSubCache.h"                        // ldSubCacheCreate



// -----------------------------------------------------------------------------
//
// TEST_CONTEXT - the user @context the tests' "download" serves: every term under https://example.org/
//
#define TEST_CONTEXT      "http://context.test/building.jsonld"
#define TEST_CONTEXT_BODY "{\"@context\":{\"Building\":\"https://example.org/Building\",\"Tower\":\"https://example.org/Tower\","  \
                          "\"Room\":\"https://example.org/Room\",\"temperature\":\"https://example.org/temperature\","              \
                          "\"humidity\":\"https://example.org/humidity\",\"name\":\"https://example.org/name\","                     \
                          "\"position\":\"https://example.org/position\",\"partOf\":\"https://example.org/partOf\"}}"

#define EX "https://example.org/"



static CorAlloc testContextAlloc;
static char     testContextBuffer[64 * 1024];
static int      testDownloads = 0;

static char*                       (*testDownloadMore)(const char* url) = NULL;   // a test's own @contexts: a malloc'ed body, or NULL
static CorLdErrorFunction          testContextErrorF  = NULL;                    // told what is wrong with an @context

__attribute__((unused)) static char* testDownload(const char* url, int* statusCodeP)
{
  ++testDownloads;

  if (strcmp(url, TEST_CONTEXT) == 0)
  {
    *statusCodeP = 200;
    return strdup(TEST_CONTEXT_BODY);
  }

  char* body = (testDownloadMore != NULL) ? testDownloadMore(url) : NULL;

  *statusCodeP = (body != NULL) ? 200 : 404;
  return body;
}



// -----------------------------------------------------------------------------
//
// testRequest - a request's state on this thread, as corRest prepares it
//
__attribute__((unused)) static void testRequest(void)
{
  memset(&corRest, 0, sizeof(corRest));
  corAllocBufferInit(&corRest.kalloc, corRest.kallocBuffer, sizeof(corRest.kallocBuffer), 256 * 1024, NULL, "test");
  corRest.corJsonP         = corJsonCreate(&corRest.corJson, &corRest.kalloc);
  corRest.kallocP          = &corRest.kalloc;
  corRest.requestStartTime = 1700000000000000000ULL;
  corRest.out.headerV      = corRest.out.headers;
  corRest.out.headerSize   = COR_REST_INITIAL_KV_SLOTS;
  corRest.in.httpHeaderV   = corRest.in.httpHeaders;
  memset(&corNgsild, 0, sizeof(corNgsild));
}



// -----------------------------------------------------------------------------
//
// testRequestEnd - its arena given back
//
extern void corNgsildFallbackRelease(void);

__attribute__((unused)) static void testRequestEnd(void)
{
  corNgsildFallbackRelease();
  corAllocBufferReset(&corRest.kalloc, true);
}



// -----------------------------------------------------------------------------
//
// testInit - the library as the broker starts it, and a request
//
__attribute__((unused)) static void testInit(void)
{
  corAllocBufferInit(&testContextAlloc, testContextBuffer, sizeof(testContextBuffer), 256 * 1024, NULL, "contexts");
  corAllocThreadSafe(&testContextAlloc);

  COR_CHECK_INT(corLdInit(&testContextAlloc, NULL, testDownload, testContextErrorF), 0);
  COR_CHECK_INT(ldExtensionTermsAdd(&testContextAlloc), 0);
  COR_CHECK_INT(ldCoreTermIdsInit(&testContextAlloc), 0);
  COR_CHECK_INT(ldInit(), 0);
  COR_CHECK_INT(corRestClientInit(4, 60, "test"), 0);

  testRequest();
}



// -----------------------------------------------------------------------------
//
// testContext - the request has the tests' user @context
//
__attribute__((unused)) static void testContext(void)
{
  corNgsild.contextP = corLdContextFromUrl(TEST_CONTEXT, &corRest.kalloc);
  COR_CHECK(corNgsild.contextP != NULL);
}



// -----------------------------------------------------------------------------
//
// J - a tree out of JSON, in the request's arena: ' for "
//
__attribute__((unused)) static CorNode* J(const char* json)
{
  char* copy = corAllocStrdup(&corRest.kalloc, json);

  for (char* p = copy; *p != 0; p++)
  {
    if (*p == '\'')
      *p = '"';
  }

  CorNode* treeP = corJsonParse(corRest.corJsonP, copy);

  if (treeP == NULL)
    corUnitTestCheck(false, json, __FILE__, __LINE__);

  return treeP;
}



// -----------------------------------------------------------------------------
//
// X - a tree out of JSON (J), its terms expanded with the request's @context, as the broker does with a payload
//
__attribute__((unused)) static CorNode* X(const char* json)
{
  CorNode* treeP = J(json);

  corLdExpandTree(treeP, corNgsild.contextP, &corRest.kalloc);
  return treeP;
}



// -----------------------------------------------------------------------------
//
// S - a tree as JSON text, " as ', in the request's arena; "NULL" for none
//
__attribute__((unused)) static const char* S(CorNode* treeP)
{
  if (treeP == NULL)
    return "NULL";

  CorNode value = *treeP;

  value.name = NULL;
  value.next = NULL;

  char* buf = corAlloc(&corRest.kalloc, corJsonFastRenderSize(&value) + 1);

  corJsonFastRender(&value, buf);
  for (char* p = buf; *p != 0; p++)
  {
    if (*p == '"')
      *p = '\'';
  }

  return buf;
}



// -----------------------------------------------------------------------------
//
// M - a member of a tree by its path, "a.b.0.c" (a number: an array's item); NULL: not there
//
__attribute__((unused)) static CorNode* M(CorNode* treeP, const char* path)
{
  char buf[512];

  snprintf(buf, sizeof(buf), "%s", path);

  for (char* step = strtok(buf, "|"); (step != NULL) && (treeP != NULL); step = strtok(NULL, "|"))
  {
    if (treeP->type == CorArray)
    {
      treeP = treeP->value.head;
      for (int i = atoi(step); (i > 0) && (treeP != NULL); i--)
        treeP = treeP->next;
    }
    else
      treeP = corTreeLookup(treeP, step);
  }

  return treeP;
}



// -----------------------------------------------------------------------------
//
// V - the string value of a member by its path (M); NULL: not there, or no string
//
__attribute__((unused)) static const char* V(CorNode* treeP, const char* path)
{
  CorNode* nodeP = M(treeP, path);

  return ((nodeP != NULL) && (nodeP->type == CorString)) ? nodeP->value.s : NULL;
}



// -----------------------------------------------------------------------------
//
// TestPeer - an HTTP receiver: each request answered with the next of its canned answers (the last one again when there
// are no more), the requests kept
//
// An answer is written as it is; NULL: the connection closed with nothing written; "-<ms>": silence for so long, then closed.
//
#define TEST_PEER_MAX 256
#define TEST_PEER_LIVE 256

#ifndef MSG_NOSIGNAL
#define MSG_NOSIGNAL 0                                    // macOS
#endif

typedef struct TestPeer
{
  int               fd;
  int               port;
  char              url[64];                      // http://127.0.0.1:<port>
  const char**      answerV;
  int               answerN;
  pthread_t         tid;
  pthread_mutex_t   mutex;
  int               requestN;
  int               liveV[TEST_PEER_LIVE];        // the connections there are
  int               liveN;
  char*             requestV[TEST_PEER_MAX];      // the head and the body, as they came
  bool              stop;
} TestPeer;

#define ANSWER_200 "HTTP/1.1 200 OK\r\nContent-Length: 0\r\n\r\n"
#define ANSWER_204 "HTTP/1.1 204 No Content\r\nConnection: close\r\n\r\n"
#define ANSWER_500 "HTTP/1.1 500 Internal Server Error\r\nContent-Length: 0\r\nConnection: close\r\n\r\n"

typedef struct TestPeerConn
{
  TestPeer* peerP;
  int       fd;
} TestPeerConn;

__attribute__((unused)) static void* testPeerConn(void* vP)
{
  TestPeerConn* cP    = (TestPeerConn*) vP;
  TestPeer*     peerP = cP->peerP;
  int           fd    = cP->fd;
  int           size  = 1024 * 1024;
  char*         buf   = (char*) malloc(size + 1);
  int           len   = 0;

  free(cP);

  while (true)
  {
    char* endP = NULL;
    int   need = -1;

    buf[len] = 0;
    if ((endP = strstr(buf, "\r\n\r\n")) != NULL)
    {
      int   bodyLen = 0;
      char* p       = strcasestr(buf, "\r\nContent-Length:");

      if ((p != NULL) && (p < endP))
        bodyLen = atoi(&p[17]);
      need = (int) (endP + 4 - buf) + bodyLen;
    }

    if ((need < 0) || (len < need))
    {
      int n = (int) read(fd, &buf[len], size - len);
      if (n <= 0)
        break;
      len += n;
      continue;
    }

    pthread_mutex_lock(&peerP->mutex);
    int ix = peerP->requestN;
    if (ix < TEST_PEER_MAX)
      peerP->requestV[ix] = strndup(buf, need);
    peerP->requestN++;
    pthread_mutex_unlock(&peerP->mutex);

    memmove(buf, &buf[need], len - need);
    len -= need;

    const char* answer = peerP->answerV[(ix < peerP->answerN) ? ix : peerP->answerN - 1];

    if ((answer != NULL) && (answer[0] == '-'))
      usleep(atoi(&answer[1]) * 1000);

    bool last = (answer == NULL) || (answer[0] == '-') || (strstr(answer, "Connection: close") != NULL);

    if ((answer != NULL) && (answer[0] != '-') && (send(fd, answer, strlen(answer), MSG_NOSIGNAL) < 0))
      last = true;

    if (last == true)
      break;
  }

  free(buf);

  pthread_mutex_lock(&peerP->mutex);
  for (int i = 0; i < peerP->liveN; i++)
  {
    if (peerP->liveV[i] == fd)
    {
      peerP->liveV[i] = peerP->liveV[--peerP->liveN];
      break;
    }
  }
  close(fd);
  pthread_mutex_unlock(&peerP->mutex);                     // the last use of the peer
  return NULL;
}

__attribute__((unused)) static void* testPeerThread(void* vP)
{
  TestPeer* peerP = (TestPeer*) vP;

  while (true)
  {
    int fd = accept(peerP->fd, NULL, NULL);

    if (fd < 0)
      return NULL;

    pthread_mutex_lock(&peerP->mutex);
    bool room = peerP->liveN < TEST_PEER_LIVE;
    if (room == true)
      peerP->liveV[peerP->liveN++] = fd;
    pthread_mutex_unlock(&peerP->mutex);
    if (room == false)
    {
      printf("  more connections than TEST_PEER_LIVE\n");
      close(fd);
      continue;
    }

    TestPeerConn* cP = (TestPeerConn*) malloc(sizeof(TestPeerConn));
    pthread_t     tid;

    cP->peerP = peerP;
    cP->fd    = fd;
    pthread_create(&tid, NULL, testPeerConn, cP);
    pthread_detach(tid);
  }
}

__attribute__((unused)) static void testPeerStart(TestPeer* peerP, const char** answerV, int answerN)
{
  struct sockaddr_in addr = { .sin_family = AF_INET, .sin_port = 0 };
  socklen_t          len  = sizeof(addr);

  memset(peerP, 0, sizeof(*peerP));
  pthread_mutex_init(&peerP->mutex, NULL);
  addr.sin_addr.s_addr = inet_addr("127.0.0.1");
  peerP->answerV       = answerV;
  peerP->answerN       = answerN;
  peerP->fd            = socket(AF_INET, SOCK_STREAM, 0);

  COR_CHECK_INT(bind(peerP->fd, (struct sockaddr*) &addr, sizeof(addr)), 0);
  COR_CHECK_INT(listen(peerP->fd, 64), 0);
  getsockname(peerP->fd, (struct sockaddr*) &addr, &len);

  peerP->port = ntohs(addr.sin_port);
  snprintf(peerP->url, sizeof(peerP->url), "http://127.0.0.1:%d", peerP->port);
  pthread_create(&peerP->tid, NULL, testPeerThread, peerP);
}

__attribute__((unused)) static int testPeerCount(TestPeer* peerP)
{
  pthread_mutex_lock(&peerP->mutex);
  int n = peerP->requestN;
  pthread_mutex_unlock(&peerP->mutex);

  return n;
}

__attribute__((unused)) static const char* testPeerRequest(TestPeer* peerP, int ix)
{
  return ((ix < testPeerCount(peerP)) && (ix < TEST_PEER_MAX)) ? peerP->requestV[ix] : "(no request)";
}



// -----------------------------------------------------------------------------
//
// testPeerBody - the body of a request, as a tree; NULL: no such request, no body, or no JSON
//
__attribute__((unused)) static CorNode* testPeerBody(TestPeer* peerP, int ix)
{
  const char* p = strstr(testPeerRequest(peerP, ix), "\r\n\r\n");

  return ((p == NULL) || (p[4] == 0)) ? NULL : corJsonParse(corRest.corJsonP, corAllocStrdup(&corRest.kalloc, &p[4]));
}



// -----------------------------------------------------------------------------
//
// testPeerHeader - the value of a request's header, in the request's arena; NULL: not there
//
__attribute__((unused)) static const char* testPeerHeader(TestPeer* peerP, int ix, const char* name)
{
  const char* p    = testPeerRequest(peerP, ix);
  const char* endP = strstr(p, "\r\n\r\n");
  size_t      len  = strlen(name);

  while ((endP != NULL) && ((p = strstr(p, "\r\n")) != NULL) && (p < endP))
  {
    p += 2;
    if ((strncasecmp(p, name, len) == 0) && (p[len] == ':'))
    {
      const char* valueP = &p[len + 1 + strspn(&p[len + 1], " ")];
      int         n      = (int) strcspn(valueP, "\r");
      char*       buf    = corAlloc(&corRest.kalloc, n + 1);

      memcpy(buf, valueP, n);
      buf[n] = 0;
      return buf;
    }
  }

  return NULL;
}

__attribute__((unused)) static void testPeerStop(TestPeer* peerP)
{
  shutdown(peerP->fd, SHUT_RDWR);
  close(peerP->fd);
  pthread_join(peerP->tid, NULL);

  // The peer and its answers belong to the test: no connection uses them once it goes on
  pthread_mutex_lock(&peerP->mutex);
  for (int i = 0; i < peerP->liveN; i++)
    shutdown(peerP->liveV[i], SHUT_RDWR);
  while (peerP->liveN > 0)
  {
    pthread_mutex_unlock(&peerP->mutex);
    usleep(500);
    pthread_mutex_lock(&peerP->mutex);
  }
  for (int i = 0; (i < peerP->requestN) && (i < TEST_PEER_MAX); i++)
    free(peerP->requestV[i]);
  peerP->requestN = 0;
  pthread_mutex_unlock(&peerP->mutex);
}



// -----------------------------------------------------------------------------
//
// testForwarding - requests forwarded over HTTP: the transport is the application's, as an LdForwardingPlugin
//
__attribute__((unused)) static int testHttpSend(LdForwardRequest* reqP, LdForwardResponse* respP)
{
  CorRestClientRequest  req;
  CorRestClientResponse resp;

  corRestClientRequestInit(&req, reqP->verb, reqP->endpoint, respP->allocP);
  for (int i = 0; i < reqP->headerCount; i++)
    corRestClientRequestHeader(&req, reqP->headerV[i].key, reqP->headerV[i].value);
  if (reqP->body != NULL)
    corRestClientRequestBody(&req, reqP->body, reqP->bodyLen);
  corRestClientRequestTimeout(&req, reqP->connectTimeoutMs, reqP->requestTimeoutMs);

  if (corRestClientSend(&req, &resp) != 0)
  {
    snprintf(respP->errorDetail, sizeof(respP->errorDetail), "%s", resp.errorDetail);
    respP->error = 1;
  }
  else
  {
    respP->statusCode  = resp.statusCode;
    respP->bodyLen     = resp.bodyLen;
    respP->headerCount = resp.headerCount;
    respP->headerV     = (CorRestKeyValue*) corAlloc(respP->allocP, (resp.headerCount + 1) * sizeof(CorRestKeyValue));
    if (resp.bodyLen > 0)
    {
      respP->body = corAlloc(respP->allocP, resp.bodyLen + 1);
      memcpy(respP->body, resp.body, resp.bodyLen);
      respP->body[resp.bodyLen] = 0;
    }
    for (int i = 0; i < resp.headerCount; i++)
    {
      respP->headerV[i].key   = corAllocStrdup(respP->allocP, resp.headerV[i].key);
      respP->headerV[i].value = corAllocStrdup(respP->allocP, resp.headerV[i].value);
    }
  }

  corRestClientResponseCleanup(&resp);
  corRestClientRequestCleanup(&req);
  return respP->error;
}

__attribute__((unused)) static void testForwarding(void)
{
  static const char* const        schemeV[] = { "http", "https", NULL };
  static const LdForwardingPlugin plugin    = { .alias = "http", .schemes = schemeV, .send = testHttpSend };

  COR_CHECK(ldForwardingRegister(&plugin) == true);
}

#endif  // CORNGSILD_TEST_TESTNGSILD_C_H_
