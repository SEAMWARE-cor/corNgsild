#ifndef CORNGSILD_LD_SUB_STATUS_H_
#define CORNGSILD_LD_SUB_STATUS_H_

//
// FILE            LdSubStatus.h
//
// AUTHOR          Ken Zangelin
//
// Copyright 2026 Seamware
// SPDX-License-Identifier: Apache-2.0
//

// -----------------------------------------------------------------------------
//
// LdSubStatus - subscription lifecycle status (TS 104 175 § 5.2.6.5.2)
//
// The wire form is a string ("active"/"paused"/"expired"); the
// cache keeps the enum so status checks in the notification hot paths are
// integer compares, not strcmps.
//
typedef enum LdSubStatus
{
  LdSubStatusActive = 0,
  LdSubStatusPaused,
  LdSubStatusExpired,
  LdSubStatusStopped          // x-ngsiv2-maxFailsLimit reached: isActive false until a PATCH sets it true (not in 175)
} LdSubStatus;

extern LdSubStatus  ldSubStatusFromString(const char* s);
extern const char*  ldSubStatusToString(LdSubStatus status);

#endif
