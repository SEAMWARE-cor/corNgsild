//
// FILE            ldStripSysAttrs.c
//
// AUTHOR          Ken Zangelin
//
// Copyright 2026 Seamware
// SPDX-License-Identifier: Apache-2.0
// 
//
#include <stdbool.h>                                     // bool
#include <string.h>                                    // strcmp

#include "corTree/CorNode.h"                          // CorNode
#include "corTree/corTreeBuilder.h"                   // corTreeChildRemove
#include "corTree/corTreeLookup.h"                    // corTreeLookup
#include "corNgsild/ldTermClass.h"                    // ldTermClass, LD_TC_*
#include "corNgsild/ldTermId.h"                       // ldTermId
#include "corNgsild/LdVocab.h"                          // LD_VOCAB_*
#include "corNgsild/LdAttrType.h"                       // LdAttrNone
#include "corNgsild/ldTypes.h"                          // ldAttrTypeFromString

#include "corNgsild/ldStripSysAttrs.h"                  // Own interface



// -----------------------------------------------------------------------------
//
// isSysAttr -
//
static bool isSysAttr(CorNode* nodeP)
{
  return (ldTermClass[ldTermId(nodeP)] & LD_TC_SYS_ATTR) != 0;
}



// -----------------------------------------------------------------------------
//
// isValueKey - value keys should NOT be recursed into
//
static bool isValueKey(CorNode* nodeP)
{
  return (ldTermClass[ldTermId(nodeP)] & LD_TC_VALUE_KEY) != 0;
}



// -----------------------------------------------------------------------------
//
// stripObject - remove createdAt/modifiedAt, recurse into attributes and sub-attributes only
//
// Not from the instances of a temporal entity's expiresAtHistory (the history of its expiresAt): expiresAt is the
// user's, no system attribute, and its history is answered whole, sysAttrs or not.
//
// inAttr: objectP is an attribute (or an instance of one) - a member named as a value key (value, json, vocab, ...)
// is its value, whose own members are the user's and are not touched. In an entity a member of such a name is an
// attribute like any other, and is stripped as one.
//
static void stripObject(CorNode* objectP, bool inAttr)
{
  if (objectP == NULL || objectP->type != CorObject)
    return;

  CorNode* childP = objectP->value.head;

  while (childP != NULL)
  {
    CorNode* nextP = childP->next;

    if (childP->name != NULL && isSysAttr(childP))
      corTreeChildRemove(objectP, childP);
    else if (childP->type == CorObject && childP->name != NULL && ((inAttr == false) || !isValueKey(childP)))
      stripObject(childP, true);
    else if ((childP->type == CorArray) && (childP->name != NULL) && ((inAttr == true) ? !isValueKey(childP) : (strcmp(childP->name, "expiresAtHistory") != 0)))
    {
      for (CorNode* itemP = childP->value.head; itemP != NULL; itemP = itemP->next)
        stripObject(itemP, true);
    }

    childP = nextP;
  }
}



// -----------------------------------------------------------------------------
//
// isAttribute - is a tree's top object an attribute (an attribute's body: no id, an attribute type) - not an entity
//
static bool isAttribute(CorNode* objectP)
{
  if ((objectP->type != CorObject) || (corTreeLookup(objectP, "id") != NULL))
    return false;

  CorNode* typeP = corTreeLookup(objectP, "type");

  return (typeP != NULL) && (typeP->type == CorString) && (ldAttrTypeFromString(typeP->value.s) != LdAttrNone);
}



// -----------------------------------------------------------------------------
//
// ldStripSysAttrs -
//
void ldStripSysAttrs(CorNode* treeP)
{
  if (treeP == NULL)
    return;

  if (treeP->type == CorObject)
  {
    stripObject(treeP, isAttribute(treeP));
  }
  else if (treeP->type == CorArray)
  {
    for (CorNode* itemP = treeP->value.head; itemP != NULL; itemP = itemP->next)
      stripObject(itemP, isAttribute(itemP));                // entities - or the instances of an attribute
  }
}
