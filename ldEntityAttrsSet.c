//
// FILE            ldEntityAttrsSet.c
//
// AUTHOR          Ken Zangelin
//
// Copyright 2026 Seamware
// SPDX-License-Identifier: Apache-2.0
//

#include <string.h>                                   // strcmp

#include "corAlloc/CorAlloc.h"                        // CorAlloc
#include "corTree/CorNode.h"                          // CorNode
#include "corTree/corTreeBuilder.h"                   // corTreeObject, corTreeString, corTreeInteger, corTreeChildAdd, corTreeChildRemove
#include "corTree/corTreeLookup.h"                    // corTreeLookup
#include "corTree/corTreeClone.h"                     // corTreeClone
#include "corTree/corTreeFree.h"                      // corTreeFree
#include "corTree/corTreeChildPrepend.h"               // corTreeChildPrepend
#include "corRest/corRest.h"                            // corRest (request-scoped allocator for the report)

#include "corNgsild/LdVocab.h"                         // LD_VOCAB_*
#include "corNgsild/ldEntityAttrsSet.h"                // Own interface
#include "corNgsild/ldIsEntityKeyword.h"               // ldIsNotAttributeName
#include "corNgsild/ldTermId.h"                        // ldTermId, CorTerm*
#include "corNgsild/ldTypes.h"                         // ldAttrTypeToString
#include "corNgsild/LdAttrType.h"                      // LdAttrType



// -----------------------------------------------------------------------------
//
// removeChild - unlink a node from its container and, when the target lives on
// the malloc heap (allocP == NULL, e.g. the in-memory store), free it. On a
// request arena (allocP != NULL, e.g. mongoc) the arena reclaims it, so freeing
// would be wrong. The node must not be referenced elsewhere — every call site
// here replaces it wholesale (report entries hold separate clones).
//
static void removeChild(CorNode* container, CorNode* node, CorAlloc* allocP)
{
  corTreeChildRemove(container, node);
  if (allocP == NULL)
    corTreeFree(node);
}



// -----------------------------------------------------------------------------
//
// Inherited system timestamps - a store may keep an object's createdAt / modifiedAt only where it differs
// from the entity's createdAt, and mark an object whose time it left out: CorNode flag 0x04 (createdAt
// inherited) / 0x08 (modifiedAt inherited) - corDB's corDbSysTimes.h. A store that keeps every time never
// sets them.
//
// The same store may keep an attribute's type in the node instead of a "type" member (CorNode.kind, an
// LdAttrType - corDB in RAM).
//
// withInheritedTimes - a copy (the report's preValue) with every inherited time and every attribute type in
// place, unmarked
//
static void withInheritedTimes(CorNode* nodeP, long long entityCreatedAt)
{
  if ((nodeP->type != CorObject) && (nodeP->type != CorArray))
    return;

  for (CorNode* mP = nodeP->value.head; mP != NULL; mP = mP->next)
    withInheritedTimes(mP, entityCreatedAt);

  if ((nodeP->kind >= LdAttrProperty) && (nodeP->kind <= LdAttrTemporalProperty))
  {
    CorNode* typeP = corTreeString(corRest.kallocP, "type", ldAttrTypeToString((LdAttrType) nodeP->kind));

    typeP->termId = CorTermType;
    corTreeChildPrepend(nodeP, typeP);               // first, where it was
    nodeP->kind = 0;
  }

  if ((nodeP->flags & 0x04) != 0)
    corTreeChildAdd(nodeP, corTreeInteger(corRest.kallocP, LD_VOCAB_CREATED_AT, entityCreatedAt));
  if ((nodeP->flags & 0x08) != 0)
    corTreeChildAdd(nodeP, corTreeInteger(corRest.kallocP, LD_VOCAB_MODIFIED_AT, entityCreatedAt));

  nodeP->flags &= ~0x0C;
}



