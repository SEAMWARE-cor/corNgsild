//
// FILE            ldToAggregatedValues.c
//
// AUTHOR          Ken Zangelin
//
// Copyright 2026 Seamware
// SPDX-License-Identifier: Apache-2.0
//
// § 5.3.2.7 — aggregated temporal representation. See header for the shape.
//
// Numeric-Property-only first cut: the spec also defines aggregations for
// Boolean (totalCount/distinctCount only) and string (totalCount/distinct-
// Count) — those land later. Non-numeric attrs are left as-is.
//
#define _XOPEN_SOURCE 700                              // strptime
#define _DEFAULT_SOURCE                                // timegm
#include <math.h>                                        // sqrt
#include <stdbool.h>                                     // bool
#include <stdint.h>                                      // uint64_t
#include <stdio.h>                                       // snprintf
#include <stdlib.h>                                      // strtoll / strtod
#include <string.h>                                      // strcmp, strcpy, strchr, memset
#include <time.h>                                        // strptime, timegm, gmtime_r

#include "corAlloc/CorAlloc.h"                          // CorAlloc
#include "corAlloc/corAlloc.h"                          // corAlloc
#include "corJson/CorJson.h"                            // CorJson
#include "corTree/CorNode.h"                            // CorNode
#include "corTree/corTreeBuilder.h"                     // corTreeObject, corTreeArray, corTreeString, corTreeFloat, corTreeChildAdd, corTreeChildRemove
#include "corTree/corTreeLookup.h"                      // corTreeLookup
#include "corJson/corJsonRender.h"                      // corJsonFastRender
#include "corJson/corJsonRenderSize.h"                  // corJsonFastRenderSize

#include "corNgsild/ldIsEntityKeyword.h"                // ldIsEntityKeyword
#include "corNgsild/ldTermId.h"                         // ldTermId, CorTermScope
#include "corNgsild/ldCheckDateTime.h"                    // ldIsoToNanoseconds
#include "corNgsild/ldToAggregatedValues.h"               // Own interface



// -----------------------------------------------------------------------------
//
// ldAggrMethodValid - is 's' a recognised aggregation method (§ 5.3.2.7)?
//
bool ldAggrMethodValid(const char* s)
{
  return (strcmp(s, "totalCount")    == 0 ||
          strcmp(s, "count")         == 0 ||   // documented alias for totalCount
          strcmp(s, "distinctCount") == 0 ||
          strcmp(s, "sum")           == 0 ||
          strcmp(s, "sumsq")         == 0 ||
          strcmp(s, "avg")           == 0 ||
          strcmp(s, "min")           == 0 ||
          strcmp(s, "max")           == 0 ||
          strcmp(s, "stddev")        == 0);
}



// -----------------------------------------------------------------------------
//
// ldIso8601DurationParse - parse P[n]Y[n]M[n]DT[n]H[n]M[n]S or P[n]W (§ 5.3.2.7).
//
// Returns false when the string is not a valid duration - "banana", "1D" (no P), bare "P", "P1DT", a number with no unit,
// units out of order or given twice. That case must NOT be confused with a zero duration, which is valid and means "the
// whole time range".
//
// Splits the result in two, because the two halves bucket differently:
//   months - Y and M, whose length varies -> a calendar boundary walk
//   ns     - W/D/H/M/S, all constant       -> a fixed width
// A duration may carry both (P1M15D); boundaries then step a month, then 15 days.
//
bool ldIso8601DurationParse(const char* iso, LdDuration* durationP)
{
  static const char      dateUnitV[]  = "YMWD";
  static const char      timeUnitV[]  = "HMS";
  static const uint64_t  dateFactorV[] = { 12, 1, 7 * 86400ULL * 1000000000ULL, 86400ULL * 1000000000ULL };
  static const uint64_t  timeFactorV[] = { 3600ULL * 1000000000ULL, 60ULL * 1000000000ULL, 1000000000ULL };

  durationP->months = 0;
  durationP->ns     = 0;

  if ((iso == NULL) || (*iso != 'P'))
    return false;
  ++iso;

  bool        inTime   = false;
  bool        anyField = false;                               // since the 'P', and since the 'T': neither ends a duration
  const char* unitV    = dateUnitV;                           // the units that may still come

  while (*iso != 0)
  {
    if (*iso == 'T')
    {
      if (inTime == true)                                     // a second 'T'
        return false;
      inTime   = true;
      anyField = false;
      unitV    = timeUnitV;
      ++iso;
      continue;
    }

    if ((*iso < '0') || (*iso > '9'))
      return false;

    char*     end   = NULL;
    uint64_t  n     = (uint64_t) strtoll(iso, &end, 10);
    char*     unitP = (*end == 0) ? NULL : strchr((char*) unitV, *end);

    if (unitP == NULL)                                        // no unit, or not one that may follow here
      return false;

    if (inTime == true)
      durationP->ns     += n * timeFactorV[unitP - timeUnitV];
    else if (unitP - dateUnitV < 2)
      durationP->months += (uint32_t) (n * dateFactorV[unitP - dateUnitV]);
    else
      durationP->ns     += n * dateFactorV[unitP - dateUnitV];

    unitV    = unitP + 1;
    iso      = end + 1;
    anyField = true;
  }

  return anyField;
}



