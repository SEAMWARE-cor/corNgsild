//
// FILE            ldHooksTest.c
//
// AUTHOR          Ken Zangelin
//
// Copyright 2026 Seamware
// SPDX-License-Identifier: Apache-2.0
//
// ldHooks.c - what a request's body and its answer go through, on their way to and from the service routine
//
#include "corRest/corRestInit.h"                         // corRestPrepare, corRestProcessInProcess
#include "corRest/corRestHooks.h"                        // corRestSetPreServiceHook
#include "corNgsild/LdOp.h"                              // LdOpCreateEntity
#include "corNgsild/LdProblem.h"                         // LD_ERROR_*
#include "corNgsild/ldError.h"                           // ldError
#include "corNgsild/ldHooks.h"                           // ldAcceptPrecondition
#include "corNgsild/ldParams.h"                          // LD_PARAM_*

#include "testNgsild.C.h"                                // testInit, J, S
#include "mocks.h"                                       // mallocMock



#define JSON  "application/json"
#define LD    "application/ld+json"
#define LINK  "<" TEST_CONTEXT ">; rel=\"http://www.w3.org/ns/json-ld#context\"; type=\"application/ld+json\""
#define CTX   "'@context':'" TEST_CONTEXT "'"
#define URI   "'id':'urn:B1'"
#define ALL   (~(uint64_t) 0)

static char        got[16 * 1024];                       // the body as the service routine sees it
static char        early[4096];                          // what a batch has refused before it begins
static bool        routineRan;
static const char* answer       = NULL;                  // the routine's answer, as JSON
static int         answerStatus = 200;
static void      (*prepare)(void) = NULL;                // ... and what it sets in the request's state

static bool routine(void)
{
  routineRan = true;
  snprintf(got, sizeof(got), "%s", S(corRest.in.requestTree));
  snprintf(early, sizeof(early), "%s", (corNgsild.batchPreErrors != NULL) ? S(corNgsild.batchPreErrors) : "");
  corRest.out.httpStatusCode = answerStatus;
  if (answer != NULL)
    corRest.out.responseTree = corTreeClone(corRest.kallocP, J(answer));
  if (prepare != NULL)
    prepare();
  return true;
}

static CorRestServiceSimplified routeV[] =
{
  { CorVerbPost,   "/ngsi-ld/v1/entities",                 routine, ALL, LdOpCreateEntity,        NULL, {}, NULL, NULL, ALL },
  { CorVerbGet,    "/ngsi-ld/v1/entities",                 routine, ALL, LdOpQueryEntities,       NULL, {}, NULL, NULL, ALL },
  { CorVerbHead,   "/ngsi-ld/v1/entities",                 routine, ALL, LdOpQueryEntities,       NULL, {}, NULL, NULL, ALL },
  { CorVerbGet,    "/ngsi-ld/v1/entities/*",               routine, ALL, LdOpRetrieveEntity,      NULL, {}, NULL, NULL, ALL },
  { CorVerbPatch,  "/ngsi-ld/v1/entities/*",               routine, ALL, LdOpMergeEntity,         NULL, {}, NULL, NULL, ALL },
  { CorVerbDelete, "/ngsi-ld/v1/entities/*",               routine, ALL, LdOpDeleteEntity,        NULL, {}, NULL, NULL, ALL },
  { CorVerbPatch,  "/ngsi-ld/v1/entities/*/attrs/*",       routine, ALL, LdOpUpdateEntity,        NULL, {}, NULL, NULL, ALL },
  { CorVerbPut,    "/ngsi-ld/v1/entities/*/attrs/*/value", routine, ALL, LdOpReplaceAttr,         NULL, {}, NULL, NULL, ALL },
  { CorVerbPost,   "/ngsi-ld/v1/entityOperations/create",  routine, ALL, LdOpBatchCreate,         NULL, { .features = { .entityArrayBody = 1 } }, NULL, NULL, ALL },
  { CorVerbPost,   "/ngsi-ld/v1/entityOperations/delete",  routine, ALL, LdOpBatchDelete,         NULL, {}, NULL, NULL, ALL },
  { CorVerbPost,   "/ngsi-ld/v1/entityOperations/query",   routine, ALL, LdOpBatchQuery,          NULL, {}, NULL, NULL, ALL },
  { CorVerbPost,   "/ngsi-ld/v1/temporal/entities",        routine, ALL, LdOpUpsertTemporal, NULL, {}, NULL, NULL, ALL },
  { CorVerbPost,   "/ngsi-ld/v1/subscriptions",            routine, ALL, LdOpCreateSubscription,  NULL, {}, NULL, NULL, ALL },
  { CorVerbPatch,  "/ngsi-ld/v1/subscriptions/*",          routine, ALL, LdOpUpdateSubscription,  NULL, {}, NULL, NULL, ALL },
  { CorVerbPost,   "/ngsi-ld/v1/csourceSubscriptions",     routine, ALL, LdOpCreateCsourceSubscription, NULL, {}, NULL, NULL, ALL },
  { CorVerbPost,   "/ngsi-ld/v1/csourceRegistrations",     routine, ALL, LdOpCreateRegistration,       NULL, {}, NULL, NULL, ALL },
  { CorVerbPost,   "/ngsi-ld/v1/jsonldContexts",           routine, ALL, 0,                       NULL, {}, NULL, NULL, ALL },
  { CorVerbPost,   "/ngsi-ld/v1/snapshots",                routine, ALL, LdOpCreateSnapshot,      NULL, {}, NULL, NULL, ALL },
  { CorVerbPost,   "/ngsi-ld/ex/v1/invoke",                routine, ALL, LdOpInvokeService,       NULL, {}, NULL, NULL, ALL },
  { CorVerbPost,   "/policies",                            routine, ALL, 0,                       NULL, { .features = { .plainJsonBody = 1 } }, NULL, NULL, ALL },
  { CorVerbGet,    "/v2/entities",                         routine, ALL, LdOpQueryEntities,       NULL, { .features = { .noLdContext = 1, .ownAccept = 1 } }, NULL, NULL, ALL },
  { CorVerbGet,    "/version",                             routine, ALL, 0,                       NULL, {}, NULL, NULL, ALL },
  { CorVerbHead,   "/version",                             routine, ALL, 0,                       NULL, {}, NULL, NULL, ALL },
};

