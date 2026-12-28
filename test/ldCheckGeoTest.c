//
// FILE            ldCheckGeoTest.c
//
// AUTHOR          Ken Zangelin
//
// Copyright 2026 Seamware
// SPDX-License-Identifier: Apache-2.0
//
// GeoJSON: RFC 7946, and TS 104-175 § 5.2.6.4.5
//
#include "testNgsild.A.h"               // test*
#include "mocks.h"                      // mallocMock

#include "../ldCheckGeo.c"              // the file itself: ringSelfIntersects is static, and nothing calls it



// -----------------------------------------------------------------------------
//
// geo - a geometry in JSON, checked; NULL: accepted, else the detail of the 400
//
static const char* geo(const char* json)
{
  static char detail[sizeof(corRest.out.problemDetail)];

  bool ok = ldCheckGeo(testTree(json));

  if (ok == true)
  {
    testAccepted();
    return NULL;
  }

  COR_CHECK_INT(corRest.out.httpStatusCode, 400);
  COR_CHECK_STR(corRest.out.problemType, LD_ERROR_BAD_REQUEST_DATA);
  COR_CHECK_STR(corRest.out.problemTitle, "Invalid GeoJSON");
  snprintf(detail, sizeof(detail), "%s", corRest.out.problemDetail);
  testProblemClear();
  return detail;
}


COR_TEST(accepted)
{
  testRequest("/");
  COR_CHECK_STR(geo("{'type': 'Point', 'coordinates': [8, 40.5]}"), NULL);
  COR_CHECK_STR(geo("{'coordinates': [-180, -90, 1000000], 'type': 'Point', 'bbox': [1]}"), NULL);
  COR_CHECK_STR(geo("{'type': 'Point', 'coordinates': [180.0, 90.0, -5.5]}"), NULL);
  COR_CHECK_STR(geo("{'type': 'MultiPoint', 'coordinates': [[1, 2], [3, 4, 5]]}"), NULL);
  COR_CHECK_STR(geo("{'type': 'LineString', 'coordinates': [[1, 2], [3, 4]]}"), NULL);
  COR_CHECK_STR(geo("{'type': 'MultiLineString', 'coordinates': [[[1, 2], [3, 4]], [[5, 6], [7, 8], [9, 10]]]}"), NULL);
  COR_CHECK_STR(geo("{'type': 'Polygon', 'coordinates': [[[0, 0], [4, 0], [4, 4], [0, 0.0]], [[1, 1], [2, 1], [2, 2], [1, 1]]]}"), NULL);
  COR_CHECK_STR(geo("{'type': 'MultiPolygon', 'coordinates': [[[[0, 0], [4, 0], [4, 4], [0, 0]]]]}"), NULL);
  COR_CHECK_STR(geo("{'type': 'https://purl.org/geojson/vocab#Point', 'coordinates': [8, 40.5]}"), NULL);
  COR_CHECK_STR(geo("{'type': 'Polygon', 'coordinates': [[[0, 0], [4, 4], [4, 0], [0, 4], [0, 0]]]}"), NULL);  // "SHOULD be simple"
}


