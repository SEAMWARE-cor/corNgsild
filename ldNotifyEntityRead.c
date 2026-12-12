//
// FILE            ldNotifyEntityRead.c
//
// AUTHOR          Ken Zangelin
//
// Copyright 2026 Seamware
// SPDX-License-Identifier: Apache-2.0
//
#include <stddef.h>                                       // NULL

#include "corRest/CorRestState.h"                         // corRest

#include "corNgsild/CorNgsild.h"                          // corNgsild
#include "corNgsild/ldEntityToApi.h"                      // ldEntityToApi
#include "corNgsild/ldStripSysAttrs.h"                    // ldStripSysAttrs
#include "corNgsild/ldNotifyEntityRead.h"                 // Own interface



static LdNotifyEntityReadFunc readFn = NULL;



// -----------------------------------------------------------------------------
//
// ldNotifyEntityReadSet -
//
void ldNotifyEntityReadSet(LdNotifyEntityReadFunc fn)
{
  readFn = fn;
}



// -----------------------------------------------------------------------------
//
// ldNotifyEntityRead -
//
CorNode* ldNotifyEntityRead(const char* entityId)
{
  if ((readFn == NULL) || (entityId == NULL) || (*entityId == 0))
    return NULL;

  CorNode* entityP = readFn(corNgsild.tenantP, entityId, &corRest.kalloc);

  if (entityP == NULL)
    return NULL;

  ldEntityToApi(entityP, &corRest.kalloc);
  ldStripSysAttrs(entityP);

  return entityP;
}