static char*            respBody;
static CorRestKeyValue* respV;
static int              respN;

static const char* respHeader(const char* name)
{
  for (int i = 0; i < respN; i++)
  {
    if (strcasecmp(respV[i].key, name) == 0)
      return respV[i].value;
  }
  return NULL;
}

static CorRestKeyValue extra = { NULL, NULL };           // one more header

static char* quotes(const char* text)
{
  char* copy = corAllocStrdup(&corRest.kalloc, (text != NULL) ? text : "");

  for (char* p = copy; *p != 0; p++)
    *p = (*p == '\'') ? '"' : *p;
  return copy;
}

static int request(CorRestVerb verb, const char* path, const char* contentType, const char* link, const char* accept, const char* body)
{
  CorRestKeyValue hV[4];
  int             hN  = 0;
  int             len = 0;

  if (contentType != NULL) { hV[hN].key = (char*) "Content-Type"; hV[hN++].value = (char*) contentType; }
  if (link        != NULL) { hV[hN].key = (char*) "Link";         hV[hN++].value = corAllocStrdup(&corRest.kalloc, link); }
  if (accept      != NULL) { hV[hN].key = (char*) "Accept";       hV[hN++].value = (char*) accept; }
  if (extra.key   != NULL) { hV[hN++] = extra; }

  got[0]     = 0;
  early[0]   = 0;
  routineRan = false;
  body       = (body != NULL) ? quotes(body) : NULL;
  return corRestProcessInProcess(verb, path, hV, hN, body, (body != NULL) ? (int) strlen(body) : 0, &corRest.kalloc, &respBody, &len, &respV, &respN);
}

// What became of a body: as the service routine sees it, or "<status> <title>"
static const char* in(CorRestVerb verb, const char* path, const char* contentType, const char* link, const char* body)
{
  int status = request(verb, path, contentType, link, NULL, body);

  if (routineRan == true)
    return got;

  const char* title = ((respBody != NULL) && (respBody[0] == '{')) ? V(corJsonParse(corRest.corJsonP, respBody), "title") : NULL;

  snprintf(got, sizeof(got), "%d %s", status, (title != NULL) ? title : "-");
  return got;
}

static bool noContext = false;                           // the pre-service hook leaves the @context to the answer

static bool preService(void) { return (noContext == true) || (ldAcceptPrecondition() && (ldContextResolve() || (corRest.in.verb != CorVerbGet))); }

static void init(void)
{
  testInit();
  corRestSetPreServiceHook(preService);
  COR_CHECK_INT(corRestPrepare(routeV, sizeof(routeV) / sizeof(routeV[0]), 1), 0);
}

typedef struct Case { CorRestVerb verb; const char* path; const char* ct; const char* link; const char* body; const char* want; } Case;

static void cases(const Case* v, int n)
{
  for (int i = 0; i < n; i++)
  {
    const char* result = in(v[i].verb, v[i].path, v[i].ct, v[i].link, v[i].body);

    if (strcmp(result, v[i].want) != 0)
      printf("  %d: %s %.300s\n", i, v[i].path, v[i].body);
    COR_CHECK_STR(result, v[i].want);
  }
}

#define CASES(v) cases(v, sizeof(v) / sizeof(v[0]))
#define E  "/ngsi-ld/v1/entities"
#define E1 "/ngsi-ld/v1/entities/urn:B1"
#define SUB "/ngsi-ld/v1/subscriptions"
#define REG "/ngsi-ld/v1/csourceRegistrations"
#define TEMP "/ngsi-ld/v1/temporal/entities"
#define QUERY "/ngsi-ld/v1/entityOperations/query"
#define BATCH "/ngsi-ld/v1/entityOperations/create"
#define VOCAB "https://uri.etsi.org/ngsi-ld/default-context/"