// -----------------------------------------------------------------------------
//
// preValueOf - the report's copy of an Attribute before the write - every time in place
//
static CorNode* preValueOf(CorNode* target, CorNode* tAttrP)
{
  CorNode* preP = corTreeClone(corRest.kallocP, tAttrP);

  if (preP != NULL)
  {
    CorNode*  cP              = corTreeLookup(target, LD_VOCAB_CREATED_AT);
    long long entityCreatedAt = ((cP != NULL) && (cP->type == CorInt)) ? cP->value.i : 0;

    withInheritedTimes(preP, entityCreatedAt);
  }

  return preP;
}



// -----------------------------------------------------------------------------
//
// isNgsildNull - true if node is the "urn:ngsi-ld:null" delete-marker string
//
static inline bool isNgsildNull(const CorNode* nodeP)
{
  return (nodeP != NULL &&
          nodeP->type == CorString &&
          strcmp(nodeP->value.s, LD_VOCAB_NGSILD_NULL) == 0);
}



// -----------------------------------------------------------------------------
//
// bumpModifiedAt - set modifiedAt on an object (replace in-place or add)
//
static void bumpModifiedAt(CorNode* objP, uint64_t ts, CorAlloc* allocP)
{
  if (objP == NULL || objP->type != CorObject)
    return;

  CorNode* mP = corTreeLookup(objP, LD_VOCAB_MODIFIED_AT);
  if (mP != NULL)
  {
    mP->type    = CorInt;
    mP->value.i = (long long) ts;
    return;
  }
  corTreeChildAdd(objP, corTreeInteger(allocP, LD_VOCAB_MODIFIED_AT, (long long) ts));
}



// -----------------------------------------------------------------------------
//
// stampCreatedAtIfMissing -
//
static void stampCreatedAtIfMissing(CorNode* objP, uint64_t ts, CorAlloc* allocP)
{
  if (objP == NULL || objP->type != CorObject)
    return;

  if (corTreeLookup(objP, LD_VOCAB_CREATED_AT) == NULL)
    corTreeChildAdd(objP, corTreeInteger(allocP, LD_VOCAB_CREATED_AT, (long long) ts));
}



// -----------------------------------------------------------------------------
//
// addReportEntry - append one per-attr change record
//
// Matches LdMergeReport's shape (used by subscription matcher): each
// record is a CorObject with "attr", "reason", and optional "preValue".
// Report nodes live on the request-scoped allocator (corRest.kallocP).
//
static void addReportEntry(LdMergeReport* reportP, const char* attrName,
                           const char* reason, CorNode* preValue)
{
  if (reportP == NULL)
    return;

  if (reportP->changes == NULL)
    reportP->changes = corTreeArray(corRest.kallocP, "changes");

  CorNode* entry = corTreeObject(corRest.kallocP, NULL);
  corTreeChildAdd(entry, corTreeString(corRest.kallocP, "attr", attrName));
  corTreeChildAdd(entry, corTreeString(corRest.kallocP, "reason", reason));
  if (preValue != NULL)
  {
    CorNode* clone = corTreeClone(corRest.kallocP, preValue);
    ldNodeRename(clone, (char*) "preValue");
    corTreeChildAdd(entry, clone);
  }
  corTreeChildAdd(reportP->changes, entry);
}



// -----------------------------------------------------------------------------
//
// stringsAdd - the strings of a node (a String, or an array of them) that arrayP does not have yet, at its end
//
static void stringsAdd(CorNode* arrayP, CorNode* fromP, CorAlloc* allocP)
{
  CorNode* itemP = (fromP->type == CorArray) ? fromP->value.head : fromP;

  while (itemP != NULL)
  {
    bool present = (itemP->type != CorString);

    for (CorNode* p = arrayP->value.head; (p != NULL) && (present == false); p = p->next)
      present = (strcmp(p->value.s, itemP->value.s) == 0);

    if (present == false)
      corTreeChildAdd(arrayP, corTreeString(allocP, NULL, itemP->value.s));

    itemP = (fromP->type == CorArray) ? itemP->next : NULL;
  }
}