// -----------------------------------------------------------------------------
//
// daysInMonth - days in month `mon` (0-11) of year `year` (proleptic Gregorian).
//
static int daysInMonth(int year, int mon)
{
  static const int dim[12] = { 31, 28, 31, 30, 31, 30, 31, 31, 30, 31, 30, 31 };
  if (mon != 1)
    return dim[mon];
  bool leap = ((year % 4) == 0) && (((year % 100) != 0) || ((year % 400) == 0));
  return leap ? 29 : 28;
}



// -----------------------------------------------------------------------------
//
// periodAdvance - the next bucket boundary after `ns`.
//
// Calendar months are added on the broken-down date, then the fixed part in ns.
// The day-of-month is CLAMPED to the target month's length, so 2026-01-31 + P1M
// is 2026-02-28 and not 2026-03-03 (which is what letting timegm() normalise an
// overflowing mday would produce). That clamp is why P1M cannot be expressed as
// a constant nanosecond width, and it keeps boundaries monotonic.
//
static int64_t periodAdvance(int64_t ns, uint32_t months, uint64_t fixedNs)
{
  int64_t out = ns;

  if (months > 0)
  {
    int64_t   frac = ((out % 1000000000LL) + 1000000000LL) % 1000000000LL;     // before 1970 too, the second counted from its start
    time_t    t    = (time_t) ((out - frac) / 1000000000LL);
    struct tm tmv;
    gmtime_r(&t, &tmv);

    int total   = (tmv.tm_year + 1900) * 12 + tmv.tm_mon + (int) months;
    tmv.tm_year = (total / 12) - 1900;
    tmv.tm_mon  = total % 12;

    int dim = daysInMonth(tmv.tm_year + 1900, tmv.tm_mon);
    if (tmv.tm_mday > dim)
      tmv.tm_mday = dim;

    out = (int64_t) timegm(&tmv) * 1000000000LL + frac;
  }

  return out + (int64_t) fixedNs;
}



// -----------------------------------------------------------------------------
//
// isoToNs is provided by ldCheckDateTime (ldIsoToNanoseconds) — the single
// ISO 8601 → epoch-nanoseconds converter (handles fractional seconds and the
// timezone offset). See ldCheckDateTime.h.
#define isoToNs(iso) ldIsoToNanoseconds(iso)



