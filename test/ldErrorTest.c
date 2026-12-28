//
// FILE            ldErrorTest.c
//
// AUTHOR          Ken Zangelin
//
// Copyright 2026 Seamware
// SPDX-License-Identifier: Apache-2.0
//
// Errors, and the results of batch and distributed operations: ldError.c, ldBatchErrors.c, ldWriteResult.c
//
#include "testNgsild.B.h"               // bInit, bTree, bText, bError

#include "corNgsild/LdBatchErrors.h"    // ldBatchErrorList*
#include "corNgsild/LdProblem.h"        // LD_ERROR_*
#include "corNgsild/ldError.h"          // ldError, ldErrorExtraString, ldErrorExtraInt, ldGeoTypeConflict
#include "corNgsild/ldWriteResult.h"    // ldWriteResult*



COR_TEST(problemDetails)
{
  bInit();
  ldError(400, LD_ERROR_BAD_REQUEST_DATA, "A Title", "attribute '%s', %d", "P", 7);
  COR_CHECK_INT(corRest.out.httpStatusCode, 400);
  COR_CHECK_STR(corRest.out.problemType,    LD_ERROR_BAD_REQUEST_DATA);
  COR_CHECK_STR(corRest.out.problemTitle,   "A Title");
  COR_CHECK_STR(corRest.out.problemDetail,  "attribute 'P', 7");

  ldError(404, LD_ERROR_RESOURCE_NOT_FOUND, "Gone", "%s", "not here");                  // the last one counts
  COR_CHECK_STR(corRest.out.problemDetail,  "not here");
  COR_CHECK_STR(bError(),                   "404 Gone");

  int   size = sizeof(corRest.out.problemDetail);                                        // longer than there is room for
  char* longP = (char*) malloc(2 * size);
  memset(longP, 'x', 2 * size - 1);
  longP[2 * size - 1] = 0;
  ldError(400, LD_ERROR_BAD_REQUEST_DATA, "Long", "%s", longP);
  COR_CHECK_INT(strlen(corRest.out.problemDetail), size - 1);
  free(longP);
}

COR_TEST(problemExtras)
{
  bInit();
  ldErrorExtraString("nothing", NULL);
  COR_CHECK(corRest.out.problemExtras == NULL);
  ldErrorExtraString("a", "1");
  ldErrorExtraInt("b", 2);
  COR_CHECK_STR(bText(corRest.out.problemExtras), "{'a':'1','b':2}");
  bError();
  ldErrorExtraInt("b", 2);
  ldErrorExtraString("a", "1");
  COR_CHECK_STR(bText(corRest.out.problemExtras), "{'b':2,'a':'1'}");
}

COR_TEST(geoTypeConflict)
{
  bInit();
  ldGeoTypeConflict();
  COR_CHECK(strstr(corRest.out.problemDetail, "the Attribute") != NULL);
  COR_CHECK(corRest.out.problemExtras == NULL);
  COR_CHECK_STR(bError(), "409 Attribute Type Conflict");

  corNgsild.geoConflictAttr = (char*) "place";
  ldGeoTypeConflict();
  COR_CHECK(strstr(corRest.out.problemDetail, "'place'") != NULL);
  COR_CHECK_STR(corRest.out.problemType, LD_ERROR_CONFLICT);
  COR_CHECK_STR(bText(corRest.out.problemExtras), "{'attributeName':'place'}");
}