// -----------------------------------------------------------------------------
//
// stringsUnion - the union of a member of the target and one of the fragment: a String or an array of Strings, each
//
// One string is a String, not an array of one (§ 5.2.7 for scope). A target without the member gets a copy of the
// fragment's.
//
static void stringsUnion(CorNode* target, const char* name, CorNode* fragP, CorAlloc* allocP)
{
  CorNode* targetMemberP = corTreeLookup(target, name);

  if (targetMemberP == NULL)
  {
    CorNode* cloneP = corTreeClone(allocP, fragP);

    ldNodeRename(cloneP, (char*) name);
    corTreeChildAdd(target, cloneP);
    return;
  }

  CorNode* arrayP = corTreeArray(allocP, name);

  stringsAdd(arrayP, targetMemberP, allocP);
  stringsAdd(arrayP, fragP, allocP);
  removeChild(target, targetMemberP, allocP);

  CorNode* firstP = arrayP->value.head;
  if ((firstP != NULL) && (firstP->next == NULL))
  {
    corTreeChildAdd(target, corTreeString(allocP, name, firstP->value.s));
    if (allocP == NULL)          // a malloc'd tree (the store's own): the array is not part of it
      corTreeFree(arrayP);
  }
  else
    corTreeChildAdd(target, arrayP);
}



// -----------------------------------------------------------------------------
//
// applyExpiresAt - replace the target's expiresAt, or delete it on the NGSI-LD Null
//
// The fragment carries what ldApiEntityToDbModel left: the epoch-nanosecond integer of the
// DB model, or the NGSI-LD Null string it deliberately does not convert. Either way this is
// an Entity member, not an Attribute - it never grows dataset-keyed instances.
//
static void applyExpiresAt(CorNode* target, CorNode* fragExpiresAt, CorAlloc* allocP)
{
  if (fragExpiresAt == NULL)
    return;

  CorNode* tExpiresAt = corTreeLookup(target, LD_VOCAB_EXPIRES_AT);

  if (isNgsildNull(fragExpiresAt))
  {
    if (tExpiresAt != NULL)
      removeChild(target, tExpiresAt, allocP);

    return;
  }

  CorNode* cloneP = corTreeClone(allocP, fragExpiresAt);

  ldNodeRename(cloneP, (char*) LD_VOCAB_EXPIRES_AT);

  if (tExpiresAt != NULL)
    removeChild(target, tExpiresAt, allocP);

  corTreeChildAdd(target, cloneP);
}



// -----------------------------------------------------------------------------
//
// applyScope - replace or union fragment's scope into target's scope
//
static void applyScope(CorNode* target, CorNode* fragScope, bool overwrite, CorAlloc* allocP)
{
  if (fragScope == NULL)
    return;

  CorNode* tScope = corTreeLookup(target, LD_VOCAB_SCOPE);

  //
  // § 5.4.1 — a member whose value is the NGSI-LD Null is removed from the target, and § 10.2.7.4
  // has scope among the Entity members that can be deleted. Removing it is the point: storing the
  // marker would leave the Entity in a Scope that is not a Scope.
  //
  if ((fragScope->type == CorString) && (strcmp(fragScope->value.s, LD_VOCAB_NGSILD_NULL) == 0))
  {
    if (tScope != NULL)
      removeChild(target, tScope, allocP);

    return;
  }

  if (overwrite && (tScope != NULL))
    removeChild(target, tScope, allocP);

  stringsUnion(target, LD_VOCAB_SCOPE, fragScope, allocP);
}