COR_TEST(refused)
{
  testRequest("/");
  COR_CHECK_STR(geo("[1, 2]"), "GeoJSON value must be an object");
  COR_CHECK_STR(geo("{'coordinates': [1, 2]}"), "GeoJSON must have a 'type' string field");
  COR_CHECK_STR(geo("{'type': 5, 'coordinates': [1, 2]}"), "GeoJSON must have a 'type' string field");
  COR_CHECK_STR(geo("{'type': 'Point'}"), "GeoJSON must have a 'coordinates' array field");
  COR_CHECK_STR(geo("{'type': 'Point', 'coordinates': '1,2'}"), "GeoJSON must have a 'coordinates' array field");
  COR_CHECK_STR(geo("{'type': 'Place', 'coordinates': [1, 2]}"), "Unknown GeoJSON geometry type: 'Place'");
  COR_CHECK_STR(geo("{'type': '" VOCAB "Place', 'coordinates': [1, 2]}"), "Unknown GeoJSON geometry type: 'Place'");
  COR_CHECK(strstr(geo("{'type': 'GeometryCollection', 'geometries': []}"), "GeometryCollection is not allowed") != NULL);
  COR_CHECK(strstr(geo("{'type': 'https://purl.org/geojson/vocab#GeometryCollection', 'geometries': []}"), "GeometryCollection is not allowed") != NULL);

  COR_CHECK_STR(geo("{'type': 'Point', 'coordinates': [1]}"), "GeoJSON position must have 2 or 3 elements (lon, lat[, alt])");
  COR_CHECK_STR(geo("{'type': 'Point', 'coordinates': []}"), "GeoJSON position must have 2 or 3 elements (lon, lat[, alt])");
  COR_CHECK_STR(geo("{'type': 'Point', 'coordinates': [1, 2, 3, 4]}"), "GeoJSON position must have 2 or 3 elements (lon, lat[, alt])");
  COR_CHECK_STR(geo("{'type': 'Point', 'coordinates': ['1', 2]}"), "GeoJSON longitude must be a number");
  COR_CHECK_STR(geo("{'type': 'Point', 'coordinates': [1, null]}"), "GeoJSON latitude must be a number");
  COR_CHECK_STR(geo("{'type': 'Point', 'coordinates': [1, 2, true]}"), "GeoJSON altitude must be a number");
  COR_CHECK_STR(geo("{'type': 'Point', 'coordinates': [180.1, 2]}"), "GeoJSON longitude must be in range [-180, 180]");
  COR_CHECK_STR(geo("{'type': 'Point', 'coordinates': [-181, 2]}"), "GeoJSON longitude must be in range [-180, 180]");
  COR_CHECK_STR(geo("{'type': 'Point', 'coordinates': [1, 90.5]}"), "GeoJSON latitude must be in range [-90, 90]");
  COR_CHECK_STR(geo("{'type': 'Point', 'coordinates': [1, -91]}"), "GeoJSON latitude must be in range [-90, 90]");

  COR_CHECK_STR(geo("{'type': 'MultiPoint', 'coordinates': [[1, 2], 3]}"), "GeoJSON position must be an array");
  COR_CHECK_STR(geo("{'type': 'LineString', 'coordinates': [[1, 2]]}"), "GeoJSON LineString must have at least 2 positions");
  COR_CHECK_STR(geo("{'type': 'LineString', 'coordinates': [[1, 2], [3]]}"), "GeoJSON position must have 2 or 3 elements (lon, lat[, alt])");
  COR_CHECK_STR(geo("{'type': 'MultiLineString', 'coordinates': [[[1, 2], [3, 4]], 5]}"), "GeoJSON LineString coordinates must be an array");

  COR_CHECK_STR(geo("{'type': 'Polygon', 'coordinates': []}"), "GeoJSON Polygon must have at least one ring");
  COR_CHECK_STR(geo("{'type': 'Polygon', 'coordinates': [5]}"), "GeoJSON polygon ring must be an array");
  COR_CHECK_STR(geo("{'type': 'Polygon', 'coordinates': [[[0, 0], [4, 0], [0, 0]]]}"), "GeoJSON polygon ring must have at least 4 positions");
  COR_CHECK_STR(geo("{'type': 'Polygon', 'coordinates': [[[0, 0], [4, 0], 5, [0, 0]]]}"), "GeoJSON position must be an array");
  COR_CHECK_STR(geo("{'type': 'Polygon', 'coordinates': [[[0, 0], [4, 0], [4, 4], [0, 1]]]}"), "GeoJSON polygon ring must be closed (first == last position)");
  COR_CHECK_STR(geo("{'type': 'Polygon', 'coordinates': [[[0, 0], [4, 0], [4, 4], [0, 0, 1]]]}"), "GeoJSON polygon ring must be closed (first == last position)");
  COR_CHECK_STR(geo("{'type': 'MultiPolygon', 'coordinates': [5]}"), "GeoJSON Polygon coordinates must be an array");
  COR_CHECK_INT(ldCheckGeo(NULL), false);
  testBad("GeoJSON value must be an object");
}