// -----------------------------------------------------------------------------
//
// The errors of a batch operation - BatchOperationResult, TS 104-175 § 5.2.6.8
//
COR_TEST(batchErrors)
{
  bInit();
  LdBatchErrorList list;

  ldBatchErrorListInit(&list, &corRest.kalloc);
  COR_CHECK_INT(ldBatchErrorListCount(&list), 0);
  COR_CHECK_INT(ldBatchErrorListCount(NULL),  0);
  COR_CHECK_STR(bText(ldBatchErrorListToTree(&list, &corRest.kalloc)), "[]");
  COR_CHECK_STR(bText(ldBatchErrorListToTree(NULL,  &corRest.kalloc)), "[]");

  char id[] = "urn:E1";                                                                  // the list keeps a copy
  ldBatchErrorListAdd(&list, id, 404, "type1", "title1", "detail1", NULL);
  id[5] = '2';
  ldBatchErrorListAdd(&list, id, 500, "type2", "title2", "detail2", "urn:R1");
  COR_CHECK_STR(bText(ldBatchErrorListToTree(&list, &corRest.kalloc)),
                "[{'entityId':'urn:E1','error':{'type':'type1','title':'title1','status':404,'detail':'detail1'}},"
                "{'entityId':'urn:E2','error':{'type':'type2','title':'title2','status':500,'detail':'detail2'},'registrationId':'urn:R1'}]");

  for (int i = 2; i < 100; i++)
  {
    snprintf(id, sizeof(id), "u%d", i);
    ldBatchErrorListAdd(&list, id, i, "", "", "", NULL);
  }
  COR_CHECK_INT(ldBatchErrorListCount(&list), 100);
  COR_CHECK_STR(list.entries[0].entityId,  "urn:E1");
  COR_CHECK_STR(list.entries[1].regId,     "urn:R1");
  COR_CHECK_STR(list.entries[99].entityId, "u99");
  COR_CHECK_INT(list.entries[99].statusCode, 99);
}

COR_TEST(batchErrorsWithoutAnAllocator)
{
  LdBatchErrorList list;

  ldBatchErrorListInit(NULL, NULL);
  ldBatchErrorListInit(&list, NULL);
  ldBatchErrorListAdd(&list, "urn:E1", 404, "", "", "", NULL);
  ldBatchErrorListAdd(NULL,  "urn:E1", 404, "", "", "", NULL);
  COR_CHECK_INT(ldBatchErrorListCount(&list), 0);
}

#if defined(__linux__)    // mocks
COR_TEST(batchErrorsOutOfMemory)
{
  bInit();
  LdBatchErrorList list;

  ldBatchErrorListInit(&list, bOomMock(0));
  ldBatchErrorListAdd(&list, "urn:E1", 404, "", "", "", NULL);
  COR_CHECK(bOomDoneMock());
  COR_CHECK_INT(ldBatchErrorListCount(&list), 0);
}
#endif  // mocks


// -----------------------------------------------------------------------------
//
// UpdateResult - TS 104-175 § 5.2.6.8: { updated[], notUpdated[] }
//
static LdWriteResult wr;

static void wrInit(void)
{
  bInit();
  ldWriteResultInit(&wr, corTreeArray(corRest.kallocP, "updated"), corTreeArray(corRest.kallocP, "notUpdated"));
  COR_CHECK(wr.anyOk == false);
}

#define SENT "{'id':'urn:E1','type':'T','scope':'/a','createdAt':1,'^P':1,'^Q':2}"

COR_TEST(writeResultSuccess)
{
  wrInit();
  ldWriteResultMerge(&wr, "urn:R1", 204, NULL, NULL, bTree(SENT), false);
  ldWriteResultMerge(&wr, "urn:R2", 200, NULL, NULL, bTree("{'^Q':1,'^S':2}"), false);     // each name once
  ldWriteResultMerge(&wr, "urn:R2", 299, NULL, NULL, NULL, false);
  COR_CHECK(wr.anyOk);
  COR_CHECK_STR(bText(wr.updatedP),    "['^P','^Q','^S']");
  COR_CHECK_STR(bText(wr.notUpdatedP), "[]");
}

