//
// FILE            ldTemporalValueTest.c
//
// AUTHOR          Ken Zangelin
//
// Copyright 2026 Seamware
// SPDX-License-Identifier: Apache-2.0
// Times: ldTemporalValue.c, ldSysTimestamp.c
#include "testNgsild.B.h"               // bInit, bTree, bText

#include "corNgsild/ldSysTimestamp.h"   // ldSysTimestamp*
#include "corNgsild/ldTemporalValue.h"  // ldTemporal*

extern bool ldTimestampHighPrecision;



COR_TEST(forms)
{
  bInit();
  COR_CHECK_INT(ldTemporalForm(bTree("{'dateTimeValue':1}")->value.head), LdTemporalDateTime);
  COR_CHECK_INT(ldTemporalForm(bTree("{'dateValue':1}")->value.head),     LdTemporalDate);
  COR_CHECK_INT(ldTemporalForm(bTree("{'timeValue':1}")->value.head),     LdTemporalTime);
  COR_CHECK_INT(ldTemporalForm(bTree("{'value':1}")->value.head),         LdTemporalNone);

  for (int form = LdTemporalDateTime; form <= LdTemporalTime; form++)     // what a store keeps gives the form back
  {
    char        text[64];
    char        previous[64];
    const char* keyP  = ldTemporalKeyName((LdTemporalForm) form);
    const char* nameP = ldTemporalFormName((LdTemporalForm) form);

    snprintf(text, sizeof(text), "{'%s':1}", keyP);
    COR_CHECK_INT(ldTemporalForm(bTree(text)->value.head), form);
    COR_CHECK_INT(ldTemporalFormFromStore((nameP == NULL) ? NULL : corTreeString(&corRest.kalloc, "@form", nameP)), form);
    snprintf(previous, sizeof(previous), "previous%c%s", keyP[0] - 'a' + 'A', &keyP[1]);
    COR_CHECK_STR(ldTemporalPreviousKeyName((LdTemporalForm) form), previous);
  }
  COR_CHECK_INT(ldTemporalFormFromStore(bTree("7")),       LdTemporalDateTime);
  COR_CHECK_INT(ldTemporalFormFromStore(bTree("'Other'")), LdTemporalDateTime);
}

static long long parsed(LdTemporalForm form, const char* text)            // -1: refused
{
  int64_t ns = -7;
  if (ldTemporalValueParse(form, text, &ns))
    return ns;
  COR_CHECK_INT(ns, -7);
  return -1;
}

#define S    1000000000LL
#define DAY  (86400LL * S)

COR_TEST(dateTimes)
{
  COR_CHECK_INT(parsed(LdTemporalDateTime, "2023-11-14T22:13:20Z"),        1700000000LL * S);
  COR_CHECK_INT(parsed(LdTemporalDateTime, "2023-11-14T22:13:20.5Z"),      1700000000LL * S + S / 2);
  COR_CHECK_INT(parsed(LdTemporalDateTime, "2023-11-15T00:13:20+02:00"),   1700000000LL * S);
  COR_CHECK_INT(parsed(LdTemporalDateTime, "2023-11-14"),                  -1);
  COR_CHECK_INT(parsed(LdTemporalDateTime, "x"),                           -1);
  COR_CHECK_INT(parsed(LdTemporalDateTime, NULL),                          -1);
  COR_CHECK_INT(parsed(LdTemporalNone, "2023-11-14T22:13:20Z"),            -1);
}

COR_TEST(dates)
{
  COR_CHECK_INT(parsed(LdTemporalDate, "1970-01-02"),   DAY);
  COR_CHECK_INT(parsed(LdTemporalDate, "1969-12-31"),   -DAY);
  COR_CHECK_INT(parsed(LdTemporalDate, "2023-11-14"),   1699920000LL * S);
  COR_CHECK_INT(parsed(LdTemporalDate, "2024-02-29"),   1709164800LL * S);
  COR_CHECK_INT(parsed(LdTemporalDate, "2000-02-29"),   951782400LL * S);
  const char* badV[] = { "2023-02-29", "2100-02-29", "2023-00-01", "2023-13-01", "2023-01-00", "2023-01-32", "2023-04-31", "2023-1-01", "2023-01-01Z",
                         "2023/01-01", "2023-01/01", "x023-01-01", "2023-0x-01", "2023-01-0x", "", "2023-11-14T22:13:20Z" };
  for (int i = 0; i < (int) (sizeof(badV) / sizeof(badV[0])); i++)
  {
    if (parsed(LdTemporalDate, badV[i]) != -1)
      COR_CHECK_STR(badV[i], "refused");
  }
}