// -----------------------------------------------------------------------------
//
// nsToIso - format an epoch-ns timestamp as ISO 8601 (UTC). Emits the
// `.SSS` fractional second only when the sub-second component is non-zero,
// so a clean second renders as `2020-08-01T12:03:00Z` (matching the
// canonical fixtures used by ETSI's aggregated-representation tests).
//
static char* nsToIso(int64_t ns, CorAlloc* faP)
{
  const int sz = 64;
  char* buf = (char*) corAlloc(faP, sz);
  int64_t frac = ((ns % 1000000000LL) + 1000000000LL) % 1000000000LL;
  time_t  t    = (time_t) ((ns - frac) / 1000000000LL);
  long    ms   = (long) (frac / 1000000);
  struct tm tmv;
  gmtime_r(&t, &tmv);
  if (ms == 0)
  {
    snprintf(buf, sz, "%04d-%02d-%02dT%02d:%02d:%02dZ",
             tmv.tm_year + 1900, tmv.tm_mon + 1, tmv.tm_mday,
             tmv.tm_hour, tmv.tm_min, tmv.tm_sec);
  }
  else
  {
    snprintf(buf, sz, "%04d-%02d-%02dT%02d:%02d:%02d.%03ldZ",
             tmv.tm_year + 1900, tmv.tm_mon + 1, tmv.tm_mday,
             tmv.tm_hour, tmv.tm_min, tmv.tm_sec, ms);
  }
  return buf;
}



// -----------------------------------------------------------------------------
//
// DistinctValue - a value of a period, in text, for its distinctCount
//
typedef struct DistinctValue
{
  struct DistinctValue*  next;
  int                    type;                      // the string "1" is not the number 1; CorInt for every number
  const char*            text;
} DistinctValue;



// -----------------------------------------------------------------------------
//
// Bucket - per-period accumulator.
//
// Per § 5.3.2.7 (tables 1 and 3) each method is valid only for certain
// value types. The bucket carries three parallel sub-accumulators so that
// methods can read whichever is appropriate:
//
//   - numeric:  Number, Boolean (true=1/false=0, per the table's note),
//               and Array (stores the array SIZE - "max array size in the
//               period", etc., per the JSON-Array column of table 1).
//               sumsq and stddev are N/A for an Array: of the others only.
//   - string:   String values; tracks lexicographic min/max.
//   - object:   Compound JSON Object Property values; only contributes
//               to totalCount + distinctCount per the spec.
//
// distinctCount is computed across all kinds, of the values as text - kept only if the method is asked for.
//
// Relationships (table 3) only allow totalCount / distinctCount and are
// fed into the string accumulator using the relationship's `object` URI
// - emitValueArray gates by attrType so the lex methods aren't exposed.
//
typedef struct Bucket
{
  int64_t   startNs;
  int64_t   endNs;                                  // exclusive; stored, not derived - a
                                                    // calendar period has no constant width

  // Numeric sub-accumulator (Number / Boolean-as-0-1 / Array-size).
  int       numericCount;
  double    sum;
  double    minV;
  double    maxV;

  // Number and Boolean only. The deviation is summed around the running mean: a difference of two sums of squares
  // has no digits left when the values are large and close to each other
  int       squareCount;
  double    sumsq;
  double    mean;
  double    deviation;

  // String sub-accumulator (Property String values + Relationship object).
  int       stringCount;
  const char* lexMin;
  const char* lexMax;

  // Compound JSON Object Property values - only count, no per-value math.
  int       objectCount;

  DistinctValue*  distinctP;
} Bucket;



static void bucketInit(Bucket* b, int64_t startNs, int64_t endNs)
{
  memset(b, 0, sizeof(*b));
  b->startNs = startNs;
  b->endNs   = endNs;
}



// -----------------------------------------------------------------------------
//
// bucketIndexOf - which bucket does `ts` fall in? -1 = none.
//
// Boundaries are monotonic, so a binary search works for both the fixed-width
// and the calendar case without caring which produced them.
//
static int bucketIndexOf(const Bucket* buckets, int bucketCount, int64_t ts)
{
  int lo = 0;
  int hi = bucketCount - 1;

  while (lo <= hi)
  {
    int mid = (lo + hi) / 2;
    if      (ts <  buckets[mid].startNs) hi = mid - 1;
    else if (ts >= buckets[mid].endNs)   lo = mid + 1;
    else                                 return mid;
  }

  return -1;
}



static int bucketTotalCount(const Bucket* b)
{
  return b->numericCount + b->stringCount + b->objectCount;
}



// -----------------------------------------------------------------------------
//
// bucketNumeric - a number, or the size of an array, for sum, avg, min and max
//
static void bucketNumeric(Bucket* b, double v)
{
  if ((b->numericCount == 0) || (v < b->minV))  b->minV = v;
  if ((b->numericCount == 0) || (v > b->maxV))  b->maxV = v;

  b->sum += v;
  b->numericCount++;
}