// TS 104-176 § 6.2.4: where the @context of a request is
COR_TEST(whereTheContextIs)
{
  static const Case v[] =
  {
    { CorVerbPost, E, JSON, LINK, "{" URI ",'type':'Building'}",             "{'id':'urn:B1','type':'" EX "Building'}" },
    { CorVerbPost, E, JSON, NULL, "{" URI ",'type':'Building'}",             "{'id':'urn:B1','type':'" VOCAB "Building'}" },
    { CorVerbPost, E, LD,   NULL, "{" CTX "," URI ",'type':'Building'}",     "{'id':'urn:B1','type':'" EX "Building'}" },
    { CorVerbPost, E, LD,   NULL, "{" URI ",'type':'Building'}",             "400 Missing @context" },
    { CorVerbPost, E, LD,   LINK, "{" CTX "," URI ",'type':'Building'}",     "400 Conflicting @context" },
    { CorVerbPost, E, JSON, NULL, "{" CTX "," URI ",'type':'Building'}",     "400 Unexpected @context" },
    { CorVerbPost, E, JSON, "<http://other.test/>; rel=\"next\"", "{" URI ",'type':'Building'}", "{'id':'urn:B1','type':'" VOCAB "Building'}" },
    // Several links in the one header (RFC 8288 § 3)
    { CorVerbPost, E, JSON, "<http://other.test/>; rel=\"next\", " LINK, "{" URI ",'type':'Building'}", "{'id':'urn:B1','type':'" EX "Building'}" },
    { CorVerbPost, E, JSON, " " LINK, "{" URI ",'type':'Building'}",         "{'id':'urn:B1','type':'" EX "Building'}" },
    { CorVerbPost, BATCH, JSON, "<http://other.test/>; rel=\"next\", " LINK, "[{" URI ",'type':'Building'}]", "[{'id':'urn:B1','type':'" EX "Building'}]" },
    // Not to be had
    { CorVerbPost, E, JSON, "<http://none.test/>; rel=\"http://www.w3.org/ns/json-ld#context\"", "{" URI ",'type':'Building'}", "504 Context Not Available" },
    { CorVerbPost, E, LD, NULL, "{'@context':'http://none.test/'," URI ",'type':'Building'}",             "504 Context Not Available" },
    { CorVerbPost, E, LD, NULL, "{'@context':['" TEST_CONTEXT "','http://none.test/']," URI ",'type':'Building'}", "504 Context Not Available" },
    { CorVerbPost, E, LD, NULL, "{'@context':['" TEST_CONTEXT "',{'x':'http://x.test/x'}]," URI ",'type':'x'}",    "{'id':'urn:B1','type':'http://x.test/x'}" },
    { CorVerbPost, E, LD, NULL, "{'@context':{'x':'http://x.test/x'}," URI ",'type':'x'}",                         "{'id':'urn:B1','type':'http://x.test/x'}" },
    // The core @context's own URL is no failure
    { CorVerbPost, E, JSON, "<https://uri.etsi.org/ngsi-ld/v1/ngsi-ld-core-context-v1.9.jsonld>; rel=\"http://www.w3.org/ns/json-ld#context\"", "{" URI ",'type':'Building'}",
      "{'id':'urn:B1','type':'" VOCAB "Building'}" },
    // Embedded (TS 104-175 § 5.3.2.2, § 8.2.4)
    { CorVerbPost, E, LD, NULL, "{" CTX "," URI ",'type':'Building','name':{'type':'Property','value':1," CTX "}}",            "400 Embedded @context" },
    { CorVerbPost, E, LD, NULL, "{" CTX "," URI ",'type':'Building','name':{'type':'Property','value':[1,{" CTX "}]}}",        "400 Embedded @context" },
    // A body that is no object
    { CorVerbPost, E, JSON, LINK, "'x'",  "'x'" },
    { CorVerbPost, E, LD,   NULL, "17",   "400 Missing @context" },
    // @graph is not acted on
    { CorVerbPost, E, JSON, LINK, "{'@graph':[{'a':1}]," URI ",'type':'Building'}",      "{'id':'urn:B1','type':'" EX "Building'}" },
    { CorVerbPost, BATCH, JSON, LINK, "[{'@graph':[1]," URI ",'type':'Building'},7]",    "[{'id':'urn:B1','type':'" EX "Building'},7]" },
  };

  init();
  CASES(v);

  // The default user @context, for a request that names none
  ldDefaultContextUrl = (char*) TEST_CONTEXT;
  COR_CHECK_STR(in(CorVerbPost, E, JSON, NULL, "{" URI ",'type':'Building'}"), "{'id':'urn:B1','type':'" EX "Building'}");
  ldDefaultContextUrl = NULL;
  testRequestEnd();
}



// Bodies that are no JSON-LD: as they came
COR_TEST(notJsonLd)
{
  static const Case v[] =
  {
    { CorVerbPost, "/ngsi-ld/v1/jsonldContexts",   JSON, LINK, "{'@context':{'a':'http://a.test/a'}}",  "{'@context':{'a':'http://a.test/a'}}" },
    { CorVerbPut,  E1 "/attrs/temperature/value",  JSON, LINK, "{'Building':[],'type':''}",             "{'Building':[],'type':''}" },
    { CorVerbPut,  E1 "/attrs/temperature/value",  JSON, LINK, "45",                                    "45" },
    { CorVerbPost, "/ngsi-ld/ex/v1/invoke",        JSON, LINK, "{'Building':1,'list':[]}",              "{'Building':1,'list':[]}" },
    { CorVerbPost, "/policies",                    JSON, LINK, "{'Building':1,'@context':'x'}",         "{'Building':1,'@context':'x'}" },
  };

  init();
  CASES(v);
  testRequestEnd();
}



