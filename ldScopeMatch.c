//
// FILE            ldScopeMatch.c
//
// AUTHOR          Ken Zangelin
//
// Copyright 2026 Seamware
// SPDX-License-Identifier: Apache-2.0
// 
//
#include <stdbool.h>                                    // bool
#include <string.h>                                     // strcmp, strlen, memcpy

#include "corAlloc/corAlloc.h"                          // corAlloc
#include "corAlloc/CorAlloc.h"                          // CorAlloc
#include "corTree/CorNode.h"                            // CorNode
#include "corTree/corTreeLookup.h"                      // corTreeLookup

#include "corNgsild/LdVocab.h"                           // LD_VOCAB_SCOPE, LD_VOCAB_NGSILD_NULL
#include "corNgsild/ldScopeMatch.h"                      // Own interface



// -----------------------------------------------------------------------------
//
// ldScopePatternMatch - check if a scope value matches a scope pattern
//
bool ldScopePatternMatch(const char* pattern, const char* value)
{
  if (strcmp(pattern, "/#") == 0)
    return (value[0] != 0);

  const char* p = pattern;
  const char* v = value;

  while (*p != 0 && *v != 0)
  {
    if (p[0] == '/' && p[1] == '#' && p[2] == 0)
    {
      //
      // Multi-level wildcard at end: match the whole hierarchy below the scope given so far.
      // "Below" starts at a scope level boundary — "/Madrid/G/#" covers "/Madrid/G/Gardens"
      // but not "/Madrid/Gardens", which is a different scope, not a scope below "/Madrid/G".
      //
      return (*v == '/');
    }

    if (*p == '+')
    {
      // Single-level wildcard: skip one path segment in value - and a scope level is never empty
      const char* levelStart = v;

      while (*v != 0 && *v != '/')
        v++;

      if (v == levelStart)
        return false;

      p++;
    }
    else
    {
      if (*p != *v)
        return false;
      p++;
      v++;
    }
  }

  // Check for trailing "/#" in pattern (matches the current level too)
  if (p[0] == '/' && p[1] == '#' && p[2] == 0)
    return true;

  return (*p == 0 && *v == 0);
}



// -----------------------------------------------------------------------------
//
// regexAdd - add a piece to the regex, if all of it and the terminating zero fit
//
static bool regexAdd(char* buf, int bufSize, int* lenP, const char* piece, int pieceLen)
{
  if (*lenP + pieceLen >= bufSize)
    return false;

  memcpy(&buf[*lenP], piece, pieceLen);
  *lenP += pieceLen;
  return true;
}



// -----------------------------------------------------------------------------
//
// regexBuild - the regex of a scope pattern, or false if the buffer is too small for it
//
static bool regexBuild(const char* pattern, char* buf, int bufSize, int* lenP)
{
  // Special case: "/#" matches any entity with a non-empty scope
  if (strcmp(pattern, "/#") == 0)
    return regexAdd(buf, bufSize, lenP, ".+", 2);

  if (regexAdd(buf, bufSize, lenP, "^", 1) == false)
    return false;

  for (const char* p = pattern; *p != 0; p++)
  {
    bool ok;

    if (p[0] == '/' && p[1] == '#' && p[2] == 0)                // multi-level wildcard at the end: the level itself plus any children
      return regexAdd(buf, bufSize, lenP, "(/.*)?$", 7);

    if (*p == '+')                                              // single-level wildcard: one path segment
      ok = regexAdd(buf, bufSize, lenP, "[^/]+", 5);
    else if (strchr(".()[]{}\\^$|?*", *p) != NULL)             // regex metacharacters are escaped ('/' is literal)
      ok = regexAdd(buf, bufSize, lenP, "\\", 1) && regexAdd(buf, bufSize, lenP, p, 1);
    else
      ok = regexAdd(buf, bufSize, lenP, p, 1);

    if (ok == false)
      return false;
  }

  return regexAdd(buf, bufSize, lenP, "$", 1);                  // exact match
}



// -----------------------------------------------------------------------------
//
// ldScopeToRegex - convert a scope pattern to a regex string
//
int ldScopeToRegex(const char* pattern, char* buf, int bufSize)
{
  int len = 0;

  if (regexBuild(pattern, buf, bufSize, &len) == true)
  {
    buf[len] = 0;
    return len;
  }

  //
  // Half a regex matches Scopes that the pattern does not: one that matches nothing instead (a character after the end)
  //
  if (bufSize >= 3)
    strcpy(buf, "$.");
  else if (bufSize > 0)
    buf[0] = 0;

  return -1;
}



// -----------------------------------------------------------------------------
//
// scopeValueCanonicalize - give one Scope its implicit leading '/'
//
static void scopeValueCanonicalize(CorNode* valueP, CorAlloc* kaP)
{
  if ((valueP->type != CorString) || (valueP->value.s == NULL) || (valueP->value.s[0] == '/'))
    return;

  if (strcmp(valueP->value.s, LD_VOCAB_NGSILD_NULL) == 0)   // the NGSI-LD Null marks a deleted Scope, it is not one
    return;

  int   len     = strlen(valueP->value.s);
  char* slashed = corAlloc(kaP, len + 2);

  slashed[0] = '/';
  memcpy(&slashed[1], valueP->value.s, len + 1);

  valueP->value.s = slashed;
}



// -----------------------------------------------------------------------------
//
// objectCanonicalize - canonicalize the "scope" member of one Entity/Registration
//
static void objectCanonicalize(CorNode* objectP, CorAlloc* kaP)
{
  if (objectP == NULL || objectP->type != CorObject)
    return;

  CorNode* scopeP = corTreeLookup(objectP, LD_VOCAB_SCOPE);
  if (scopeP == NULL)
    return;

  if (scopeP->type == CorArray)
  {
    for (CorNode* valueP = scopeP->value.head; valueP != NULL; valueP = valueP->next)
      scopeValueCanonicalize(valueP, kaP);
  }
  else
    scopeValueCanonicalize(scopeP, kaP);
}



// -----------------------------------------------------------------------------
//
// ldScopeCanonicalize -
//
void ldScopeCanonicalize(CorNode* treeP, CorAlloc* kaP)
{
  if (treeP == NULL)
    return;

  if (treeP->type == CorObject)
  {
    objectCanonicalize(treeP, kaP);
  }
  else if (treeP->type == CorArray)
  {
    for (CorNode* itemP = treeP->value.head; itemP != NULL; itemP = itemP->next)
      objectCanonicalize(itemP, kaP);
  }
}
