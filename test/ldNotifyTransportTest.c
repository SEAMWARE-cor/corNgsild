//
// FILE            ldNotifyTransportTest.c
//
// AUTHOR          Ken Zangelin
//
// Copyright 2026 Seamware
// SPDX-License-Identifier: Apache-2.0
//
// ldNotifyTransport.c
//
#include "corNgsild/ldNotifyTransport.h"                 // ldNotifyTransportSend

#include "testNgsild.C.h"                                // testInit, J



static char seenUri[64];
static char seenPayload[1024];
static char seenInfo[256];

static void keep(char* buf, int size, const char* s) { snprintf(buf, size, "%s", (s != NULL) ? s : "NULL"); }

static bool hasMqtt(const char* uri) { return strncmp(uri, "mqtt:", 5) == 0; }
static bool hasKafka(const char* uri) { return strncmp(uri, "kafka:", 6) == 0; }

static bool mqttSend(const char* uri, const char* payload, const char* infoJson)
{
  keep(seenUri, sizeof(seenUri), uri);
  keep(seenPayload, sizeof(seenPayload), payload);
  keep(seenInfo, sizeof(seenInfo), infoJson);
  return strcmp(uri, "mqtt://down") != 0;
}

static char seenKey[64];
static char seenHeaders[512];

static bool kafkaSend(const LdNotifyMessage* messageP)
{
  keep(seenUri, sizeof(seenUri), messageP->uri);
  keep(seenPayload, sizeof(seenPayload), messageP->body);
  keep(seenInfo, sizeof(seenInfo), messageP->notifierInfoJson);
  keep(seenKey, sizeof(seenKey), messageP->key);
  keep(seenHeaders, sizeof(seenHeaders), messageP->headersJson);
  return true;
}

#define INFO "[{'key':'X-A','value':'1'},7,{'key':'X-B'},{'key':7,'value':'2'}]"



COR_TEST(whichUris)
{
  COR_CHECK(ldNotifyIsHttp("http://a")    == true);
  COR_CHECK(ldNotifyIsHttp("https://a")   == true);
  COR_CHECK(ldNotifyIsHttp("mqtt://a")    == false);
  COR_CHECK(ldNotifyIsHttp("http:/a")     == false);
  COR_CHECK(ldNotifyIsHttp(NULL)          == false);
  COR_CHECK(ldNotifyTransportHas("mqtt://a") == false);
  ldNotifyTransportSet(hasMqtt, mqttSend);
  COR_CHECK(ldNotifyTransportHas("mqtt://a") == true);
  COR_CHECK(ldNotifyTransportHas("ftp://a")  == false);
  COR_CHECK(ldNotifyTransportHas(NULL)       == false);
}



// TS 104-243 § 5.2: the metadata and the body, in one JSON object
COR_TEST(inAnEnvelope)
{
  char bodyV[3][32] = { "{\"id\":\"urn:N1\"}", "{}", "{\"id\"" };             // parsed in place

  testInit();
  COR_CHECK(ldNotifyTransportSend("mqtt://u:p@a", "{}", NULL, NULL, NULL, NULL) == false);     // no transport
  COR_CHECK(ldNotifyTransportSendBare("mqtt://u:p@a", "{}", NULL, NULL, NULL)   == false);

  ldNotifyTransportSet(hasMqtt, mqttSend);
  COR_CHECK(ldNotifyTransportSend("mqtt://a/t", bodyV[0], "application/json", "<http://c>", J(INFO), J("[{'key':'MQTT-QoS','value':'1'}]")) == true);
  COR_CHECK_STR(seenUri, "mqtt://a/t");
  COR_CHECK_STR(S(J(seenPayload)), "{'metadata':{'Content-Type':'application/json','Link':'<http://c>','X-A':'1'},'body':{'id':'urn:N1'}}");
  COR_CHECK_STR(seenInfo, "[{\"key\":\"MQTT-QoS\",\"value\":\"1\"}]");

  COR_CHECK(ldNotifyTransportSend("mqtt://down", bodyV[1], NULL, NULL, J("{}"), J("{}")) == false);
  COR_CHECK_STR(S(J(seenPayload)), "{'metadata':{},'body':{}}");
  COR_CHECK_STR(seenInfo, "NULL");
  COR_CHECK(ldNotifyTransportSend("mqtt://a", bodyV[2], NULL, NULL, NULL, NULL) == false);     // no JSON

  COR_CHECK(ldNotifyTransportSendBare("mqtt://a", "text", NULL, NULL, NULL) == true);
  COR_CHECK_STR(seenPayload, "text");
  testRequestEnd();
}



COR_TEST(asAMessage)
{
  testInit();
  ldNotifyMessageSet(hasKafka, kafkaSend);

  const char* oneV = "{\"data\":[{\"id\":\"urn:E1\"}]}";
  corNgsild.tenantName = "t1";
  COR_CHECK(ldNotifyTransportSend("kafka://a/t", oneV, "application/json", "<http://c>", J(INFO), NULL) == true);
  COR_CHECK_STR(seenPayload, oneV);
  COR_CHECK_STR(seenKey, "urn:E1");
  COR_CHECK_STR(S(J(seenHeaders)), "{'Content-Type':'application/json','Link':'<http://c>','X-A':'1','NGSILD-Tenant':'t1'}");
  COR_CHECK_STR(seenInfo, "NULL");

  // The @context in the body: no Link; the key the subscription names
  corNgsild.tenantName = NULL;
  COR_CHECK(ldNotifyTransportSend("kafka://a/t", oneV, "application/ld+json", "<http://c>", NULL, J("[{'key':'x','value':'y'},{'key':'kafka-key','value':'k'}]")) == true);
  COR_CHECK_STR(seenKey, "k");
  COR_CHECK_STR(S(J(seenHeaders)), "{'Content-Type':'application/ld+json'}");

  // No one entity: no key
  const char* noneV[] = { "{\"data\":[{\"id\":\"urn:E1\"},{\"id\":\"urn:E2\"}]}", "{\"data\":[]}", "{\"data\":7}", "{\"data\":[7]}", "{\"data\":[{\"id\":7}]}", "[]", "{" };
  for (int i = 0; i < (int) (sizeof(noneV) / sizeof(noneV[0])); i++)
  {
    COR_CHECK(ldNotifyTransportSend("kafka://a/t", noneV[i], NULL, NULL, NULL, NULL) == true);
    COR_CHECK_STR(seenKey, "NULL");
    COR_CHECK_STR(seenPayload, noneV[i]);
  }

  COR_CHECK(ldNotifyTransportSendBare("kafka://a/t", "text", NULL, J("{'h':'v'}"), "key") == true);
  COR_CHECK_STR(seenKey, "key");
  COR_CHECK_STR(seenHeaders, "{\"h\":\"v\"}");
  COR_CHECK(ldNotifyTransportSendBare("kafka://a/t", oneV, J("[{'key':'Kafka-Key','value':'k'}]"), NULL, NULL) == true);
  COR_CHECK_STR(seenKey, "k");
  COR_CHECK_STR(seenHeaders, "NULL");
  COR_CHECK(ldNotifyTransportSendBare("kafka://a/t", oneV, NULL, NULL, NULL) == true);
  COR_CHECK_STR(seenKey, "NULL");
  testRequestEnd();
}