// Before the expansion: what is wrong whatever the names mean
COR_TEST(theRawBody)
{
  static const Case v[] =
  {
    { CorVerbPost, E, JSON, LINK, "{" URI "," URI "}",                                             "400 Duplicate Member" },
    { CorVerbPost, E, JSON, LINK, "{" URI ",'a':{'value':[{'b':1,'b':2}]}}",                       "400 Duplicate Member" },
    { CorVerbPost, E, JSON, LINK, "{" URI ",'type':'Building','name':{'value':[]}}",               "400 Empty Structure" },
    { CorVerbPost, E, JSON, LINK, "[]",                                                            "400 Empty Structure" },
    { CorVerbPost, "/ngsi-ld/v1/snapshots", JSON, NULL, "{'x':[]}",                                "{'" VOCAB "x':[]}" },
    // JSON, verbatim: a JsonProperty's
    { CorVerbPost, E, JSON, LINK, "{" URI ",'type':'Building','name':{'type':'JsonProperty','json':{'a':[],'b':1,'b':2}}}",
      "{'id':'urn:B1','type':'" EX "Building','" EX "name':{'type':'JsonProperty','json':{'a':[],'b':1,'b':2}}}" },
    // ... and a core term's that the @context types @json
    { CorVerbPost, SUB, JSON, LINK, "{'type':'Subscription','contextSourceExtras':{'a':[],'Building':1}}", "{'type':'Subscription','contextSourceExtras':{'a':[],'Building':1}}" },
    // An empty type (§ 5.2.2.3)
    { CorVerbPost, E, JSON, LINK, "{" URI ",'type':''}",                                           "400 Invalid Entity Type" },
    { CorVerbPost, E, JSON, LINK, "{" URI ",'type':['Building','']}",                              "400 Invalid Entity Type" },
    { CorVerbPost, E, JSON, LINK, "{" URI ",'@type':''}",                                          "400 Invalid Entity Type" },
    { CorVerbPost, TEMP, JSON, LINK, "{" URI ",'type':''}",                                        "400 Invalid Entity Type" },
    { CorVerbPost, BATCH, JSON, LINK, "[{" URI ",'type':'Building'},{" URI ",'type':['']}]",       "400 Invalid Entity Type" },
    { CorVerbPost, "/ngsi-ld/v1/entityOperations/delete", JSON, LINK, "['urn:B1','urn:B2']",       "['urn:B1','urn:B2']" },
    { CorVerbPost, SUB, JSON, LINK, "{'type':'Subscription','entities':[7,{},{'type':''}]}",       "400 Invalid Subscription" },
    { CorVerbPost, SUB, JSON, LINK, "{'type':'Subscription','entities':[{'type':['Building','']}]}", "400 Invalid Subscription" },
    { CorVerbPost, "/ngsi-ld/v1/csourceSubscriptions", JSON, LINK, "{'type':'Subscription','entities':[{'type':''}]}", "400 Invalid Subscription" },
    { CorVerbPost, QUERY, JSON, LINK, "{'type':'Query','entities':[{'type':''}]}",                 "400 Invalid Query" },
    { CorVerbPost, QUERY, JSON, LINK, "{'type':'Query','entities':7}",                             "{'type':'" VOCAB "Query','entities':7}" },
    { CorVerbPost, REG, JSON, LINK, "{'type':'ContextSourceRegistration','information':[{'entities':[{'type':''}]}]}", "400 Invalid Registration" },
    { CorVerbPost, REG, JSON, LINK, "{'type':'ContextSourceRegistration','information':[{'entities':[{'type':['Building','Room']}]}]}",
      "{'type':'ContextSourceRegistration','information':[{'entities':[{'type':['" EX "Building','" EX "Room']}]}]}" },
    // One spelling
    { CorVerbPost, E, JSON, LINK, "{'@id':'urn:B1','@type':'Building'}",                           "{'id':'urn:B1','type':'" EX "Building'}" },
    { CorVerbPost, E, JSON, LINK, "{" URI ",'@id':'urn:B1','type':'Building'}",                    "400 Duplicate Id" },
  };

  init();
  CASES(v);
  testRequestEnd();
}



// The type of a Subscription and of a registration is a constant, whatever the @context makes of the word
COR_TEST(theRecordsType)
{
  static const Case v[] =
  {
    { CorVerbPost,  SUB, JSON, LINK, "{'id':'urn:S1'}",                                      "400 Missing Type" },
    { CorVerbPost,  SUB, JSON, LINK, "{'id':'urn:S1','type':'Building'}",                    "400 Invalid Type" },
    { CorVerbPost,  SUB, JSON, LINK, "{'id':'urn:S1','type':7}",                             "400 Invalid Type" },
    { CorVerbPost,  REG, JSON, LINK, "{'type':'Subscription'}",                              "400 Invalid Type" },
    { CorVerbPost,  SUB, JSON, LINK, "{'type':'Subscription','id':'urn:S1'}",                "{'type':'Subscription','id':'urn:S1'}" },
    { CorVerbPost,  SUB, JSON, LINK, "{'id':'urn:S1','type':'Subscription','isActive':true}", "{'id':'urn:S1','type':'Subscription','isActive':true}" },
    { CorVerbPost,  SUB, JSON, LINK, "{'id':'urn:S1','type':'Subscription'}",                "{'id':'urn:S1','type':'Subscription'}" },
    { CorVerbPost,  SUB, LD,   NULL, "{" CTX ",'type':'Subscription','id':'urn:S1'}",        "{'type':'Subscription','id':'urn:S1'}" },
    { CorVerbPost,  SUB, LD,   NULL, "{'id':'urn:S1'," CTX ",'type':'Subscription'}",        "{'id':'urn:S1','type':'Subscription'}" },
    { CorVerbPost,  SUB, LD,   NULL, "{'id':'urn:S1','type':'Subscription'," CTX "}",        "{'id':'urn:S1','type':'Subscription'}" },
    { CorVerbPost,  SUB, LD,   NULL, "{" CTX ",'type':'Subscription'}",                      "{'type':'Subscription'}" },
    { CorVerbPatch, SUB "/urn:S1", JSON, LINK, "{'type':'Subscription'}",                    "{'type':'Subscription'}" },
    { CorVerbPatch, SUB "/urn:S1", JSON, LINK, "{'isActive':false}",                         "{'isActive':false}" },
    { CorVerbPatch, SUB "/urn:S1", JSON, LINK, "{'type':'x'}",                               "400 Invalid Type" },
  };

  init();
  CASES(v);
  testRequestEnd();
}



// A type selection expression (§ 7.2.2) stays one: its names are expanded by who parses it
COR_TEST(typeExpressions)
{
  static const Case v[] =
  {
    { CorVerbPost, SUB, JSON, LINK, "{'type':'Subscription','entities':[7,{'type':'Building'},{'type':'(Building|Room)'},{'id':'urn:B1','type':'Building;Room','idPattern':'x'},{'id':'urn:B1','type':'*'},{'id':'urn:x'}]}",
      "{'type':'Subscription','entities':[7,{'type':'" EX "Building'},{'type':'(Building|Room)'},{'id':'urn:B1','type':'Building;Room','idPattern':'x'},{'id':'urn:B1','type':'*'},{'id':'urn:x'}]}" },
    { CorVerbPost, QUERY, JSON, LINK, "{'type':'Query','entities':[{'type':'Building|Room','id':'urn:B1'}]}",
      "{'type':'" VOCAB "Query','entities':[{'type':'Building|Room','id':'urn:B1'}]}" },
  };

  init();
  CASES(v);

  char body[4096] = "{'type':'Subscription','entities':[";
  for (int i = 0; i < 40; i++)
    sprintf(&body[strlen(body)], "%s{'type':'Building|Room%d'}", (i == 0) ? "" : ",", i);
  strcat(body, "]}");
  COR_CHECK_STR(in(CorVerbPost, SUB, JSON, LINK, body), body);
  testRequestEnd();
}



