#ifndef CORNGSILD_LDCHECKATTRIBUTE_H_
#define CORNGSILD_LDCHECKATTRIBUTE_H_

//
// FILE            ldCheckAttribute.h
//
// AUTHOR          Ken Zangelin
//
// Copyright 2026 Seamware
// SPDX-License-Identifier: Apache-2.0
// 
//
#include <stdbool.h>                                     // bool

#include "corAlloc/CorAlloc.h"                         // CorAlloc
#include "corTree/CorNode.h"                            // CorNode
#include "corNgsild/LdAttrType.h"                         // LdAttrType
#include "corNgsild/LdOp.h"                               // LdOp



// -----------------------------------------------------------------------------
//
// ldCheckAttribute -
//
extern bool ldCheckAttribute(CorNode* attrP, LdOp op,
                              LdAttrType attrTypeFromDb,
                              CorAlloc* faP);



// -----------------------------------------------------------------------------
//
// ldCheckAttributeInstances - an Attribute, or a sub-attribute, sent as an array: its instances
//
// At least one, each of them an object that is a valid Attribute, at most one without a datasetId, no
// datasetId twice.
//
extern bool ldCheckAttributeInstances(CorNode* arrayP, LdOp op, LdAttrType attrTypeFromDb, CorAlloc* faP);

#endif  // CORNGSILD_LDCHECKATTRIBUTE_H_
