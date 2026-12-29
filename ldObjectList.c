//
// FILE            ldObjectList.c
//
// AUTHOR          Ken Zangelin
//
// Copyright 2026 Seamware
// SPDX-License-Identifier: Apache-2.0
//
#include <stddef.h>                                       // NULL
#include <string.h>                                       // strcmp

#include "corAlloc/CorAlloc.h"                           // CorAlloc
#include "corTree/CorNode.h"                              // CorNode
#include "corTree/corTreeBuilder.h"                       // corTreeObject, corTreeArray, corTreeString, corTreeChildAdd
#include "corTree/corTreeFree.h"                          // corTreeFree
#include "corTree/corTreeLookup.h"                        // corTreeLookup

#include "corNgsild/ldTermId.h"                           // ldTermId, CorTerm*
#include "corNgsild/ldObjectList.h"                       // Own interface



// -----------------------------------------------------------------------------
//
// isDataMember - a member whose value is the user's data, never walked into
//
// A Property's value, a JsonProperty's json, a ListProperty's valueList may hold objects with any
// keys - "objectList" among them - and none of those is the broker's to touch.
//
static bool isDataMember(CorNode* nodeP)
{
  CorTerm t = ldTermId(nodeP);

  return (t == CorTermValue) || (t == CorTermJson) || (t == CorTermValueList) || (t == CorTermLanguageMap) || (t == CorTermVocab);
}



// -----------------------------------------------------------------------------
//
// itemUri - the URI of an objectList item {"object": <URI>}, NULL if the item is not of that form
//
static CorNode* itemUri(CorNode* itemP)
{
  if (itemP->type != CorObject)
    return NULL;

  CorNode* memberP = itemP->value.head;

  if ((memberP == NULL) || (memberP->next != NULL))     // exactly one member
    return NULL;

  if ((ldTermId(memberP) != CorTermObject) || (memberP->type != CorString))
    return NULL;

  return memberP;
}



// -----------------------------------------------------------------------------
//
// ldObjectListUnwrap -
//
void ldObjectListUnwrap(CorNode* listP)
{
  if ((listP == NULL) || (listP->type != CorArray))
    return;

  for (CorNode* itemP = listP->value.head; itemP != NULL; itemP = itemP->next)
  {
    CorNode* uriP = itemUri(itemP);

    if (uriP != NULL)
    {
      itemP->type    = CorString;
      itemP->value.s = uriP->value.s;
    }
  }
}



// -----------------------------------------------------------------------------
//
// nullListReduce - a list of the one element "urn:ngsi-ld:null" is the NGSI-LD Null
//
static void nullListReduce(CorNode* listP)
{
  CorNode* onlyP = listP->value.head;

  if ((onlyP == NULL) || (onlyP->next != NULL) || (onlyP->type != CorString))
    return;

  if (strcmp(onlyP->value.s, "urn:ngsi-ld:null") != 0)
    return;

  listP->type    = CorString;
  listP->value.s = onlyP->value.s;
}



// -----------------------------------------------------------------------------
//
// ownMembers - are the members of this object an Attribute's, so that value, json, objectList, ... are what they say?
//
// In an entity a member of such a name is an Attribute like any other. inAttr: the object is below a member of
// the tree, and so no entity - at the top of the tree it is one if it has an "id".
//
static bool ownMembers(CorNode* objectP, bool inAttr)
{
  return (inAttr == true) || (corTreeLookup(objectP, "id") == NULL);
}



// -----------------------------------------------------------------------------
//
// inputReduce -
//
static void inputReduce(CorNode* treeP, bool inAttr)          // treeP: an object or an array
{
  for (CorNode* childP = treeP->value.head; childP != NULL; childP = childP->next)
  {
    if (childP->name != NULL)
    {
      CorTerm t       = ldTermId(childP);
      bool    objList = (t == CorTermObjectList) && (childP->type == CorArray);
      bool    valList = (t == CorTermValueList)  && (childP->type == CorArray);

      if ((objList || valList || isDataMember(childP)) && ownMembers(treeP, inAttr))
      {
        if (objList)
          ldObjectListUnwrap(childP);
        if (objList || valList)
          nullListReduce(childP);
        continue;
      }
    }

    if ((childP->type == CorObject) || (childP->type == CorArray))
      inputReduce(childP, inAttr || (childP->name != NULL));
  }
}



// -----------------------------------------------------------------------------
//
// ldListInputReduce -
//
void ldListInputReduce(CorNode* treeP)
{
  if ((treeP != NULL) && ((treeP->type == CorObject) || (treeP->type == CorArray)))
    inputReduce(treeP, false);
}



// -----------------------------------------------------------------------------
//
// replaceNode - a new node in the place of another, prevP the one before it (NULL: it is the first)
//
// A string of the tree heap is too small to become a container where it is (CorNode.h).
//
static void replaceNode(CorNode* containerP, CorNode* prevP, CorNode* oldP, CorNode* newP, CorAlloc* allocP)
{
  newP->next = oldP->next;

  if (prevP == NULL)
    containerP->value.head = newP;
  else
    prevP->next = newP;

  if (containerP->value.tail == oldP)
    containerP->value.tail = newP;

  if (allocP == NULL)
    corTreeFree(oldP);
}



// -----------------------------------------------------------------------------
//
// outputWrap -
//
static void outputWrap(CorNode* treeP, CorAlloc* allocP, bool inAttr)          // treeP: an object or an array
{
  CorNode* prevP = NULL;
  CorNode* nextP;
  for (CorNode* childP = treeP->value.head; childP != NULL; prevP = childP, childP = nextP)
  {
    nextP = childP->next;

    if (childP->name != NULL)
    {
      CorTerm t       = ldTermId(childP);
      bool    objList = (t == CorTermObjectList) || (t == CorTermPreviousObjectList);
      bool    valList = (t == CorTermValueList)  || (t == CorTermPreviousValueList);

      if ((objList || valList || isDataMember(childP)) && ownMembers(treeP, inAttr))
      {
        // the NGSI-LD Null of a deleted list: a list, as the member always is - ["urn:ngsi-ld:null"]
        if ((objList || valList) && (childP->type == CorString) && (strcmp(childP->value.s, "urn:ngsi-ld:null") == 0))
        {
          CorNode* listP = corTreeArray(allocP, childP->name);

          corTreeChildAdd(listP, corTreeString(allocP, NULL, childP->value.s));
          replaceNode(treeP, prevP, childP, listP, allocP);
          childP = listP;
        }
        else if (objList && (childP->type == CorArray))
        {
          CorNode* itemPrevP = NULL;

          for (CorNode* itemP = childP->value.head; itemP != NULL; itemPrevP = itemP, itemP = itemP->next)
          {
            if (itemP->type != CorString)
              continue;
            if (strcmp(itemP->value.s, "urn:ngsi-ld:null") == 0)   // the Null, not a target object
              continue;

            CorNode* objectP = corTreeObject(allocP, NULL);

            corTreeChildAdd(objectP, corTreeString(allocP, "object", itemP->value.s));
            replaceNode(childP, itemPrevP, itemP, objectP, allocP);
            itemP = objectP;
          }
        }
        continue;
      }
    }

    if ((childP->type == CorObject) || (childP->type == CorArray))
      outputWrap(childP, allocP, inAttr || (childP->name != NULL));
  }
}



// -----------------------------------------------------------------------------
//
// ldObjectListWrap -
//
void ldObjectListWrap(CorNode* treeP, CorAlloc* allocP)
{
  if ((treeP != NULL) && ((treeP->type == CorObject) || (treeP->type == CorArray)))
    outputWrap(treeP, allocP, false);
}