// -----------------------------------------------------------------------------
//
// bucketNumber - the value is a number, or a boolean ("true is considered as a value of 1, false as 0")
//
static void bucketNumber(Bucket* b, double v)
{
  bucketNumeric(b, v);

  double delta = v - b->mean;

  b->squareCount++;
  b->sumsq     += v * v;
  b->mean      += delta / b->squareCount;
  b->deviation += delta * (v - b->mean);
}



// -----------------------------------------------------------------------------
//
// bucketString -
//
static void bucketString(Bucket* b, const char* s)
{
  b->stringCount++;

  if ((b->lexMin == NULL) || (strcmp(s, b->lexMin) < 0))  b->lexMin = s;
  if ((b->lexMax == NULL) || (strcmp(s, b->lexMax) > 0))  b->lexMax = s;
}



// -----------------------------------------------------------------------------
//
// bucketDistinct - keep the value as text, for distinctCount
//
static void bucketDistinct(Bucket* b, CorNode* valP, CorAlloc* faP)
{
  DistinctValue*  distinctP = (DistinctValue*) corAlloc(faP, sizeof(DistinctValue));
  int             size      = ((valP->type == CorArray) || (valP->type == CorObject)) ? corJsonFastRenderSize(valP) + 1 : 32;
  char*           buf       = (valP->type == CorString) ? valP->value.s : (char*) corAlloc(faP, size);

  if ((distinctP == NULL) || (buf == NULL))
    return;

  distinctP->type = valP->type;

  if ((valP->type == CorArray) || (valP->type == CorObject))
    corJsonFastRender(valP, buf);                             // of a container: its members, without its own name
  else if (valP->type == CorInt)
    snprintf(buf, size, "%lld", (long long) valP->value.i);
  else if (valP->type == CorBoolean)
    snprintf(buf, size, "%d", valP->value.b != 0);
  else if (valP->type == CorFloat)
  {
    double f = valP->value.f;

    distinctP->type = CorInt;                                 // 1.0 is the same number as 1
    if ((f > -1e15) && (f < 1e15) && (f == (double) (long long) f))
      snprintf(buf, size, "%lld", (long long) f);
    else
      snprintf(buf, size, "%.17g", f);
  }

  distinctP->text = buf;
  distinctP->next = b->distinctP;
  b->distinctP    = distinctP;
}



// -----------------------------------------------------------------------------
//
// bucketAdd - the value of one instance. Its accumulator is that of the value's type
//
static void bucketAdd(Bucket* b, CorNode* valP, bool distinct, CorAlloc* faP)
{
  if (valP->type == CorInt)
    bucketNumber(b, (double) valP->value.i);
  else if (valP->type == CorFloat)
    bucketNumber(b, valP->value.f);
  else if (valP->type == CorBoolean)
    bucketNumber(b, (valP->value.b != 0) ? 1 : 0);
  else if (valP->type == CorString)
    bucketString(b, valP->value.s);
  else if (valP->type == CorObject)
    b->objectCount++;
  else if (valP->type == CorArray)
  {
    int items = 0;
    for (CorNode* itemP = valP->value.head; itemP != NULL; itemP = itemP->next)
      ++items;
    bucketNumeric(b, items);
  }
  else
    return;

  if (distinct == true)
    bucketDistinct(b, valP, faP);
}



// -----------------------------------------------------------------------------
//
// distinctCompare - for qsort
//
static int distinctCompare(const void* aP, const void* bP)
{
  const DistinctValue* a = *(DistinctValue* const*) aP;
  const DistinctValue* b = *(DistinctValue* const*) bP;

  return (a->type != b->type) ? a->type - b->type : strcmp(a->text, b->text);
}