COR_TEST(writeResultFailure)
{
  wrInit();
  ldWriteResultMerge(&wr, "urn:R1", 500, NULL,      NULL, bTree(SENT), true);
  ldWriteResultMerge(&wr, "urn:R2", 0,   "no wire", NULL, bTree("{'^P':1}"), false);
  ldWriteResultMerge(&wr, "urn:R2", 500, "no wire", NULL, NULL, false);
  COR_CHECK(wr.anyOk == false);
  COR_CHECK_STR(bText(wr.updatedP),    "[]");
  COR_CHECK_STR(bText(wr.notUpdatedP), "[{'attributeName':'^P','reason':'forward returned status 500','registrationId':'urn:R1','statusCode':500},"
                                       "{'attributeName':'^Q','reason':'forward returned status 500','registrationId':'urn:R1','statusCode':500},"
                                       "{'attributeName':'^P','reason':'forward failed: no wire','registrationId':'urn:R2'}]");
}

COR_TEST(writeResultNotFound)
{
  wrInit();
  ldWriteResultMerge(&wr, "urn:R1", 404, NULL, NULL, bTree("{'^P':1}"), true);
  COR_CHECK(wr.anyOk == false);
  COR_CHECK_STR(bText(wr.notUpdatedP), "[]");
  ldWriteResultMerge(&wr, "urn:R1", 404, NULL, NULL, bTree("{'^P':1}"), false);
  COR_CHECK_STR(bText(wr.notUpdatedP), "[{'attributeName':'^P','reason':'forward returned status 404','registrationId':'urn:R1','statusCode':404}]");
}

COR_TEST(writeResultPartial)
{
  wrInit();
  ldWriteResultMerge(&wr, "urn:R1", 204, NULL, NULL, bTree("{'^P':1}"), false);
  ldWriteResultMerge(&wr, "urn:R2", 207, NULL,
                     bTree("{'updated':['^P','^Q',7],'notUpdated':[{'attributeName':'^S','reason':'r1'},"
                           "'?',{'attributeName':'^U','reason':'r2','registrationId':'urn:R9'}]}"),
                     bTree("{'^P':1,'^Q':1,'^S':1,'^U':1}"), false);
  COR_CHECK_STR(bText(wr.updatedP),    "['^P','^Q']");
  COR_CHECK_STR(bText(wr.notUpdatedP), "[{'attributeName':'^S','reason':'r1','registrationId':'urn:R2'},"
                                       "{'attributeName':'^U','reason':'r2','registrationId':'urn:R9'}]");

  wrInit();
  ldWriteResultMerge(&wr, "urn:R2", 207, NULL, bTree("{'updated':1,'notUpdated':[]}"), bTree("{'^P':1}"), false);
  COR_CHECK(wr.anyOk);
  COR_CHECK_STR(bText(wr.updatedP),    "[]");
  COR_CHECK_STR(bText(wr.notUpdatedP), "[]");
}

COR_TEST(writeResultPartialWithoutResult)               // a 207 is never lost: not a word about the attributes sent is a failure
{
#define NO_RESULT "[{'attributeName':'^P','reason':'remote returned 207 Multi-Status without a result body','registrationId':'urn:R1','statusCode':207}]"
  const char* bodyV[] = { NULL, "[]", "'text'", "{}", "{'errors':[]}" };

  for (int i = 0; i < 5; i++)
  {
    wrInit();
    ldWriteResultMerge(&wr, "urn:R1", 207, NULL, (bodyV[i] != NULL) ? bTree(bodyV[i]) : NULL, bTree("{'^P':1}"), false);
    COR_CHECK_STR(bText(wr.notUpdatedP), NO_RESULT);
  }
}

COR_TEST(writeResultParts)
{
  wrInit();
  ldWriteResultNotUpdatedAdd(wr.notUpdatedP, "P", "why", NULL, 0);
  ldWriteResultUpdatedAdd(wr.updatedP, "P");
  ldWriteResultUpdatedAdd(wr.updatedP, "P");
  ldWriteResultFragUpdated(wr.updatedP, NULL);
  ldWriteResultFragNotUpdated(wr.notUpdatedP, NULL, "why", NULL, 0);
  COR_CHECK_STR(bText(wr.updatedP),    "['P']");
  COR_CHECK_STR(bText(wr.notUpdatedP), "[{'attributeName':'P','reason':'why'}]");
}
