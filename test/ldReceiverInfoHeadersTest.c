//
// FILE            ldReceiverInfoHeadersTest.c
//
// AUTHOR          Ken Zangelin
//
// Copyright 2026 Seamware
// SPDX-License-Identifier: Apache-2.0
//
// The headers of a notification: receiverInfo's (TS 104-176 § 6.4), the tenant and the snapshot
//
#include "testNgsild.A.h"               // test*

#include "corRest/corRestClient.h"      // CorRestClientRequest

#include "corNgsild/ldHeaderIsTransport.h"   // ldHeaderIsTransport
#include "corNgsild/ldReceiverInfoHeaders.h" // Own interface
#include "corNgsild/ldTenantHeader.h"   // ldTenantHeaderAdd, ldSnapshotHeaderAdd



static CorRestClientRequest req;


static void requestStart(void)
{
  testRequest("/");
  corRestClientRequestInit(&req, CorVerbPost, "http://a.b/notify", &corRest.kalloc);
}


static const char* header(const char* key)
{
  for (int ix = 0; ix < req.headerCount; ix++)
  {
    if (strcmp(req.headerV[ix].key, key) == 0)
      return req.headerV[ix].value;
  }

  return NULL;
}


COR_TEST(transport)
{
  static const char* transportV[] = { "Content-Length", "host", "CONNECTION", "Keep-Alive", "Proxy-Connection", "transfer-encoding", "TE", "Trailer", "Upgrade" };

  for (unsigned int ix = 0; ix < sizeof(transportV) / sizeof(transportV[0]); ix++)
    COR_CHECK(ldHeaderIsTransport(transportV[ix]));
  COR_CHECK(ldHeaderIsTransport("Authorization")   == false);
  COR_CHECK(ldHeaderIsTransport("Content-Length2") == false);
  COR_CHECK(ldHeaderIsTransport("")                == false);
}


COR_TEST(receiverInfo)
{
  requestStart();
  ldReceiverInfoHeadersAdd(&req, testTree("[{'key':'Authorization','value':'Bearer x'},{'key':'X-Building','value':'B1'},"
                                           "{'key':'host','value':'evil'},{'key':'Content-Type','value':'text/plain'},{'key':'prefer','value':'x'},"
                                           "{'key':'NGSILD-Tenant','value':'t'},{'key':'NGSILD-Snapshot','value':'s'},"
                                           "{'key':'Link','value':'<http://a.b/c>; rel=\\'http://www.w3.org/ns/json-ld#context\\''},"
                                           "{'key':'link','value':'<http://a.b/d>; rel=\\'next\\''},"
                                           "{'key':'noValue'},{'value':'noKey'},{'key':1,'value':'x'},{'key':'n','value':2},'x']"), false);
  COR_CHECK_INT(req.headerCount, 3);
  COR_CHECK_STR(header("Authorization"), "Bearer x");
  COR_CHECK_STR(header("X-Building"), "B1");
  COR_CHECK(header("link") != NULL);
}


COR_TEST(fromTheRequest)
{
  requestStart();
  corRest.in.httpHeaderV[0].key   = "authorization";
  corRest.in.httpHeaderV[0].value = "Bearer y";
  corRest.in.httpHeaderCount      = 1;

  CorNode* infoP = testTree("[{'key':'Authorization','value':'urn:ngsi-ld:request'},{'key':'X-Trace','value':'urn:ngsi-ld:request'},{'key':'X-B','value':'b'}]");

  ldReceiverInfoHeadersAdd(&req, infoP, true);                                   // the request's own, if it has it
  COR_CHECK_INT(req.headerCount, 2);
  COR_CHECK_STR(header("Authorization"), "Bearer y");
  COR_CHECK_STR(header("X-B"), "b");

  corRestClientRequestInit(&req, CorVerbPost, "http://a.b/notify", &corRest.kalloc);
  ldReceiverInfoHeadersAdd(&req, infoP, false);                                  // no request (a timer's notification): left out
  COR_CHECK_INT(req.headerCount, 1);
  COR_CHECK_STR(header("X-B"), "b");
}


COR_TEST(noReceiverInfo)
{
  requestStart();
  ldReceiverInfoHeadersAdd(&req, NULL, true);
  ldReceiverInfoHeadersAdd(&req, testTree("{'key':'a','value':'b'}"), true);
  COR_CHECK_INT(req.headerCount, 0);
}


COR_TEST(tenantAndSnapshot)
{
  requestStart();
  ldTenantHeaderAdd(&req, NULL);
  ldTenantHeaderAdd(&req, "");
  ldSnapshotHeaderAdd(&req, NULL);
  ldSnapshotHeaderAdd(&req, "");
  COR_CHECK_INT(req.headerCount, 0);

  ldTenantHeaderAdd(&req, "company_a");
  ldSnapshotHeaderAdd(&req, "urn:ngsi-ld:Snapshot:1");
  COR_CHECK_INT(req.headerCount, 2);
  COR_CHECK_STR(header("NGSILD-Tenant"), "company_a");
  COR_CHECK_STR(header("NGSILD-Snapshot"), "urn:ngsi-ld:Snapshot:1");
}