// -----------------------------------------------------------------------------
//
// bucketDistinctCount - how many different values the period has
//
static int bucketDistinctCount(const Bucket* b, CorAlloc* faP)
{
  int values = 0;
  for (DistinctValue* distinctP = b->distinctP; distinctP != NULL; distinctP = distinctP->next)
    ++values;

  DistinctValue** valueV = (DistinctValue**) corAlloc(faP, (values + 1) * sizeof(DistinctValue*));
  if (valueV == NULL)
    return values;

  int ix = 0;
  for (DistinctValue* distinctP = b->distinctP; distinctP != NULL; distinctP = distinctP->next)
    valueV[ix++] = distinctP;
  qsort(valueV, values, sizeof(DistinctValue*), distinctCompare);

  int distinct = 0;
  for (ix = 0; ix < values; ix++)
  {
    if ((ix == 0) || (distinctCompare(&valueV[ix - 1], &valueV[ix]) != 0))
      ++distinct;
  }

  return distinct;
}



// -----------------------------------------------------------------------------
//
// emitValueArray - build [[v, ts-start, ts-end], ...] for one method.
//
static CorNode* emitValueArray(const char*  method,
                              Bucket*       buckets,
                              int           bucketCount,
                              const char*   attrType,
                              CorAlloc*     allocP,
                              CorAlloc*     faP)
{
  CorNode* arr = corTreeArray(allocP, method);

  // § 5.3.2.7 table 3: Relationships only support totalCount and
  // distinctCount; everything else is N/A.
  bool isRelationship = (strcmp(attrType, "Relationship") == 0);

  for (int i = 0; i < bucketCount; i++)
  {
    Bucket* b = &buckets[i];
    int totalCount = bucketTotalCount(b);
    if (totalCount == 0)
      continue;

    // tupleNumeric carries the row's first element for tuples whose value
    // is a number (every method except min/max-on-strings). tupleString
    // is set when the row's first element is a lex result.
    double tupleNumeric = 0.0;
    const char* tupleString = NULL;

    bool isCount      = (strcmp(method, "totalCount")    == 0 ||
                         strcmp(method, "count")         == 0 ||
                         strcmp(method, "distinctCount") == 0);

    if (isRelationship && !isCount)
      continue;

    if      (strcmp(method, "totalCount")    == 0)  tupleNumeric = (double) totalCount;
    else if (strcmp(method, "count")         == 0)  tupleNumeric = (double) totalCount;
    else if (strcmp(method, "distinctCount") == 0)  tupleNumeric = (double) bucketDistinctCount(b, faP);
    else if (strcmp(method, "avg")           == 0)
    {
      if (b->numericCount == 0) continue;
      tupleNumeric = b->sum / b->numericCount;
    }
    else if (strcmp(method, "sum")           == 0)
    {
      if (b->numericCount == 0) continue;
      tupleNumeric = b->sum;
    }
    else if (strcmp(method, "stddev")        == 0)
    {
      if (b->squareCount < 2) continue;
      tupleNumeric = sqrt(b->deviation / b->squareCount);
    }
    else if (strcmp(method, "sumsq")         == 0)
    {
      if (b->squareCount == 0) continue;
      tupleNumeric = b->sumsq;
    }
    else if (strcmp(method, "min") == 0 || strcmp(method, "max") == 0)
    {
      // Number/Bool/Array all feed numericMin/Max; pure-string buckets
      // use lex min/max. Spec doesn't define mixed buckets — when both
      // exist, the numeric answer wins (it covers the broader range of
      // common workloads).
      bool wantMin = (method[1] == 'i');
      if (b->numericCount > 0)
        tupleNumeric = wantMin ? b->minV : b->maxV;
      else if (b->stringCount > 0)
        tupleString = wantMin ? b->lexMin : b->lexMax;
      else
        continue;
    }
    else
    {
      continue;
    }

    CorNode* tuple = corTreeArray(allocP, NULL);
    if (tupleString != NULL)
      corTreeChildAdd(tuple, corTreeString(allocP, NULL, tupleString));
    else
      corTreeChildAdd(tuple, corTreeFloat(allocP, NULL, tupleNumeric));
    corTreeChildAdd(tuple, corTreeString(allocP, NULL, nsToIso(b->startNs, faP)));
    corTreeChildAdd(tuple, corTreeString(allocP, NULL, nsToIso(b->endNs, faP)));
    corTreeChildAdd(arr, tuple);
  }

  return arr;
}



