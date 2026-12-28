//
// FILE            ldToGeoJson.c
//
// AUTHOR          Ken Zangelin
//
// Copyright 2026 Seamware
// SPDX-License-Identifier: Apache-2.0
//
#include <stddef.h>                                      // NULL
#include <string.h>                                      // strcmp

#include "corAlloc/CorAlloc.h"                           // CorAlloc
#include "corTree/CorNode.h"                             // CorNode
#include "corTree/corTreeBuilder.h"                      // corTreeObject, corTreeString, corTreeArray, corTreeChildAdd, corTreeNull
#include "corTree/corTreeLookup.h"                       // corTreeLookup
#include "corTree/corTreeClone.h"                        // corTreeClone

#include "corNgsild/CorNgsild.h"                         // corNgsild (geoJsonGeomForced)
#include "corNgsild/LdVocab.h"                           // LD_VOCAB_GEOJSON_PREFIX
#include "corNgsild/ldTypes.h"                           // ldAttrTypeFromString
#include "corNgsild/ldTermId.h"                          // ldNodeRename
#include "corNgsild/ldToGeoJson.h"                        // Own interface



// -----------------------------------------------------------------------------
//
// isGeometry - a GeoJSON geometry: its "type" is one of the geometry types, and it has "coordinates"
//
// TS 104-175 § 5.2.6.4.5: all GeoJSON geometries are allowed except GeometryCollection.
//
static bool isGeometry(CorNode* nodeP)
{
  CorNode* typeP = corTreeLookup(nodeP, "type");         // NULL also if it is no object

  if ((typeP == NULL) || (typeP->type != CorString) || (corTreeLookup(nodeP, "coordinates") == NULL))
    return false;

  static const char* typeV[] = { "Point", "MultiPoint", "LineString", "MultiLineString", "Polygon", "MultiPolygon" };

  const char*        type    = typeP->value.s;

  if (strncmp(type, LD_VOCAB_GEOJSON_PREFIX, LD_VOCAB_GEOJSON_PREFIX_LEN) == 0)   // expanded: from a Context Source
    type = &type[LD_VOCAB_GEOJSON_PREFIX_LEN];

  for (unsigned int ix = 0; ix < sizeof(typeV) / sizeof(typeV[0]); ix++)
  {
    if (strcmp(type, typeV[ix]) == 0)
      return true;
  }

  return false;
}



// -----------------------------------------------------------------------------
//
// extractGeometry - extract GeoJSON geometry from an entity's GeoProperty
//
// Two shapes seen at this point:
//   normalized:  "location": { "type": "GeoProperty", "value": { "type": "Point", "coordinates": [...] } }
//   simplified:  "location": { "type": "Point", "coordinates": [...] }      (after keyValues collapse)
//
// In simplified the wrapping GeoProperty has already been stripped — the
// attr is the geometry. Distinguish by looking for a `value`.
//
// § 5.3.3.2: no such GeoProperty, or a value that is no GeoJSON geometry - NULL.
//
static CorNode* extractGeometry(CorNode* entityP, const char* geoPropName, CorAlloc* allocP)
{
  CorNode* attrP = corTreeLookup(entityP, geoPropName);

  if (attrP == NULL)
    return NULL;

  // Multi-instance GeoProperty (§ 5.3.3.2): with no datasetId in the request the
  // attribute arrives here as an array of instances. Select the DEFAULT instance
  // (the one without a datasetId); if there is no default, the geometry is
  // undefined. A request datasetId has already collapsed the array to one object.
  if (attrP->type == CorArray)
  {
    CorNode* defaultInstanceP = NULL;
    for (CorNode* instanceP = attrP->value.head; instanceP != NULL; instanceP = instanceP->next)
    {
      if (instanceP->type == CorObject && corTreeLookup(instanceP, "datasetId") == NULL)
      {
        defaultInstanceP = instanceP;
        break;
      }
    }

    if (defaultInstanceP == NULL)
      return NULL;

    attrP = defaultInstanceP;
  }

  if (attrP->type != CorObject)
    return NULL;

  CorNode* valueP = corTreeLookup(attrP, "value");
  if (valueP != NULL)
  {
    CorNode* attrTypeP = corTreeLookup(attrP, "type");      // not there in the concise format

    if ((attrTypeP != NULL) && ((attrTypeP->type != CorString) || (ldAttrTypeFromString(attrTypeP->value.s) != LdAttrGeoProperty)))
      return NULL;

    return (isGeometry(valueP) == true) ? corTreeClone(allocP, valueP) : NULL;
  }

  // Simplified — the attribute IS the geometry
  return (isGeometry(attrP) == true) ? corTreeClone(allocP, attrP) : NULL;
}



