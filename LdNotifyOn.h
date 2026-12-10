#ifndef CORNGSILD_LD_NOTIFY_ON_H_
#define CORNGSILD_LD_NOTIFY_ON_H_

//
// FILE            LdNotifyOn.h
//
// AUTHOR          Ken Zangelin
//
// Copyright 2026 Seamware
// SPDX-License-Identifier: Apache-2.0
//
#include <string.h>                                    // strcmp



// -----------------------------------------------------------------------------
//
// LdNotifyOn - which updates of an entity notify a subscription (its x-ngsiv2-notifyOn, COR_WITH_NGSIV2_FORMATS)
//
// NGSI-LD notifies every update, a value written again included. NGSIv2's alterationTypes entityChange notifies only
// an update that changed something: "change" - an attribute's value, its type or a sub-attribute (entityChange with
// notifyOnMetadataChange true, NGSIv2's default); "valueChange" - an attribute's value (notifyOnMetadataChange false).
// The times the broker keeps (createdAt, modifiedAt) are no change. An attribute created or deleted is a value change.
//
// Also the level of one change (ldNotifyChangeLevel): the order matters - a change of level L notifies a subscription
// whose notifyOn is at most L.
//
typedef enum LdNotifyOn
{
  LdNotifyOnUpdate = 0,          // absent: every update; as a change's level: nothing changed but the times
  LdNotifyOnChange,              // "change"; as a level: a type or a sub-attribute changed, the value did not
  LdNotifyOnValueChange          // "valueChange"; as a level: the value changed
} LdNotifyOn;



// -----------------------------------------------------------------------------
//
// ldNotifyOnFromString - LdNotifyOnUpdate for anything but "change" and "valueChange"
//
static inline LdNotifyOn ldNotifyOnFromString(const char* s)
{
  if (strcmp(s, "change")      == 0) return LdNotifyOnChange;
  if (strcmp(s, "valueChange") == 0) return LdNotifyOnValueChange;
  return LdNotifyOnUpdate;
}

#endif
