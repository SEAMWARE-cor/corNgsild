//
// FILE            ldCsrTemporalMatch.c
//
// AUTHOR          Ken Zangelin
//
// Copyright 2026 Seamware
// SPDX-License-Identifier: Apache-2.0
//
#include <stdbool.h>                                    // bool
#include <stdint.h>                                     // uint64_t
#include <string.h>                                     // strcmp

#include "corTree/CorNode.h"                            // CorNode
#include "corTree/corTreeLookup.h"                      // corTreeLookup

#include "corNgsild/ldCheckDateTime.h"                  // ldIsoToNanoseconds
#include "corNgsild/ldCsrTemporalMatch.h"               // Own interface



// -----------------------------------------------------------------------------
//
// intervalNs - a registration's TimeInterval: startAt (mandatory) and endAt (0: none, the interval is open)
//
static bool intervalNs(CorNode* intervalP, uint64_t* startNsP, uint64_t* endNsP)
{
  *startNsP = 0;
  *endNsP   = 0;

  if ((intervalP == NULL) || (intervalP->type != CorObject))
    return false;

  CorNode* startP = corTreeLookup(intervalP, "startAt");
  if (startP == NULL)
    return false;

  if      (startP->type == CorString) *startNsP = (uint64_t) ldIsoToNanoseconds(startP->value.s);
  else if (startP->type == CorInt)    *startNsP = (uint64_t) startP->value.i;
  else                                return false;

  CorNode* endP = corTreeLookup(intervalP, "endAt");
  if (endP != NULL)
  {
    if      (endP->type == CorString) *endNsP = (uint64_t) ldIsoToNanoseconds(endP->value.s);
    else if (endP->type == CorInt)    *endNsP = (uint64_t) endP->value.i;
  }

  return true;
}



// -----------------------------------------------------------------------------
//
// ldCsrTemporalMatch -
//
// The overlap reading of § 5.10.2.4 - what ETSI 037_09_01..04 assert:
//   before timeAt        - the registration's interval starts at or before timeAt
//   after  timeAt        - it ends at or after timeAt, or is open
//   between qStart qEnd  - it overlaps [qStart, qEnd]
//
bool ldCsrTemporalMatch(CorNode* regTree, const char* timerel, const char* timeproperty, uint64_t timeAtNs, uint64_t endTimeAtNs)
{
  if ((regTree == NULL) || (timerel == NULL))
    return false;

  bool isManagement = (timeproperty != NULL) && ((strcmp(timeproperty, "createdAt")  == 0) ||
                                                 (strcmp(timeproperty, "modifiedAt") == 0) ||
                                                 (strcmp(timeproperty, "deletedAt")  == 0));

  // The cached tree is expanded: the core term short, or its IRI
  const char* shortName    = isManagement ? "managementInterval" : "observationInterval";
  const char* expandedName = isManagement ? "https://uri.etsi.org/ngsi-ld/managementInterval" : "https://uri.etsi.org/ngsi-ld/observationInterval";
  CorNode*    intervalP    = corTreeLookup(regTree, shortName);

  if (intervalP == NULL)
    intervalP = corTreeLookup(regTree, expandedName);

  uint64_t startNs;
  uint64_t endNs;

  if (intervalNs(intervalP, &startNs, &endNs) == false)
    return false;   // no such interval - no match

  if (strcmp(timerel, "between") == 0)
  {
    if (endNs == 0)
      return startNs <= endTimeAtNs;

    return (startNs <= endTimeAtNs) && (endNs >= timeAtNs);
  }

  if (strcmp(timerel, "before") == 0)
    return startNs <= timeAtNs;

  // after
  if (endNs == 0)
    return true;

  return endNs >= timeAtNs;
}
