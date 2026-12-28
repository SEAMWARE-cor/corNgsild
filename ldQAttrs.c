//
// FILE            ldQAttrs.c
//
// AUTHOR          Ken Zangelin
//
// Copyright 2026 Seamware
// SPDX-License-Identifier: Apache-2.0
//
// Collect attribute names from an LdQNode tree (see ldQAttrs.h).
//
#include <string.h>                                    // strcmp

#include "corAlloc/corAlloc.h"                         // corAlloc

#include "corNgsild/LdQ.h"                              // LdQNode, LdQTerm
#include "corNgsild/ldQAttrs.h"                         // Own interface



// -----------------------------------------------------------------------------
//
// addUnique - append name to outV[], skipping duplicates
//
static void addUnique(const char* name, const char** outV, int* outNP, int cap)
{
  for (int i = 0; i < *outNP; i++)
  {
    if (strcmp(outV[i], name) == 0)
      return;
  }

  if (*outNP < cap)
    outV[(*outNP)++] = name;
}



// -----------------------------------------------------------------------------
//
// countAttrs - upper bound on the number of distinct attrs (with dupes)
//
static int countAttrs(LdQNode* nodeP)
{
  if (nodeP->type == LdQTermNode)
    return 1;

  if (nodeP->type == LdQLinkedNode)
    return 1 + countAttrs(nodeP->linked.subQ);

  int sum = 0;
  for (int i = 0; i < nodeP->group.count; i++)
    sum += countAttrs(nodeP->group.childV[i]);
  return sum;
}



// -----------------------------------------------------------------------------
//
// walk - depth-first add of every attribute name
//
static void walk(LdQNode* nodeP, const char** outV, int* outNP, int cap)
{
  if (nodeP->type == LdQTermNode)
  {
    addUnique(nodeP->term.attr, outV, outNP, cap);
    return;
  }

  if (nodeP->type == LdQLinkedNode)
  {
    addUnique(nodeP->linked.relName, outV, outNP, cap);
    walk(nodeP->linked.subQ, outV, outNP, cap);
    return;
  }

  for (int i = 0; i < nodeP->group.count; i++)
    walk(nodeP->group.childV[i], outV, outNP, cap);
}



//
// ldQAttrs -
//
char** ldQAttrs(LdQNode* nodeP, CorAlloc* kaP)
{
  if (nodeP == NULL)
    return NULL;

  int cap = countAttrs(nodeP);

  // +1 for the NULL terminator
  const char** outV = (const char**) corAlloc(kaP, (cap + 1) * sizeof(char*));
  int          outN = 0;

  walk(nodeP, outV, &outN, cap);

  outV[outN] = NULL;
  return (char**) outV;
}
