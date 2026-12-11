#ifndef CORNGSILD_LDCSRTEMPORALMATCH_H_
#define CORNGSILD_LDCSRTEMPORALMATCH_H_

//
// FILE            ldCsrTemporalMatch.h
//
// AUTHOR          Ken Zangelin
//
// Copyright 2026 Seamware
// SPDX-License-Identifier: Apache-2.0
//
#include <stdbool.h>                                    // bool
#include <stdint.h>                                     // uint64_t

#include "corTree/CorNode.h"                            // CorNode



// -----------------------------------------------------------------------------
//
// ldCsrTemporalMatch - does a Context Source Registration match a temporal query (§ 5.10.2.4)?
//
// timeproperty picks the registration's interval: observedAt (or NULL) its observationInterval; createdAt,
// modifiedAt, deletedAt its managementInterval. A registration without that interval does not match. The interval
// overlaps the query's time range: before timeAt - it starts at or before timeAt; after timeAt - it ends at or after
// timeAt (an interval with no endAt is open); between - it overlaps [timeAt, endTimeAt].
//
// Discovery (GET /csourceRegistrations with timerel) and a Context Source Registration Subscription's temporalQ.
//
extern bool ldCsrTemporalMatch(CorNode* regTree, const char* timerel, const char* timeproperty, uint64_t timeAtNs, uint64_t endTimeAtNs);

#endif  // CORNGSILD_LDCSRTEMPORALMATCH_H_