// Each Entity of a batch stands alone: what is wrong with its @context is its own error (TS 104-176 § 7.7.3.1)
COR_TEST(batches)
{
  init();
  COR_CHECK_STR(in(CorVerbPost, BATCH, LD, NULL, "[{" CTX "," URI ",'type':'Building'},{'id':'urn:B2','type':'Room'},{" CTX ",'id':'urn:B3','type':'Room'},{'x':1}]"),
                "[{'id':'urn:B1','type':'" EX "Building'},{'id':'urn:B3','type':'" EX "Room'}]");
  COR_CHECK_STR(V(J(early), "0|entityId"), "urn:B2");
  COR_CHECK_STR(V(J(early), "0|error|title"), "Missing @context");
  COR_CHECK_STR(V(J(early), "1|entityId"), "");
  COR_CHECK_STR(in(CorVerbPost, BATCH, LD, NULL, "[{'@id':'urn:B2','type':'Room'}]"), "[]");
  COR_CHECK_STR(V(J(early), "0|entityId"), "urn:B2");

  COR_CHECK_STR(in(CorVerbPost, BATCH, JSON, LINK, "[{" CTX "," URI ",'type':'Building'},{'id':'urn:B2','type':'Room'}]"), "[{'id':'urn:B2','type':'" EX "Room'}]");
  COR_CHECK_STR(V(J(early), "0|error|title"), "Unexpected @context");

  COR_CHECK_STR(in(CorVerbPost, BATCH, LD, NULL, "[{'@context':'http://none.test/a'," URI ",'type':'Building'},{'@context':['" TEST_CONTEXT "','http://none.test/b'],'id':'urn:B2','type':'Room'},"
                   "{'@context':['" TEST_CONTEXT "',{'x':'http://x.test/x'}],'id':'urn:B3','type':'x'},7]"), "[{'id':'urn:B3','type':'http://x.test/x'},7]");
  COR_CHECK(strstr(early, "[{'entityId':'urn:B1','error':{'type':'" LD_ERROR_LD_CONTEXT_NOT_AVAILABLE "'") == early);
  COR_CHECK(strstr(early, "'entityId':'urn:B2'") != NULL);
  COR_CHECK(strstr(early, "http://none.test/b") != NULL);
  testRequestEnd();
}



// An @context that refers to itself: named as such, not as one that cannot be had
static char* cyclic(const char* url)
{
  return (strcmp(url, "http://context.test/cyclic.jsonld") == 0) ? strdup("{\"@context\":[\"http://context.test/cyclic.jsonld\"]}") : NULL;
}

static void contextError(int status, const char* title, const char* detail)
{
  ldError(status, LD_ERROR_BAD_REQUEST_DATA, title, "%s", detail);
  corNgsild.contextError = true;
}

COR_TEST(aCyclicContext)
{
  testDownloadMore  = cyclic;
  testContextErrorF = contextError;
  init();
  const char* one = corAllocStrdup(&corRest.kalloc, in(CorVerbPost, E, LD, NULL, "{'@context':'http://context.test/cyclic.jsonld'," URI ",'type':'Building'}"));
  COR_CHECK(strstr(one, "Not Available") == NULL);
  COR_CHECK_STR(in(CorVerbPost, E, JSON, "<http://context.test/cyclic.jsonld>; rel=\"http://www.w3.org/ns/json-ld#context\"", "{" URI ",'type':'Building'}"), one);
  COR_CHECK_STR(in(CorVerbPost, BATCH, JSON, "<http://context.test/cyclic.jsonld>; rel=\"http://www.w3.org/ns/json-ld#context\"", "[{" URI ",'type':'Building'}]"), one);
  testRequestEnd();
}



// The input to the form the service routines take
COR_TEST(theFormOfTheBody)
{
  static const Case v[] =
  {
    { CorVerbPost,  E, JSON, LINK, "{" URI ",'type':'Building','scope':'a','createdAt':'x','temperature':20,'name':{'value':['a'],'modifiedAt':'x'}}",
      "{'id':'urn:B1','type':'" EX "Building','scope':'/a','" EX "temperature':{'type':'Property','value':20},'" EX "name':{'type':'Property','value':'a'}}" },
    // An attribute alone: a member scope is a sub-attribute of it
    { CorVerbPatch, E1 "/attrs/temperature", JSON, LINK, "{'value':20,'scope':'a','createdAt':'x'}",   "{'value':20,'scope':'a'}" },
    // A temporal body keeps its arrays
    { CorVerbPost,  TEMP, JSON, LINK, "{" URI ",'type':'Building','temperature':[{'type':'Property','value':['a'],'observedAt':'2026-01-01T00:00:00Z'}]}",
      "{'id':'urn:B1','type':'" EX "Building','" EX "temperature':[{'type':'Property','value':['a'],'observedAt':'2026-01-01T00:00:00Z'}]}" },
    { CorVerbPost,  E, JSON, LINK, "{" URI ",'type':'Building','temperature':{'type':'Nonsense','value':1}}", "400 Invalid Attribute Type" },
    // A merge: declared simplified, its values wait for the type of the attribute they go to
    { CorVerbPatch, E1,                          JSON, LINK, "{'temperature':20}",   "{'" EX "temperature':{'type':'Property','value':20}}" },
    { CorVerbPatch, E1 "?format=simplified",     JSON, LINK, "{'temperature':[20]}", "{'" EX "temperature':[20]}" },
    { CorVerbPatch, E1 "?format=keyValues",      JSON, LINK, "{'temperature':20}",   "{'" EX "temperature':20}" },
    { CorVerbPatch, E1 "?options=sysAttrs,keyValues",  JSON, LINK, "{'temperature':20}",   "{'" EX "temperature':20}" },
    { CorVerbPatch, E1 "?options&x",             JSON, LINK, "{'temperature':20}",   "{'" EX "temperature':{'type':'Property','value':20}}" },
    { CorVerbPatch, E1 "?options=simplified",    JSON, LINK, "{'temperature':20}",   "{'" EX "temperature':20}" },
    { CorVerbPatch, E1 "?options=keyValuesX",    JSON, LINK, "{'temperature':20}",   "{'" EX "temperature':{'type':'Property','value':20}}" },
    { CorVerbPatch, E1 "?options=keyValues&format=normalized", JSON, LINK, "{'temperature':20}", "{'" EX "temperature':{'type':'Property','value':20}}" },
  };

  init();
  CASES(v);
  testRequestEnd();
}