// -----------------------------------------------------------------------------
//
// entityToFeature - wrap a single entity as a GeoJSON Feature
//
static CorNode* entityToFeature(CorNode* entityP, const char* geoPropName, CorAlloc* allocP)
{
  CorNode* feature = corTreeObject(allocP, NULL);

  // "type": "Feature"
  corTreeChildAdd(feature, corTreeString(allocP, "type", "Feature"));

  // "id": entity id
  CorNode* idP = corTreeLookup(entityP, "id");
  if (idP != NULL && idP->type == CorString)
    corTreeChildAdd(feature, corTreeString(allocP, "id", idP->value.s));

  // "geometry": extracted from the selected GeoProperty
  CorNode* geometry = extractGeometry(entityP, geoPropName, allocP);
  if (geometry != NULL)
  {
    ldNodeRename(geometry, (char*) "geometry");
    corTreeChildAdd(feature, geometry);
  }
  else
  {
    corTreeChildAdd(feature, corTreeNull(allocP, "geometry"));
  }

  // "properties": clone the entity, remove "id" (already at Feature level)
  CorNode* properties = corTreeClone(allocP, entityP);
  ldNodeRename(properties, (char*) "properties");

  CorNode* propsId = corTreeLookup(properties, "id");
  if (propsId != NULL)
    corTreeChildRemove(properties, propsId);

  // The geometry GeoProperty was protected from the pick/omit/attrs projection
  // so the "geometry" field above could be built (§ 5.3.3.2). If the user's
  // projection would actually have dropped it, it must not leak into
  // "properties" (§ 5.3.3.3.1: properties honour the projection rules).
  if (corNgsild.geoJsonGeomForced)
  {
    CorNode* geoProp = corTreeLookup(properties, geoPropName);
    if (geoProp != NULL)
      corTreeChildRemove(properties, geoProp);
  }

  corTreeChildAdd(feature, properties);

  return feature;
}



// -----------------------------------------------------------------------------
//
// ldToGeoJson - transform response tree to GeoJSON
//
void ldToGeoJson(CorNode** treePP, const char* geometryProperty, CorAlloc* allocP)
{
  CorNode* treeP = *treePP;
  if (treeP == NULL)
    return;

  const char* geoPropName = (geometryProperty != NULL) ? geometryProperty : "location";

  if (treeP->type == CorObject)
  {
    // Single entity -> Feature
    *treePP = entityToFeature(treeP, geoPropName, allocP);
  }
  else if (treeP->type == CorArray)
  {
    // Array of entities -> FeatureCollection
    CorNode* fc = corTreeObject(allocP, NULL);
    corTreeChildAdd(fc, corTreeString(allocP, "type", "FeatureCollection"));

    CorNode* features = corTreeArray(allocP, "features");

    for (CorNode* entityP = treeP->value.head; entityP != NULL; entityP = entityP->next)
    {
      CorNode* featureP = entityToFeature(entityP, geoPropName, allocP);
      corTreeChildAdd(features, featureP);
    }

    corTreeChildAdd(fc, features);
    *treePP = fc;
  }
}
