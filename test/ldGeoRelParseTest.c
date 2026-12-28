//
// FILE            ldGeoRelParseTest.c
//
// AUTHOR          Ken Zangelin
//
// Copyright 2026 Seamware
// SPDX-License-Identifier: Apache-2.0
//
// georel: TS 104-175 § 7.2.4
//
#include "testNgsild.A.h"               // test*

#include "corNgsild/LdGeoRel.h"         // Own interface



// -----------------------------------------------------------------------------
//
// parse - from a copy with not one byte to spare
//
static LdGeoRel* parse(const char* s)
{
  char*     p    = testExact(s);
  LdGeoRel* relP = ldGeoRelParse(p, &corRest.kalloc);

  free(p);
  return relP;
}


COR_TEST(relations)
{
  static const struct { const char* name; int rel; } relV[] =
  {
    { "within", LdGeoWithin }, { "contains", LdGeoContains }, { "overlaps", LdGeoOverlaps },
    { "intersects", LdGeoIntersects }, { "equals", LdGeoEquals }, { "disjoint", LdGeoDisjoint }
  };

  testRequest("/");
  for (unsigned int ix = 0; ix < sizeof(relV) / sizeof(relV[0]); ix++)
  {
    LdGeoRel* relP = parse(relV[ix].name);

    COR_CHECK(relP != NULL);
    if (relP == NULL)
      continue;
    COR_CHECK_INT(relP->rel, relV[ix].rel);
    COR_CHECK(relP->maxDistance == -1);
    COR_CHECK(relP->minDistance == -1);

    char withDistance[64];
    snprintf(withDistance, sizeof(withDistance), "%s;maxDistance==10", relV[ix].name);
    COR_CHECK(parse(withDistance) == NULL);
    testBad("only valid with georel 'near'");
    snprintf(withDistance, sizeof(withDistance), "%s;minDistance==10", relV[ix].name);
    COR_CHECK(parse(withDistance) == NULL);
    testBad("only valid with georel 'near'");
  }
  testAccepted();
}


COR_TEST(near)
{
  testRequest("/");

  LdGeoRel* relP = parse("near;maxDistance==2000");
  COR_CHECK_INT(relP->rel, LdGeoNear);
  COR_CHECK(relP->maxDistance == 2000);
  COR_CHECK(relP->minDistance == -1);

  relP = parse("near;minDistance==1.5e2");
  COR_CHECK(relP->minDistance == 150);
  COR_CHECK(relP->maxDistance == -1);

  relP = parse("near;minDistance==10;maxDistance==20");                        // a ring: outside the grammar, accepted
  COR_CHECK(relP->minDistance == 10);
  COR_CHECK(relP->maxDistance == 20);
  testAccepted();

  COR_CHECK(parse("near") == NULL);
  testBad("requires maxDistance or minDistance");
}


COR_TEST(distances)
{
  static const char* goodV[] = { "1", "0.5", "10", "1e3", "1E+3", "1e-3", "0.0001", "123456789.25" };
  static const char* badV[]  = { "0", "0.0", "0e5", "-1", "+1", " 1", "1 ", "01", ".5", "1.", "1.e3", "1e", "1e+", "nan", "inf", "0x10", "10m", "1e999", "1e-999", "1,5", "a", "1.5.5" };
  char               georel[64];

  testRequest("/");
  for (unsigned int ix = 0; ix < sizeof(goodV) / sizeof(goodV[0]); ix++)
  {
    snprintf(georel, sizeof(georel), "near;maxDistance==%s", goodV[ix]);
    LdGeoRel* relP = parse(georel);
    COR_CHECK((relP != NULL) && (relP->maxDistance == strtod(goodV[ix], NULL)));
  }
  testAccepted();

  for (unsigned int ix = 0; ix < sizeof(badV) / sizeof(badV[0]); ix++)
  {
    snprintf(georel, sizeof(georel), "near;maxDistance==%s", badV[ix]);
    COR_CHECK(parse(georel) == NULL);
    testBad(badV[ix]);
    snprintf(georel, sizeof(georel), "near;minDistance==%s", badV[ix]);
    COR_CHECK(parse(georel) == NULL);
    testBad(badV[ix]);
  }
}


COR_TEST(noGeorel)
{
  static const char* badV[] = { "nearby", "Near;maxDistance==1", "nea", " near", "withi", ";", "near;", "near;;maxDistance==1", "near;maxDistance==", "near;maxDistance=1",
                                "near;maxdistance==1", "near;maxDistance==1;", "within;", "near;distance==1000" };

  testRequest("/");
  for (unsigned int ix = 0; ix < sizeof(badV) / sizeof(badV[0]); ix++)
  {
    COR_CHECK(parse(badV[ix]) == NULL);
    testBad("georel");
  }
  COR_CHECK(ldGeoRelParse(NULL, &corRest.kalloc) == NULL);
  testBad("georel value is empty");
  COR_CHECK(ldGeoRelParse("", &corRest.kalloc) == NULL);
  testBad("georel value is empty");
}


COR_TEST(everyByteAndEveryLength)
{
  const char* s   = "near;maxDistance==25.5e1";
  int         len = strlen(s);

  testRequest("/");
  for (int cut = 0; cut < len; cut++)
  {
    char* p = testExact(s);
    p[cut]  = 0;
    LdGeoRel* relP = parse(p);
    COR_CHECK_INT(relP != NULL, (cut == 19) || (cut == 20) || (cut == 22));     // 2, 25 and 25.5
    COR_CHECK_INT(corRest.out.problemType != NULL, relP == NULL);
    testProblemClear();
    free(p);
  }
  for (int ix = 0; ix < len; ix++)
  {
    for (int c = 1; c < 256; c++)
    {
      char* p = testExact(s);
      p[ix]   = (char) c;
      LdGeoRel* relP = parse(p);
      COR_CHECK_INT(corRest.out.problemType != NULL, relP == NULL);
      if (relP != NULL)
        COR_CHECK((relP->rel == LdGeoNear) && ((relP->maxDistance > 0) || (relP->minDistance > 0)));
      testProblemClear();
      free(p);
    }
  }
}