// ---- The answer ----

#define ENTITY "{'id':'urn:B1','type':'" EX "Building','createdAt':1700000000000000000,'" EX "temperature':{'@none':{'type':'Property','value':20,'createdAt':1700000000000000000},'urn:d':{'type':'Property','value':21}},'" EX "name':{'@none':{'type':'LanguageProperty','languageMap':{'en':'Hall','fr':'Salle'}}}}"

static char* dsV[] = { (char*) "urn:d", NULL };

static void setDataset(void)    { corNgsild.datasetIdV = dsV; }
static void setSysAttrs(void)   { corNgsild.sysAttrs   = true; }
static void setLang(void)       { corNgsild.lang       = (char*) "fr"; }
static void setSimplified(void) { corNgsild.format     = LdFormatSimplified; corNgsild.lang = (char*) "en"; }
static void setConcise(void)    { corNgsild.format     = LdFormatConcise; }
static void setRaw(void)        { corNgsild.rawResponse = true; }
static void setMap(void)        { corNgsild.entityMapCreate = true; }
static void setProbe(void)      { corNgsild.probePendingV[0].regId = strdup("urn:R1"); corNgsild.probePendingN = 1; }   // freed with the request
static void setLoop(void)       { corNgsild.loopBlocked508 = true; corRest.out.problemType = LD_ERROR_RESOURCE_NOT_FOUND; corRest.out.problemTitle = "x"; }

static const char* out(CorRestVerb verb, const char* path, const char* link, const char* accept, int status, void (*set)(void), const char* json)
{
  answer       = json;
  answerStatus = status;
  prepare      = set;
  static int rc;
  rc = request(verb, path, NULL, link, accept, NULL);
  (void) rc;
  if (respBody == NULL)
    return "";
  for (char* p = respBody; *p != 0; p++)
    *p = (*p == '"') ? '\'' : *p;
  return respBody;
}