// -----------------------------------------------------------------------------
//
// ldEntityAttrsSet -
//
void ldEntityAttrsSet(CorNode* target, CorNode* fragment,
                      bool overwriteScope, uint64_t ts,
                      LdMergeReport* reportP, CorAlloc* targetAllocP)
{
  if (target == NULL || fragment == NULL || fragment->type != CorObject)
    return;

  bool anyChange = false;

  //
  // First pass: handle top-level keywords (type, scope). id is not
  // copied over — entity id is immutable on append.
  //
  for (CorNode* fP = fragment->value.head; fP != NULL; fP = fP->next)
  {
    if (fP->name == NULL)
      continue;
    if (ldTermId(fP) == CorTermType)
    {
      stringsUnion(target, "type", fP, targetAllocP);
      anyChange = true;
      // Signal the entity-level type change to the DB plugin via the
      // merge report so the surgical $set picks it up. Without this,
      // a fragment carrying ONLY ?type= (no attrs) wouldn't trigger
      // hasSet, and the in-memory union wouldn't persist (ETSI 011_06_*).
      addReportEntry(reportP, "type", "entityModified", NULL);
    }
    else if (ldTermId(fP) == CorTermScope)
    {
      applyScope(target, fP, overwriteScope, targetAllocP);
      anyChange = true;
      addReportEntry(reportP, LD_VOCAB_SCOPE, "entityModified", NULL);
    }
    else if (ldTermId(fP) == CorTermExpiresAt)
    {
      //
      // An Entity member like the two above, and reported the same way - a fragment carrying
      // nothing else has to reach the database too. Deleting it is reported as a deletion:
      // that is the only reason a driver unsets rather than sets.
      //
      applyExpiresAt(target, fP, targetAllocP);
      anyChange = true;
      addReportEntry(reportP, LD_VOCAB_EXPIRES_AT,
                     (corTreeLookup(target, LD_VOCAB_EXPIRES_AT) == NULL) ? "attributeDeleted" : "entityModified",
                     NULL);
    }
  }

  //
  // Second pass: top-level attributes (anything not a keyword).
  //
  for (CorNode* fAttrP = fragment->value.head; fAttrP != NULL; fAttrP = fAttrP->next)
  {
    // type, scope and expiresAt were handled in the first pass - and are Entity members anyway
    if (ldIsNotAttribute(fAttrP))
      continue;

    //
    // Top-level null-marker → delete the whole attr. Used by PATCH /attrs
    // and PATCH /{id} (merge). Append's validator rejects nulls upfront,
    // so this branch never fires for Append callers.
    //
    if (isNgsildNull(fAttrP))
    {
      CorNode* tAttrP = corTreeLookup(target, fAttrP->name);
      if (tAttrP != NULL)
      {
        CorNode* preClone = (reportP != NULL) ? preValueOf(target, tAttrP) : NULL;
        removeChild(target, tAttrP, targetAllocP);
        addReportEntry(reportP, fAttrP->name, "attributeDeleted", preClone);
        anyChange = true;
      }
      continue;
    }

    if (fAttrP->type != CorObject)                 continue;

    CorNode* tAttrP = corTreeLookup(target, fAttrP->name);

    if (tAttrP == NULL)
    {
      //
      // New attribute — clone the wrapper with all its dsKey instances.
      // Stamp createdAt/modifiedAt on every instance.
      // An instance that is the NGSI-LD Null has nothing to remove here.
      //
      CorNode* newP = NULL;
      for (CorNode* instP = fAttrP->value.head; instP != NULL; instP = instP->next)
      {
        if ((instP->type != CorObject) || ldFragmentInstanceNull(instP))
          continue;

        if (newP == NULL)
        {
          newP = corTreeObject(targetAllocP, fAttrP->name);
          newP->termId = fAttrP->termId;
        }

        CorNode* cloneP = ldFragmentInstanceClone(instP, targetAllocP);
        stampCreatedAtIfMissing(cloneP, ts, targetAllocP);
        bumpModifiedAt(cloneP, ts, targetAllocP);
        corTreeChildAdd(newP, cloneP);
      }

      if (newP != NULL)
      {
        corTreeChildAdd(target, newP);
        addReportEntry(reportP, fAttrP->name, "attributeCreated", NULL);
        anyChange = true;
      }
      continue;
    }

    //
    // Existing attribute — set or append per dsKey instance.
    //
    bool     changed  = false;
    CorNode* preClone = NULL;
    if (reportP != NULL)
      preClone = preValueOf(target, tAttrP);

    CorNode* fInstP = fAttrP->value.head;
    while (fInstP != NULL)
    {
      CorNode* nextInst = fInstP->next;
      if (fInstP->type != CorObject)
      {
        fInstP = nextInst;
        continue;
      }

      CorNode* tInstP = corTreeLookup(tAttrP, fInstP->name);

      //
      // Instance-level null-marker (§ 10.2.3.4 Update Attributes): the
      // primary value member of an instance set to "urn:ngsi-ld:null"
      // means delete that dsKey from the target.
      //
      // After ldApiEntityToDbModel the primary member is always renamed
      // to "value" (Property.value, Relationship.object,
      // LanguageProperty.languageMap → all "value"), so the check is
      // simple. If the wrapper ends up with zero instances, the loop
      // tail re-classifies the report entry from attributeModified to
      // attributeDeleted so subscriptions with notificationTrigger
      // ["attributeDeleted"] match (ETSI 046_22_*).
      //
      if (ldFragmentInstanceNull(fInstP))
      {
        if (tInstP != NULL)
        {
          removeChild(tAttrP, tInstP, targetAllocP);
          changed = true;
        }
        fInstP = nextInst;
        continue;
      }

      changed = true;

      if (tInstP == NULL)
      {
        // Add this dsKey instance
        CorNode* clone = ldFragmentInstanceClone(fInstP, targetAllocP);
        stampCreatedAtIfMissing(clone, ts, targetAllocP);
        bumpModifiedAt(clone, ts, targetAllocP);
        corTreeChildAdd(tAttrP, clone);
      }
      else
      {
        // Replace instance preserving createdAt - an inherited one stays inherited (0x04, see above)
        CorNode* oldCreatedAt = corTreeLookup(tInstP, LD_VOCAB_CREATED_AT);
        bool      inherited   = (oldCreatedAt == NULL) && ((tInstP->flags & 0x04) != 0);
        long long createdAtNs = (oldCreatedAt != NULL && oldCreatedAt->type == CorInt)
                                ? oldCreatedAt->value.i
                                : (long long) ts;

        CorNode* newInst = ldFragmentInstanceClone(fInstP, targetAllocP);
        // Make sure newInst has createdAt (from old) and modifiedAt=ts
        CorNode* nCreated = corTreeLookup(newInst, LD_VOCAB_CREATED_AT);
        if (inherited == true)
        {
          if (nCreated != NULL)
            removeChild(newInst, nCreated, targetAllocP);
          newInst->flags |= 0x04;
        }
        else if (nCreated != NULL)
        {
          nCreated->type    = CorInt;
          nCreated->value.i = createdAtNs;
        }
        else
        {
          corTreeChildAdd(newInst, corTreeInteger(targetAllocP, LD_VOCAB_CREATED_AT, createdAtNs));
        }
        bumpModifiedAt(newInst, ts, targetAllocP);

        // Swap: remove old, add new (keeps the name key)
        removeChild(tAttrP, tInstP, targetAllocP);
        corTreeChildAdd(tAttrP, newInst);
      }

      fInstP = nextInst;
    }

    if (changed == false)       // only the NGSI-LD Null of instances that are not there
      continue;

    // The attr wrapper (dsKey-keyed map) holds no timestamps — only
    // individual instances do, which were stamped above. If every
    // instance was null'd away, the attribute itself is gone — drop
    // the empty wrapper from the target and report attributeDeleted.
    if (tAttrP->value.head == NULL)
    {
      removeChild(target, tAttrP, targetAllocP);
      addReportEntry(reportP, fAttrP->name, "attributeDeleted", preClone);
    }
    else
    {
      addReportEntry(reportP, fAttrP->name, "attributeModified", preClone);
    }
    anyChange = true;
  }

  if (anyChange)
    bumpModifiedAt(target, ts, targetAllocP);
}
