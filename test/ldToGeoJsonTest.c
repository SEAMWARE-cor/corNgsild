//
// FILE            ldToGeoJsonTest.c
//
// AUTHOR          Ken Zangelin
//
// Copyright 2026 Seamware
// SPDX-License-Identifier: Apache-2.0
//
// GeoJSON Features: TS 104-175 § 5.3.3
//
#include "corJson/corJsonRender.h"      // corJsonFastRender

#include "corNgsild/ldToGeoJson.h"      // ldToGeoJson

#include "testNgsild.A.h"               // test*



static const char* geoJson(const char* json, const char* geometryProperty, bool forced)
{
  static char buf[4096];
  CorNode*    treeP = testTree(json);

  corNgsild.geoJsonGeomForced = forced;
  ldToGeoJson(&treeP, geometryProperty, &corRest.kalloc);
  corJsonFastRender(treeP, buf);
  for (char* p = buf; *p != 0; p++)
  {
    if (*p == '"')
      *p = '\'';
  }
  return buf;
}

#define PT           "{'type':'Point','coordinates':[1,2]}"
#define LOC          "{'type':'GeoProperty','value':" PT "}"
#define FEATURE(geometry, properties)  "{'type':'Feature','id':'urn:e:1','geometry':" geometry ",'properties':{'type':'Room'," properties "}}"
#define ROOM(rest)   "{'id':'urn:e:1','type':'Room'," rest "}"


COR_TEST(normalizedAndSimplified)
{
  COR_CHECK_STR(geoJson(ROOM("'location':" LOC ",'p':{'type':'Property','value':5}"), NULL, false),
                FEATURE(PT, "'location':" LOC ",'p':{'type':'Property','value':5}"));
  COR_CHECK_STR(geoJson(ROOM("'location':" PT), NULL, false), FEATURE(PT, "'location':" PT));
  COR_CHECK_STR(geoJson(ROOM("'location':{'value':" PT "}"), NULL, false), FEATURE(PT, "'location':{'value':" PT "}"));         // concise
  COR_CHECK_STR(geoJson(ROOM("'entrance':" LOC), "entrance", false), FEATURE(PT, "'entrance':" LOC));

  // From a Context Source: expanded
#define IRI  "{'type':'https://purl.org/geojson/vocab#Point','coordinates':[1,2]}"
  COR_CHECK_STR(geoJson(ROOM("'location':{'type':'https://uri.etsi.org/ngsi-ld/GeoProperty','value':" IRI "}"), NULL, false),
                FEATURE(IRI, "'location':{'type':'https://uri.etsi.org/ngsi-ld/GeoProperty','value':" IRI "}"));

  static const char* typeV[] = { "MultiPoint", "LineString", "MultiLineString", "Polygon", "MultiPolygon" };
  for (int ix = 0; ix < 5; ix++)
  {
    char in[256];
    char out[512];

    snprintf(in, sizeof(in), ROOM("'location':{'type':'%s','coordinates':[]}"), typeV[ix]);
    snprintf(out, sizeof(out), FEATURE("{'type':'%s','coordinates':[]}", "'location':{'type':'%s','coordinates':[]}"), typeV[ix], typeV[ix]);
    COR_CHECK_STR(geoJson(in, NULL, false), out);
  }
}


//
// "If an entity lacks the GeoProperty as specified or the value does not hold a valid GeoJSON geometry object" - null
//
COR_TEST(noGeometry)
{
#define NONE(prop, attr)  COR_CHECK_STR(geoJson(ROOM("'" prop "':" attr), prop, false), FEATURE("null", "'" prop "':" attr))
  COR_CHECK_STR(geoJson(ROOM("'p':5"), NULL, false), FEATURE("null", "'p':5"));
  NONE("p", "5");
  NONE("p", "{'type':'Property','value':5}");
  NONE("p", "{'type':'Property','value':{'street':'Main Street'}}");
  NONE("p", "{'type':'Property','value':" PT "}");
  NONE("p", "{'value':{'street':'Main Street'}}");
  NONE("p", "{'street':'Main Street'}");
  NONE("p", "{'type':5}");
  NONE("p", "{'type':'Place'}");
  NONE("p", "{'type':'Point'}");
  NONE("p", "{'type':'Place','coordinates':[1,2]}");
}


COR_TEST(instances)
{
#define DS "{'type':'GeoProperty','value':{'type':'Point','coordinates':[8,9]},'datasetId':'urn:d:1'}"
  COR_CHECK_STR(geoJson(ROOM("'location':[" DS "," LOC "]"), NULL, false), FEATURE(PT, "'location':[" DS "," LOC "]"));
  COR_CHECK_STR(geoJson(ROOM("'location':[" DS "]"), NULL, false), FEATURE("null", "'location':[" DS "]"));
  COR_CHECK_STR(geoJson(ROOM("'location':[5]"), NULL, false), FEATURE("null", "'location':[5]"));
}


COR_TEST(projected)
{
  // The geometry's attribute is in the entity only for the geometry
  COR_CHECK_STR(geoJson(ROOM("'location':" LOC ",'p':5"), NULL, true), FEATURE(PT, "'p':5"));
  COR_CHECK_STR(geoJson(ROOM("'p':5"), NULL, true), FEATURE("null", "'p':5"));
  // No id: projected away
  COR_CHECK_STR(geoJson("{'p':5}", NULL, false), "{'type':'Feature','geometry':null,'properties':{'p':5}}");
}


COR_TEST(collections)
{
  COR_CHECK_STR(geoJson("[]", NULL, false), "{'type':'FeatureCollection','features':[]}");
  COR_CHECK_STR(geoJson("[" ROOM("'location':" LOC) "," ROOM("'p':5") "]", NULL, false),
                "{'type':'FeatureCollection','features':[" FEATURE(PT, "'location':" LOC) "," FEATURE("null", "'p':5") "]}");

  CorNode* noneP = NULL;
  ldToGeoJson(&noneP, NULL, &corRest.kalloc);
  COR_CHECK(noneP == NULL);
  COR_CHECK_STR(geoJson("5", NULL, false), "5");
}