COR_TEST(times)
{
  COR_CHECK_INT(parsed(LdTemporalTime, "00:00:00"),              0);
  COR_CHECK_INT(parsed(LdTemporalTime, "01:02:03.5Z"),           3723LL * S + S / 2);
  COR_CHECK_INT(parsed(LdTemporalTime, "23:59:59.999999999Z"),   DAY - 1);
  COR_CHECK_INT(parsed(LdTemporalTime, "12:00:00+02:00"),        10 * 3600LL * S);
  COR_CHECK_INT(parsed(LdTemporalTime, "01:00:00+02:00"),        23 * 3600LL * S);      // the day before
  COR_CHECK_INT(parsed(LdTemporalTime, "23:00:00-02:00"),        3600LL * S);           // the day after
  const char* badV[] = { "", "1:2:3", "12:00", "25:00:00", "12:60:00", "ab:cd:ef", "12:00:00 pm",
                         "12:00:00.0000000000000000000000000000000000000000000000000000000000000000000000Z" };
  for (int i = 0; i < (int) (sizeof(badV) / sizeof(badV[0])); i++)
  {
    if (parsed(LdTemporalTime, badV[i]) != -1)
      COR_CHECK_STR(badV[i], "refused");
  }
}

static const char* rendered(LdTemporalForm form, long long ns)
{
  static char buf[32];
  ldTemporalValueRender(form, ns, buf);
  return buf;
}

COR_TEST(render)
{
  COR_CHECK_STR(rendered(LdTemporalDateTime, 1700000000LL * S),              "2023-11-14T22:13:20Z");
  COR_CHECK_STR(rendered(LdTemporalDateTime, 1700000000LL * S + 123456789),  "2023-11-14T22:13:20.123456Z");
  COR_CHECK_STR(rendered(LdTemporalDate,     1700000000LL * S),              "2023-11-14");
  COR_CHECK_STR(rendered(LdTemporalDate,     -1),                            "1969-12-31");
  COR_CHECK_STR(rendered(LdTemporalTime,     3723LL * S + S / 2),            "01:02:03.5Z");
  ldTimestampHighPrecision = true;                                                              // -hp
  COR_CHECK_STR(rendered(LdTemporalDateTime, 1700000000LL * S + 123456789),  "2023-11-14T22:13:20.123456789Z");

  unsigned long long r = 88172645463325252ULL;
  for (int i = 0; i < 20000; i++)                                                               // and back
  {
    r ^= r << 13; r ^= r >> 7; r ^= r << 17;
    long long ns   = (long long) (r % (9200000000ULL * S)) - 4600000000LL * S;                  // 1824 .. 2115
    long long time = r % DAY;
    long long day  = (ns / DAY) * DAY;
    COR_CHECK_INT(parsed(LdTemporalDateTime, rendered(LdTemporalDateTime, ns)),  ns);
    COR_CHECK_INT(parsed(LdTemporalTime,     rendered(LdTemporalTime, time)),    time);
    COR_CHECK_INT(parsed(LdTemporalDate,     rendered(LdTemporalDate, day)),     day);
  }
}



#if defined(__linux__)    // mocks
// -----------------------------------------------------------------------------
//
// ldSysTimestamp.c
//
COR_TEST(sysTimestampsToIso)
{
  CorNode* treeP = bTree("{'createdAt':1700000000123456789,'modifiedAt':1700000001000000000,'P':1700000000000000000,'expiresAt':5,'x':{'createdAt':1}}");

  ldSysTimestampsToIso(treeP, &corRest.kalloc);
  COR_CHECK_STR(bText(treeP), "{'createdAt':'2023-11-14T22:13:20.123456Z','modifiedAt':'2023-11-14T22:13:21Z','P':T0,'expiresAt':5,'x':{'createdAt':1}}");
  ldSysTimestampsToIso(treeP, &corRest.kalloc);
  COR_CHECK_STR(corTreeLookup(treeP, "modifiedAt")->value.s, "2023-11-14T22:13:21Z");
  ldSysTimestampsToIso(NULL, &corRest.kalloc);
  ldSysTimestampsToIso(bTree("7"), &corRest.kalloc);

  treeP = bTree("{'createdAt':1}");
  ldSysTimestampsToIso(treeP, bOomMock(0));
  COR_CHECK(bOomDoneMock());
  COR_CHECK_STR(bText(treeP), "{'createdAt':1}");
}
#endif  // mocks


COR_TEST(sysTimestamps)
{
  bInit();
  CorNode* treeP = bTree("{'id':'x'}");
  ldSysTimestampCreate(treeP);
  COR_CHECK_STR(bText(treeP), "{'id':'x','createdAt':T0,'modifiedAt':T0}");
  corRest.requestStartTime = B_NOW + 1;
  ldSysTimestampModify(treeP);
  COR_CHECK_STR(bText(treeP), "{'id':'x','createdAt':T0,'modifiedAt':T1}");
  treeP = bTree("{'modifiedAt':'2023-11-14T22:13:21Z'}");
  ldSysTimestampModify(treeP);
  COR_CHECK_STR(bText(treeP), "{'modifiedAt':T1}");
  treeP = bTree("{}");
  ldSysTimestampModify(treeP);
  COR_CHECK_STR(bText(treeP), "{'modifiedAt':T1}");

  CorNode* arrayP = bTree("[]");
  ldSysTimestampCreate(arrayP);
  ldSysTimestampModify(arrayP);
  ldSysTimestampCreate(NULL);
  ldSysTimestampModify(NULL);
  COR_CHECK_STR(bText(arrayP), "[]");
}
