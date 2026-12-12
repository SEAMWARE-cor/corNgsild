#ifndef CORNGSILD_LD_NOTIFY_ENTITY_READ_H_
#define CORNGSILD_LD_NOTIFY_ENTITY_READ_H_

//
// FILE            ldNotifyEntityRead.h
//
// AUTHOR          Ken Zangelin
//
// Copyright 2026 Seamware
// SPDX-License-Identifier: Apache-2.0
//
// Another entity, read while a notification is built - for a notification whose content depends on entities other
// than the one notified (NGSIv2's contextReferences, rendered by the NGSIv2 API plugin). The library has no store
// access: the broker registers the read (an entity by id, local, from a tenant, in storage shape) at startup.
//
#include "corTree/CorNode.h"                           // CorNode



// -----------------------------------------------------------------------------
//
// LdNotifyEntityReadFunc - the broker's read: the entity with that id in the tenant (Tenant*), storage shape, NULL
// if there is none
//
typedef CorNode* (*LdNotifyEntityReadFunc)(void* tenantP, const char* entityId, void* allocP);



// -----------------------------------------------------------------------------
//
// ldNotifyEntityReadSet - register the broker's read (startup)
//
extern void ldNotifyEntityReadSet(LdNotifyEntityReadFunc fn);



// -----------------------------------------------------------------------------
//
// ldNotifyEntityRead - the entity with that id, in the tenant of the notification being built, as a notification has
// its entities before a format is applied: normalized, the names expanded, no system attributes. NULL if there is
// none, or no read is registered.
//
extern CorNode* ldNotifyEntityRead(const char* entityId);

#endif  // CORNGSILD_LD_NOTIFY_ENTITY_READ_H_