COR_TEST(queries)
{
  testRequest("/");
  COR_CHECK_INT(ldCheckGeoQuery("Point", "[1,2]", "coordinates"), true);
  COR_CHECK_INT(ldCheckGeoQuery(NULL, "[1,2]", "coordinates"), true);
  COR_CHECK_INT(ldCheckGeoQuery("Point", NULL, "coordinates"), true);
  testAccepted();

  static const char* badV[] = { "[1,2", "", "x", "[1,2]x", "[1,2][3,4]" };
  for (unsigned int ix = 0; ix < sizeof(badV) / sizeof(badV[0]); ix++)
  {
    if (ldCheckGeoQuery("Point", badV[ix], "orderFrom") == true)
      printf("  '%s' accepted\n", badV[ix]);
    testBad("orderFrom must be a valid JSON array");
  }
  COR_CHECK_INT(ldCheckGeoQuery("Point", "5", "coordinates"), false);
  testBad("'coordinates' array field");
  COR_CHECK_INT(ldCheckGeoQuery("Point", "[\"a\",{\"b\":[]}]", "coordinates"), false);
  testBad("longitude must be a number");
}


// -----------------------------------------------------------------------------
//
// The rings that cross themselves
//
COR_TEST(selfIntersection)
{
  static const struct { const char* ring; bool crosses; } rV[] =
  {
    { "[[0,0],[4,0],[4,4],[0,4],[0,0]]",             false },
    { "[[0,0],[0,4],[4,4],[4,0],[0,0]]",             false },
    { "[[0,0],[4,4],[4,0],[0,4],[0,0]]",             true  },
    { "[[0,0],[4,0],[4,4],[2,0],[0,4],[0,0]]",       true  },      // a vertex on another edge
    { "[[2,0],[0,4],[0,0],[4,0],[4,4],[2,0]]",       true  },
    { "[[0,0],[4,0],[5,1],[3,0],[1,0],[0,0]]",       true  },      // edges on top of each other
    { "[[0,0],[4,0],[5,0],[2,0],[3,4],[0,0]]",       true  },      // ... on one line
    { "[[0,0],[1,0],[2,0],[4,0],[2,3],[0,0]]",       false },      // on one line, one after the other
    { "[[0,0],[1,1]]",                               false },      // no ring
    { "[[0,0],[1,1],[2],[0,0]]",                     false },
    { "[[0,0],[1,1],5,[0,0]]",                       false }
  };

  testRequest("/");
  for (unsigned int ix = 0; ix < sizeof(rV) / sizeof(rV[0]); ix++)
  {
    if (ringSelfIntersects(testTree(rV[ix].ring)) != rV[ix].crosses)
      printf("  %s\n", rV[ix].ring);
    COR_CHECK_INT(ringSelfIntersects(testTree(rV[ix].ring)), rV[ix].crosses);
  }
}


#if defined(__linux__)    // mocks
static int mallocs;
static void* secondFails(size_t size)
{
  return (++mallocs == 2) ? NULL : __real_malloc(size);
}

static void* allFail(size_t size)
{
  return NULL;
}


COR_TEST(selfIntersectionWithoutMemory)
{
  testRequest("/");

  CorNode* ringP = testTree("[[0,0],[4,4],[4,0],[0,4],[0,0]]");
  mallocMock = secondFails;
  COR_CHECK_INT(ringSelfIntersects(ringP), false);
  mallocMock = allFail;
  COR_CHECK_INT(ringSelfIntersects(ringP), false);
}
#endif  // mocks
