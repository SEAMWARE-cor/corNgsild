//
// FILE            LdFormat.h
//
// AUTHOR          Ken Zangelin
//
// Copyright 2026 Seamware
// SPDX-License-Identifier: Apache-2.0
// 
//
#ifndef LD_FORMAT_H
#define LD_FORMAT_H



// -----------------------------------------------------------------------------
//
// LdFormat -
//
typedef enum LdFormat
{
  LdFormatUnset = -1,   // "not yet determined" — e.g. tell ldSubCacheItemAdd to derive it from the tree
  LdFormatNone = 0,
  LdFormatNormalized,
  LdFormatConcise,
  LdFormatSimplified,
  LdFormatTemporalValues,
  LdFormatAggregatedValues,

  // A subscription's notification as NGSIv2 notifies (notification.format x-ngsiv2-<attrsFormat>): rendered by the
  // NGSIv2 API plugin (ldNotifyV2Hook, ldNotifyV2.h), in NGSIv2's attrsFormat of the same name
  LdFormatV2Normalized,
  LdFormatV2SimplifiedNormalized,
  LdFormatV2KeyValues,
  LdFormatV2SimplifiedKeyValues,
  LdFormatV2Values
} LdFormat;

#endif