// -----------------------------------------------------------------------------
//
// bucketsCreate - the periods from winStart to winEnd
//
// § 5.3.2.7 bucket boundaries. Three cases:
//   zero duration      - ONE bucket spanning the whole [winStart, winEnd): "PT0S" / "P0D", and no aggrPeriodDuration
//   fixed (W/D/H/M/S)  - constant width, so the count is a division
//   calendar (Y/M)     - width varies per bucket, so the boundaries are walked
//
// 'clip': winEnd is an explicit endTimeAt, a real boundary the client asked for, so the last period is clipped to it.
// A winEnd DERIVED from the samples is not: § 5.3.2.7 element 3 is "the end DateTime of the corresponding period", and a
// period does not end where the samples happen to stop (ETSI TS 104-175 021_17_0x pins exactly this).
//
static Bucket* bucketsCreate(int64_t winStart, int64_t winEnd, bool clip, uint32_t periodMonths, uint64_t periodNs, int* bucketCountP, CorAlloc* faP)
{
  bool zeroPeriod  = ((periodMonths == 0) && (periodNs == 0));
  int  bucketCount = 0;

  if (zeroPeriod)
    bucketCount = 1;
  else if (periodMonths == 0)
    bucketCount = (int) (((uint64_t) (winEnd - winStart) + periodNs - 1) / periodNs);
  else
  {
    for (int64_t b = winStart; b < winEnd; b = periodAdvance(b, periodMonths, periodNs))
      bucketCount++;
  }

  Bucket* buckets  = (Bucket*) corAlloc(faP, sizeof(Bucket) * bucketCount);
  int64_t boundary = winStart;
  for (int i = 0; i < bucketCount; i++)
  {
    int64_t next = zeroPeriod ? winEnd : periodAdvance(boundary, periodMonths, periodNs);
    if (clip && (next > winEnd))
      next = winEnd;
    bucketInit(&buckets[i], boundary, next);
    boundary = next;
  }

  *bucketCountP = bucketCount;
  return buckets;
}



// -----------------------------------------------------------------------------
//
// Series - the instances of an attribute that share a datasetId
//
typedef struct Series
{
  struct Series*  next;
  const char*     datasetId;                        // NULL: the default instance
  const char*     attrType;
  const char*     valueKey;                         // where the aggregated value is; NULL: not aggregated
  Bucket*         buckets;
} Series;



// -----------------------------------------------------------------------------
//
// seriesOf - the series of an instance, a new one if it is the first with its datasetId. NULL: no memory
//
static Series* seriesOf(Series** listPP, CorNode* instP, CorAlloc* faP)
{
  CorNode*    datasetIdP = corTreeLookup(instP, "datasetId");
  const char* datasetId  = ((datasetIdP != NULL) && (datasetIdP->type == CorString)) ? datasetIdP->value.s : NULL;

  while (*listPP != NULL)
  {
    const char* id = (*listPP)->datasetId;

    if ((id == datasetId) || ((id != NULL) && (datasetId != NULL) && (strcmp(id, datasetId) == 0)))
      return *listPP;
    listPP = &(*listPP)->next;
  }

  Series* seriesP = (Series*) corAlloc(faP, sizeof(Series));
  if (seriesP == NULL)
    return NULL;

  CorNode* typeP = corTreeLookup(instP, "type");

  seriesP->next      = NULL;
  seriesP->datasetId = datasetId;
  seriesP->attrType  = ((typeP != NULL) && (typeP->type == CorString)) ? typeP->value.s : "Property";
  seriesP->valueKey  = (strcmp(seriesP->attrType, "Property") == 0) ? "value" : (strcmp(seriesP->attrType, "Relationship") == 0) ? "object" : NULL;
  seriesP->buckets   = NULL;

  *listPP = seriesP;
  return seriesP;
}