COR_TEST(theAnswer)
{
  init();

  // In the @context of the request
  COR_CHECK_STR(out(CorVerbGet, E1, LINK, NULL, 200, NULL, ENTITY),
                "{'id':'urn:B1','type':'Building','temperature':[{'type':'Property','value':20},{'type':'Property','value':21,'datasetId':'urn:d'}],'name':{'type':'LanguageProperty','languageMap':{'en':'Hall','fr':'Salle'}}}");
  COR_CHECK(strstr(respHeader("Link"), "<" TEST_CONTEXT ">") == respHeader("Link"));
  COR_CHECK_STR(out(CorVerbGet, E1, LINK, LD, 200, setSimplified, ENTITY), "{'id':'urn:B1','type':'Building','temperature':{'dataset':{'@none':20,'urn:d':21}},'name':'Hall','@context':'" TEST_CONTEXT "'}");
  COR_CHECK(respHeader("Link") == NULL);
  COR_CHECK_STR(out(CorVerbGet, E, LINK, LD, 200, setSimplified, "[" ENTITY ",7]"),
                "[{'id':'urn:B1','type':'Building','temperature':{'dataset':{'@none':20,'urn:d':21}},'name':'Hall','@context':'" TEST_CONTEXT "'},7]");
  COR_CHECK_STR(out(CorVerbGet, E1, LINK, NULL, 200, setDataset, ENTITY), "{'id':'urn:B1','type':'Building','temperature':{'type':'Property','value':21,'datasetId':'urn:d'}}");
  COR_CHECK_STR(out(CorVerbGet, E, LINK, NULL, 200, setDataset, "[" ENTITY "]"), "[{'id':'urn:B1','type':'Building','temperature':{'type':'Property','value':21,'datasetId':'urn:d'}}]");
  COR_CHECK(strstr(out(CorVerbGet, E1, LINK, NULL, 200, setSysAttrs, ENTITY), "'createdAt':'2023-11-14T22:13:20Z'") != NULL);
  COR_CHECK(strstr(out(CorVerbGet, E1, LINK, NULL, 200, setLang, ENTITY), "'value':'Salle','lang':'fr'") != NULL);
  COR_CHECK(strstr(out(CorVerbGet, E, LINK, NULL, 200, setLang, "[" ENTITY "]"), "'value':'Salle','lang':'fr'") != NULL);
  COR_CHECK_STR(out(CorVerbGet, E1, LINK, NULL, 200, setConcise, "{'id':'urn:B1','type':'" EX "Building','" EX "temperature':{'@none':{'type':'Property','value':20}}}"), "{'id':'urn:B1','type':'Building','temperature':20}");
  COR_CHECK_STR(out(CorVerbGet, E1, LINK, NULL, 200, setRaw, "{'type':'" EX "Building','createdAt':7}"), "{'type':'Building','createdAt':7}");

  // GeoJSON: the @context in the body, unless Prefer says json (TS 104-176 § 6.3)
  const char* geo = out(CorVerbGet, E1, LINK, "application/geo+json", 200, NULL, ENTITY);
  COR_CHECK(strstr(geo, "'type':'Feature'") != NULL);
  COR_CHECK(strstr(geo, "'@context':'" TEST_CONTEXT "'") != NULL);
  COR_CHECK(respHeader("Link") == NULL);
  extra.key = (char*) "Prefer"; extra.value = (char*) "body=json";
  geo = out(CorVerbGet, E1, LINK, "application/geo+json", 200, NULL, ENTITY);
  COR_CHECK(strstr(geo, "@context") == NULL);
  COR_CHECK(respHeader("Link") != NULL);
  extra.value = (char*) "body=ld+json";
  COR_CHECK(strstr(out(CorVerbGet, E1, LINK, "application/geo+json", 200, NULL, ENTITY), "'@context'") != NULL);
  extra.value = (char*) "return=minimal";
  COR_CHECK(strstr(out(CorVerbGet, E1, LINK, "application/geo+json", 200, NULL, ENTITY), "'@context'") != NULL);
  extra.key = NULL;

  // No @context named: the broker's default one, or core
  out(CorVerbGet, E1, NULL, NULL, 200, NULL, ENTITY);
  COR_CHECK(strstr(respHeader("Link"), "ngsi-ld-core-context") != NULL);
  ldDefaultContextUrl = (char*) TEST_CONTEXT;
  COR_CHECK(strstr(out(CorVerbGet, E1, NULL, NULL, 200, NULL, ENTITY), "'type':'Building'") != NULL);
  COR_CHECK(strstr(respHeader("Link"), TEST_CONTEXT) != NULL);
  ldDefaultContextUrl = NULL;

  // Nobody has looked at the @context of the request before the answer
  noContext = true;
  COR_CHECK(strstr(out(CorVerbGet, E1, "<http://o.test/>; rel=\"next\", " LINK, NULL, 200, NULL, ENTITY), "'type':'Building'") != NULL);
  COR_CHECK(strstr(respHeader("Link"), TEST_CONTEXT) != NULL);
  COR_CHECK(strstr(out(CorVerbGet, E1, NULL, NULL, 200, NULL, ENTITY), "'type':'" EX "Building'") != NULL);
  COR_CHECK(strstr(out(CorVerbGet, E1, "x>; rel=\"http://www.w3.org/ns/json-ld#context\"", NULL, 200, NULL, ENTITY), "'type':'" EX "Building'") != NULL);
  ldDefaultContextUrl = (char*) TEST_CONTEXT;
  COR_CHECK(strstr(out(CorVerbGet, E1, NULL, NULL, 200, NULL, ENTITY), "'type':'Building'") != NULL);
  ldDefaultContextUrl = NULL;
  noContext = false;

  // No @context goes with a 201's ids - it does with the entities of a query that made an EntityMap
  out(CorVerbGet, E, LINK, NULL, 201, NULL, "['urn:B1']");
  COR_CHECK(respHeader("Link") == NULL);
  out(CorVerbGet, E, LINK, NULL, 201, setMap, "[" ENTITY "]");
  COR_CHECK(respHeader("Link") != NULL);
  COR_CHECK_STR(out(CorVerbGet, "/v2/entities", LINK, "text/plain", 200, setRaw, "{'type':'" EX "Building'}"), "{'type':'Building'}");
  COR_CHECK(respHeader("Link") == NULL);
  COR_CHECK_STR(out(CorVerbDelete, E1, LINK, NULL, 204, setProbe, NULL), "");
  COR_CHECK(respHeader("Link") == NULL);
  testRequestEnd();
}



// An inline @context has no URL: the answer names one the broker serves
COR_TEST(anInlineContext)
{
  init();
  answer = "{'type':'http://x.test/x'}";
  prepare = setRaw;
  request(CorVerbPost, QUERY, LD, NULL, NULL, "{'@context':{'x':'http://x.test/x'},'type':'Query'}");
  COR_CHECK((respBody != NULL) && (strcmp(respBody, "{\"type\":\"x\"}") == 0));
  request(CorVerbPost, QUERY, LD, NULL, NULL, "{'@context':['" TEST_CONTEXT "'],'type':'Query'}");
  COR_CHECK((respHeader("Link") != NULL) && (strstr(respHeader("Link"), TEST_CONTEXT) != NULL));
  testRequestEnd();
}



#define ERR(s) "{'entityId':'urn:B1','error':{'type':'t" #s "','title':'T" #s "','detail':'D','status':" #s "}}"

COR_TEST(errorsInTheAnswer)
{
  static const struct { int status; const char* json; int want; } v[] =
  {
    { 207, "{'success':[],'errors':[" ERR(409) "]}",               409 },
    { 207, "{'success':[],'errors':[" ERR(404) "," ERR(404) "]}",  404 },
    { 207, "{'success':[],'errors':[" ERR(409) "," ERR(409) "]}",  207 },
    { 207, "{'success':[],'errors':[" ERR(409) "," ERR(404) "]}",  207 },
    { 207, "{'success':[],'errors':[{'error':{}}," ERR(404) "]}",  207 },
    { 207, "{'success':[],'errors':[{}]}",                         207 },
    { 207, "{'success':[],'errors':[{'error':{'status':404}}]}",   207 },      // no type: nothing to make a ProblemDetails of
    { 207, "{'success':['urn:B2'],'errors':[" ERR(404) "]}",       207 },
    { 207, "{'errors':[" ERR(404) "]}",                            207 },
    { 404, "{'type':'" EX "Building'}",                            404 },
  };

  init();
  for (int i = 0; i < (int) (sizeof(v) / sizeof(v[0])); i++)
  {
    answer = v[i].json; answerStatus = v[i].status; prepare = NULL;
    int status = request(CorVerbDelete, E1, NULL, LINK, LD, NULL);
    if (status != v[i].want) printf("  %d: %s\n", i, v[i].json);
    COR_CHECK_INT(status, v[i].want);
    COR_CHECK(respHeader("Link") == NULL);
    if (status == 207)
      COR_CHECK((respBody != NULL) && (strstr(respBody, "errors") != NULL));
  }
  COR_CHECK((respBody != NULL) && (strstr(respBody, EX "Building") != NULL));       // names in full (§ 6.2.3)

  // Never of a batch
  answer = v[0].json; answerStatus = 207;
  COR_CHECK_INT(request(CorVerbPost, "/ngsi-ld/v1/entityOperations/delete", JSON, LINK, NULL, "['urn:B1']"), 207);

  // Not found because of a loop (§ 6.4.11)
  answer = NULL; answerStatus = 404; prepare = setLoop;
  COR_CHECK_INT(request(CorVerbDelete, E1, NULL, LINK, NULL, NULL), 508);
  testRequestEnd();
}



