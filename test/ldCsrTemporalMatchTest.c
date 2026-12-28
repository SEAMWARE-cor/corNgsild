//
// FILE            ldCsrTemporalMatchTest.c
//
// AUTHOR          Ken Zangelin
//
// Copyright 2026 Seamware
// SPDX-License-Identifier: Apache-2.0
//
#include "corNgsild/ldCsrTemporalMatch.h"                // ldCsrTemporalMatch

#include "testNgsild.C.h"                                // testInit, J



#define NS 1000000000ULL

//
// The registration's interval: 2023-11-14T22:13:20Z (1700000000) to 1700000100, closed or open
//
#define CLOSED "{'observationInterval':{'startAt':'2023-11-14T22:13:20Z','endAt':'2023-11-14T22:15:00Z'}}"
#define OPEN   "{'observationInterval':{'startAt':'2023-11-14T22:13:20Z'}}"

static bool match(const char* reg, const char* timerel, const char* timeproperty, uint64_t at, uint64_t endAt)
{
  return ldCsrTemporalMatch(J(reg), timerel, timeproperty, at * NS, endAt * NS);
}



//
// TS 104-175 12.3.3.4: an overlap; the end points are included
//
COR_TEST(overlap)
{
  testInit();

  COR_CHECK(match(CLOSED, "before", NULL, 1699999999, 0) == false);
  COR_CHECK(match(CLOSED, "before", NULL, 1700000000, 0) == true);
  COR_CHECK(match(CLOSED, "before", NULL, 1800000000, 0) == true);

  COR_CHECK(match(CLOSED, "after",  NULL, 1700000100, 0) == true);
  COR_CHECK(match(CLOSED, "after",  NULL, 1700000101, 0) == false);
  COR_CHECK(match(OPEN,   "after",  NULL, 1800000000, 0) == true);

  COR_CHECK(match(CLOSED, "between", NULL, 1600000000, 1699999999) == false);
  COR_CHECK(match(CLOSED, "between", NULL, 1600000000, 1700000000) == true);
  COR_CHECK(match(CLOSED, "between", NULL, 1700000100, 1800000000) == true);
  COR_CHECK(match(CLOSED, "between", NULL, 1700000101, 1800000000) == false);
  COR_CHECK(match(OPEN,   "between", NULL, 1700000101, 1800000000) == true);
  COR_CHECK(match(OPEN,   "between", NULL, 1600000000, 1699999999) == false);
}



//
// observedAt (the default) - observationInterval; createdAt, modifiedAt, deletedAt - managementInterval; the relevant
// interval not there: no match
//
COR_TEST(theRelevantInterval)
{
  const char* management = "{'https://uri.etsi.org/ngsi-ld/managementInterval':{'startAt':1700000000000000000,'endAt':1700000100000000000}}";

  testInit();

  COR_CHECK(match(CLOSED,     "after", "observedAt", 1700000000, 0) == true);
  COR_CHECK(match(CLOSED,     "after", "createdAt",  1700000000, 0) == false);
  COR_CHECK(match(management, "after", "createdAt",  1700000100, 0) == true);
  COR_CHECK(match(management, "after", "modifiedAt", 1700000100, 0) == true);
  COR_CHECK(match(management, "after", "deletedAt",  1700000101, 0) == false);
  COR_CHECK(match(management, "after", NULL,         1700000000, 0) == false);
}



COR_TEST(noInterval)
{
  testInit();

  COR_CHECK(ldCsrTemporalMatch(NULL, "after", NULL, 1, 0)     == false);
  COR_CHECK(ldCsrTemporalMatch(J(CLOSED), NULL, NULL, 1, 0)   == false);
  COR_CHECK(match("{'observationInterval':'x'}",                "after", NULL, 1, 0) == false);
  COR_CHECK(match("{'observationInterval':{'endAt':1}}",        "after", NULL, 1, 0) == false);
  COR_CHECK(match("{'observationInterval':{'startAt':true}}",   "after", NULL, 1, 0) == false);
}