// -----------------------------------------------------------------------------
//
// seriesFill - the object 'outP' becomes { type, datasetId, "<method>": [[v, t-start, t-end], ...], ... }
//
static void seriesFill(CorNode* outP, Series* seriesP, char** methodsV, int bucketCount, CorAlloc* allocP, CorAlloc* faP)
{
  corTreeChildAdd(outP, corTreeString(allocP, "type", seriesP->attrType));
  if (seriesP->datasetId != NULL)
    corTreeChildAdd(outP, corTreeString(allocP, "datasetId", seriesP->datasetId));

  for (int m = 0; methodsV[m] != NULL; m++)
    corTreeChildAdd(outP, emitValueArray(methodsV[m], seriesP->buckets, bucketCount, seriesP->attrType, allocP, faP));
}



// -----------------------------------------------------------------------------
//
// aggregateAttr - replace a Property attr's instance array with the
//                 simplified-aggregated shape:
//                   { type, "<method>": [[v, t-start, t-end], ...], ... }
//                 and one with several datasetIds with an array of them, "separated by datasetId" (§ 5.3.2.7)
//
static void aggregateAttr(CorNode*     attrP,
                          char**       methodsV,
                          uint32_t     periodMonths,
                          uint64_t     periodNs,
                          int64_t      startNs,
                          int64_t      endNs,
                          const char*  timeProp,
                          CorAlloc*    allocP,
                          CorAlloc*    faP)
{
  CorNode* firstP = attrP->value.head;
  if ((firstP == NULL) || (firstP->type != CorObject))
    return;

  //
  // The series, and the range of the samples: it stands in for a bound that the client left out (0) - timerel/timeAt
  // are optional on the single-entity GET. One ns past the latest sample: the end of the range is exclusive
  //
  Series*  seriesList = NULL;
  int64_t  earliest   = INT64_MAX;
  int64_t  latest     = INT64_MIN;
  bool     aggregated = false;

  for (CorNode* instP = firstP; instP != NULL; instP = instP->next)
  {
    if (instP->type != CorObject)
      continue;

    Series* seriesP = seriesOf(&seriesList, instP, faP);
    if (seriesP == NULL)
      return;

    // § 5.3.2.7 covers only Property (table 1) and Relationship (table 3) - the other types are left as they are
    if (seriesP->valueKey == NULL)
      continue;
    aggregated = true;

    CorNode* tsP = corTreeLookup(instP, timeProp);
    if ((tsP == NULL) || (tsP->type != CorString))
      continue;

    int64_t ts = isoToNs(tsP->value.s);
    if (ts > latest)   latest   = ts;
    if (ts < earliest) earliest = ts;
  }

  if (aggregated == false)
    return;

  if ((latest == INT64_MIN) && ((startNs == 0) || (endNs == 0)))              // no sample, and no range
    return;

  int64_t winStart = (startNs != 0) ? startNs : earliest;
  int64_t winEnd   = (endNs   != 0) ? endNs   : latest + 1;
  if (winEnd <= winStart)
    return;

  int     bucketCount;
  Bucket* buckets = bucketsCreate(winStart, winEnd, endNs != 0, periodMonths, periodNs, &bucketCount, faP);

  for (Series* seriesP = seriesList; seriesP != NULL; seriesP = seriesP->next)
  {
    if ((seriesP == seriesList) && (seriesP->next == NULL))
      seriesP->buckets = buckets;
    else
    {
      seriesP->buckets = (Bucket*) corAlloc(faP, sizeof(Bucket) * bucketCount);
      if (seriesP->buckets == NULL)
        return;
      memcpy(seriesP->buckets, buckets, sizeof(Bucket) * bucketCount);
    }
  }

  bool distinct = false;
  for (int m = 0; methodsV[m] != NULL; m++)
    distinct = distinct || (strcmp(methodsV[m], "distinctCount") == 0);

  //
  // The instances into their periods. Those of a series that is not aggregated stay, beside the aggregated ones
  //
  CorNode* keptHead = NULL;
  CorNode* keptTail = NULL;

  for (CorNode* nextP, *instP = firstP; instP != NULL; instP = nextP)
  {
    nextP = instP->next;
    if (instP->type != CorObject)
      continue;

    Series* seriesP = seriesOf(&seriesList, instP, faP);

    if (seriesP->valueKey == NULL)
    {
      instP->next = NULL;
      if (keptHead == NULL)
        keptHead = instP;
      else
        keptTail->next = instP;
      keptTail = instP;
      continue;
    }

    CorNode* valP = corTreeLookup(instP, seriesP->valueKey);
    CorNode* tsP  = corTreeLookup(instP, timeProp);
    if ((valP == NULL) || (tsP == NULL) || (tsP->type != CorString))
      continue;

    int64_t ts = isoToNs(tsP->value.s);
    int     ix = bucketIndexOf(seriesP->buckets, bucketCount, ts);
    if ((ix >= 0) && (ts < winEnd))
      bucketAdd(&seriesP->buckets[ix], valP, distinct, faP);
  }

  attrP->value.head = NULL;
  attrP->value.tail = NULL;

  if (seriesList->next == NULL)
  {
    attrP->type = CorObject;
    seriesFill(attrP, seriesList, methodsV, bucketCount, allocP, faP);
    return;
  }

  for (Series* seriesP = seriesList; seriesP != NULL; seriesP = seriesP->next)
  {
    if (seriesP->valueKey == NULL)
      continue;

    CorNode* objectP = corTreeObject(allocP, NULL);
    seriesFill(objectP, seriesP, methodsV, bucketCount, allocP, faP);
    corTreeChildAdd(attrP, objectP);
  }

  for (CorNode* nextP, *instP = keptHead; instP != NULL; instP = nextP)
  {
    nextP       = instP->next;
    instP->next = NULL;
    corTreeChildAdd(attrP, instP);
  }
}



