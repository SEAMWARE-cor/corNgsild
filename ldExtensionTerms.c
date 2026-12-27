//
// FILE            ldExtensionTerms.c
//
// AUTHOR          Ken Zangelin
//
// Copyright 2026 Seamware
// SPDX-License-Identifier: Apache-2.0
//
#include <stdbool.h>                                     // bool
#include <stddef.h>                                      // NULL

#include "corAlloc/CorAlloc.h"                           // CorAlloc
#include "corJsonld/corLdInit.h"                         // CorLdCoreTerm, corLdCoreTermsAdd
#include "corNgsild/CorNgsild.h"                         // ldTemporalProperty
#include "corNgsild/ldExtensionTerms.h"                  // Own interface



// -----------------------------------------------------------------------------
//
// extensionTermV - the terms of coraine's NGSI-LD extensions (each with a CorTerm id, CorTerm.h)
//
// ⚠ A core term overrides every other context, so its name is taken from every vocabulary a client
// may load: names absent from the well-known ones (Smart Data Models, schema.org, SOSA/SSN, SAREF).
//
static const CorLdCoreTerm extensionTermV[] =
{
  { "langProperties",  NULL },   // spec-doubts #134 - a q [..] under these attributes is a language tag
  { "oneshot",         NULL },   // a Subscription that notifies once, then is paused (LdSubCacheItem.oneshot)
#if COR_WITH_NGSIV2_FORMATS
  { "x-ngsiv2-httpCustom", "@json" },   // ldNotifyV2.h - an NGSIv2 custom notification's template, verbatim
  { "x-ngsiv2-typePattern", NULL },     // ldEntityMatchTypePattern - an entities[] item's regular expression on the type
  { "x-ngsiv2-notifyOn", NULL },        // LdNotifyOn - which updates notify: "change", "valueChange"
  { "x-ngsiv2-onlyChangedAttrs", NULL },  // notification: only the attributes the triggering update wrote
  { "x-ngsiv2-maxFailsLimit", NULL },   // failed notifications in a row that stop the subscription (status "stopped")
  { "x-ngsiv2-covered", NULL },         // notification, NGSIv2 formats: the attributes of notification.attributes the entity has not, null
  { "x-ngsiv2-metadata", NULL },        // notification, NGSIv2 formats: the metadata shown (LdSubCacheItem.v2MetadataV)
  { "x-ngsiv2-mqttCustom", "@json" },   // ldNotifyV2.h - an NGSIv2 custom notification over MQTT: topic, payload templates
  { "x-ngsiv2-kafkaCustom", "@json" },  // ldNotifyV2.h - an NGSIv2 custom notification over Kafka: topic, headers, payload templates
  { "x-ngsiv2-jexlExpression", NULL },  // ldNotifyV2.h - a JEXL condition: an entity notifies only if it is true for it
#endif
  { NULL,                     NULL       }
};



// -----------------------------------------------------------------------------
//
// ldExtensionTermsAdd -
//
int ldExtensionTermsAdd(CorAlloc* kaP)
{
  return (corLdCoreTermsAdd(extensionTermV, kaP) < 0) ? -1 : 0;
}



// -----------------------------------------------------------------------------
//
// temporalTermV - the user-defined TemporalProperty's value keys, each coerced to its type, and their plurals
//
static const CorLdCoreTerm temporalTermV[] =
{
  { "dateTimeValue",          "DateTime" },
  { "dateValue",              "Date"     },
  { "timeValue",              "Time"     },
  { "dateTimeValues",         NULL       },
  { "dateValues",             NULL       },
  { "timeValues",             NULL       },
  { "previousDateTimeValue",  "DateTime" },   // showChanges
  { "previousDateValue",      "Date"     },
  { "previousTimeValue",      "Time"     },
  { NULL,                     NULL       }
};

bool ldTemporalProperty = false;



// -----------------------------------------------------------------------------
//
// ldTemporalTermsAdd -
//
int ldTemporalTermsAdd(CorAlloc* kaP)
{
  if (corLdCoreTermsAdd(temporalTermV, kaP) < 0)
    return -1;

  ldTemporalProperty = true;
  return 0;
}