COR_TEST(acceptAndHead)
{
  init();
  answer = ENTITY; answerStatus = 200; prepare = NULL;
  COR_CHECK_INT(request(CorVerbGet,    E1, NULL, NULL, "text/plain", NULL), 406);
  COR_CHECK(strstr(respBody, "geo+json") != NULL);
  COR_CHECK_INT(request(CorVerbDelete, E1, NULL, NULL, "application/geo+json", NULL), 406);
  COR_CHECK(strstr(respBody, "geo+json") == NULL);
  COR_CHECK(routineRan == false);
  COR_CHECK_INT(request(CorVerbHead, E, NULL, NULL, NULL, NULL), 204);
  answerStatus = 201;
  COR_CHECK_INT(request(CorVerbHead, E, NULL, NULL, NULL, NULL), 201);
  answerStatus = 200;
  COR_CHECK_INT(request(CorVerbHead, "/version", NULL, NULL, NULL, NULL), 200);
  testRequestEnd();
}



// The two simplified temporal forms (§ 5.3.2.6, § 5.3.2.7) read timestamps that the answer then does not show
#define TEMPORAL "{'id':'urn:B1','type':'" EX "Building','" EX "temperature':[{'type':'Property','value':20,'modifiedAt':'2026-01-01T00:00:00Z'},{'type':'Property','value':22,'modifiedAt':'2026-01-01T01:00:00Z'}]}"

static const char* aggrV[] = { "avg", NULL };

static void setValues(void) { corNgsild.format = LdFormatTemporalValues; corNgsild.timeproperty = (char*) "modifiedAt"; }
static void setAggr(void)   { corNgsild.format = LdFormatAggregatedValues; corNgsild.timeproperty = (char*) "modifiedAt"; corNgsild.aggrMethodsV = (__typeof__(corNgsild.aggrMethodsV)) aggrV; }
static void setAggrP(void)  { setAggr(); corNgsild.aggrPeriodDuration = (char*) "PT1H"; }
static void setEmpty(void)  { corNgsild.temporalEmptyAttrsP = J("{'" EX "name':'Property'}"); }

COR_TEST(temporalAnswers)
{
  init();
  const char* a = out(CorVerbGet, E1, LINK, NULL, 200, setValues, TEMPORAL);
  COR_CHECK_STR(a, "{'id':'urn:B1','type':'Building','temperature':{'type':'Property','values':[[20,'2026-01-01T00:00:00Z'],[22,'2026-01-01T01:00:00Z']]}}");
  a = out(CorVerbGet, E1, LINK, NULL, 200, setAggr, TEMPORAL);
  COR_CHECK(strstr(a, "'avg':[[21,") != NULL);
  a = out(CorVerbGet, E1, LINK, NULL, 200, setAggrP, TEMPORAL);
  COR_CHECK(strstr(a, "'avg':[[20,") != NULL);
  a = out(CorVerbGet, E1, LINK, NULL, 200, setEmpty, TEMPORAL);
  COR_CHECK(strstr(a, "'name':[]") != NULL);
  testRequestEnd();
}



// An object of many members: a duplicate is found wherever it is, and in a time that a request may take
COR_TEST(manyMembers)
{
  init();

  int   n    = 100000;
  char* body = (char*) corAlloc(&corRest.kalloc, n * 12 + 100);

  for (int dup = -1; dup < 200; dup += (dup < 0) ? 1 : 13)          // the last member has the name of member 'dup'
  {
    int   last = (dup < 0) ? n : 200;
    char* p    = body + sprintf(body, "{'x':1");

    for (int i = 0; i < last; i++)
      p += sprintf(p, ",'a%d':1", i);
    if (dup >= 0)
      p += sprintf(p, ",'a%d':1", dup);
    strcpy(p, "}");

    COR_CHECK_INT(ldRawInputCheck(J(body), true), dup < 0);
    COR_CHECK_STR(corRest.out.problemTitle, (dup < 0) ? NULL : "Duplicate Member");
  }
  testRequestEnd();
}



#if defined(__linux__)    // mocks
static void* noMalloc(size_t size) { (void) size; return NULL; }

// No memory to sort them: found all the same
COR_TEST(manyMembersNoMemory)
{
  init();

  char  body[4096];
  char* p = body + sprintf(body, "{'x':1");

  for (int i = 0; i < 100; i++)
    p += sprintf(p, ",'a%d':1", i);
  strcpy(p, ",'a90':1}");

  CorNode* treeP = J(body);
  mallocMock = noMalloc;
  bool ok = ldRawInputCheck(treeP, true);
  mallocMock = NULL;
  COR_CHECK(ok == false);
  COR_CHECK_STR(corRest.out.problemTitle, "Duplicate Member");
  testRequestEnd();
}
#endif  // mocks