// -----------------------------------------------------------------------------
//
// aggregateEntity - apply aggregateAttr to every Property and Relationship
//                   attribute of one entity.
//
static void aggregateEntity(CorNode*      entityP,
                            char**        methodsV,
                            uint32_t       periodMonths,
                            uint64_t      periodNs,
                            uint64_t      startNs,
                            uint64_t      endNs,
                            const char*   timeProp,
                            CorAlloc*     allocP,
                            CorAlloc*     faP)
{
  if (entityP == NULL || entityP->type != CorObject)
    return;

  CorNode* childP = entityP->value.head;

  while (childP != NULL)
  {
    CorNode* nextP = childP->next;

    //
    // The aggregated representation has id, type, @context and an aggregated member per Property and Relationship
    // (TS 104-175 § 5.3.2.7) - no Scope: its temporal representation, a Property's instances (§ 5.3.2.5), was left
    // in the answer as it was. No expiresAtHistory either, the history of the entity's expiresAt, kept the same way
    //
    if ((childP->name != NULL) && ((ldTermId(childP) == CorTermScope) || (strcmp(childP->name, "expiresAtHistory") == 0)))
      corTreeChildRemove(entityP, childP);
    else if ((childP->name != NULL) && (ldIsEntityMember(childP) == false) && (childP->type == CorArray))
      aggregateAttr(childP, methodsV, periodMonths, periodNs, (int64_t) startNs, (int64_t) endNs, timeProp, allocP, faP);

    childP = nextP;
  }
}



// -----------------------------------------------------------------------------
//
// ldToAggregatedValues -
//
void ldToAggregatedValues(CorNode*      treeP,
                          char**        methodsV,
                          uint32_t       periodMonths,
                          uint64_t      periodNs,
                          uint64_t      startNs,
                          uint64_t      endNs,
                          const char*   timeProp,
                          CorAlloc*     allocP,
                          CorAlloc*     faP)
{
  if (treeP == NULL || methodsV == NULL || methodsV[0] == NULL)
    return;
  if (timeProp == NULL || timeProp[0] == 0)
    timeProp = "observedAt";

  if (treeP->type == CorArray)
  {
    for (CorNode* itemP = treeP->value.head; itemP != NULL; itemP = itemP->next)
      aggregateEntity(itemP, methodsV, periodMonths, periodNs, startNs, endNs, timeProp, allocP, faP);
  }
  else
  {
    aggregateEntity(treeP, methodsV, periodMonths, periodNs, startNs, endNs, timeProp, allocP, faP);
  }
}
