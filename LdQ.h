#ifndef CORNGSILD_LDQ_H_
#define CORNGSILD_LDQ_H_

//
// FILE            LdQ.h
//
// AUTHOR          Ken Zangelin
//
// Copyright 2026 Seamware
// SPDX-License-Identifier: Apache-2.0
// 
//
// Types for the Q expression tree used by the ?q= URL parameter.
// Parsed by ldQParse(), translated to BSON by the DB plugin.
//
#include <stdbool.h>                                     // bool



// -----------------------------------------------------------------------------
//
// LdQOperator - comparison operator in a Q term
//
typedef enum LdQOperator
{
  LdQExists,      // no operator (attribute existence check)
  LdQNotExists,   // !attr (attribute non-existence check)
  LdQEqual,       // ==
  LdQUnequal,     // !=
  LdQGreater,     // >
  LdQLess,        // <
  LdQGreaterEq,   // >=
  LdQLessEq,      // <=
  LdQPattern,     // ~=
  LdQNotPattern   // !~=
} LdQOperator;



// -----------------------------------------------------------------------------
//
// LdQValueType - type of the right-hand side value
//
typedef enum LdQValueType
{
  LdQNoValue,     // existence check (no RHS)
  LdQNumber,      // numeric literal
  LdQString,      // quoted string
  LdQBool,        // true/false
  LdQDateTime,    // ISO 8601 date-time
  LdQRange,       // lo..hi  (numeric)
  LdQDateRange,   // lo..hi  (date-time strings)
  LdQValueList    // v1,v2,...  (only with == or !=)
} LdQValueType;



// -----------------------------------------------------------------------------
//
// LdQValue - right-hand side value union
//
typedef struct LdQValue
{
  union
  {
    double     n;      // LdQNumber
    char*      s;      // LdQString, LdQPattern/LdQNotPattern
    bool       b;      // LdQBool
    long long  ns;     // LdQDateTime (nanoseconds since epoch)

    struct { double lo; double hi; }                          numRange;   // LdQRange (numeric)
    struct { char*  lo; char*  hi; long long loNs; long long hiNs; } dateRange;  // LdQDateRange: as given, and as times
    //
    // LdQValueList. itemTypeV[] carries ONE type per value, because § 7.2.3.4
    // condition 2 - "the target value is identical or equivalent to any of the
    // list values" - puts no requirement on the values sharing a type, so
    // `q=a==1,"two"` is a legal list of two different kinds of Value.
    //
    // quotedTimeV: per item, a QUOTED Date or DateTime (an LdQString item) - as LdQTerm::quotedTime; NULL when none is
    //
    struct { char** values; int count; LdQValueType* itemTypeV; bool* quotedTimeV; } list;
  };
} LdQValue;



// -----------------------------------------------------------------------------
//
// LdQTerm - a leaf node: attribute op value
//
typedef struct LdQTerm
{
  char*         attr;       // expanded attribute IRI (first path segment)
  char**        subPathV;   // § 7.2.3 attrPath — expanded sub-attribute IRIs
                            // (segments after the first '.'), or NULL.
                            // Path dots are separators on the wire; IRI
                            // dots travel %2E-encoded (ldQRender) and are
                            // decoded segment-wise at parse.
  int           subPathN;
  bool          memberLeaf;  // the last subPathV segment is a member of the attribute (valueType,
                             // objectType, unitCode), not a sub-attribute: the term compares that
                             // member itself - it has no value of its own to look into
  char**        valuePathV;  // § 7.2.3 "[...]" — path INTO the value: opaque
                             // JSON member names (NO context expansion /
                             // compaction), dot-separated inside the
                             // brackets, %XX round-trip-safe.
  int           valuePathN;
  char**        valuePathRawV;  // the same segments as SENT (url-decoded, not expanded) - a json member
                                // or a language tag (jsonKeys / langProperties, ldQRawValuePaths)
  LdQOperator   op;
  LdQValueType  valueType;
  LdQValue      value;
  //
  // A QUOTED Date or DateTime (valueType LdQString, value.s its text): q=observedAt>="2021-01-01T00:00:00Z". TS
  // 104-175 § 7.2.3 is unclear on quotes (its grammar has a bare dateTime; a ValueList holds quoted strings only),
  // so coraine takes both forms: against a target that is a time (an integer - observedAt, createdAt, modifiedAt,
  // a TemporalProperty) it compares as the unquoted one, by time (quotedNs); against a string, as a string.
  // Comparison operators only - never ~= / !~=.
  //
  bool          quotedTime;
  long long     quotedNs;
  //
  // A Time, unquoted or quoted (hh:mm:ss[.f][Z|+-hh:mm], § 7.2.3.2's `time`): a string (valueType LdQString), as it has always
  // been compared - and, against a user-defined TemporalProperty holding a time, a time of day: nanoseconds since
  // midnight UTC (timeOfDayNs). Comparison operators only.
  //
  bool          timeOfDay;
  long long     timeOfDayNs;
  //
  // The attribute is its DEFAULT instance only (no datasetId): the other instances are not looked at, and an attribute
  // without a default instance is absent. NGSIv2 has no datasetId - its API plugin sets it on every term of a q / mq.
  // false (NGSI-LD): any instance (TS 104-175 clause 7). Appended last - plugins read LdQTerm.
  //
  bool          defaultInstance;
} LdQTerm;



// -----------------------------------------------------------------------------
//
// LdQNodeType - node types in the expression tree
//
typedef enum LdQNodeType
{
  LdQTermNode,    // leaf: single comparison or existence check
  LdQAndNode,     // AND group (';' separated)
  LdQOrNode,      // OR group  ('|' separated)
  LdQLinkedNode   // attrName "{" sub-q "}" — § 7.2.3 LinkedEntityRelation
} LdQNodeType;



// -----------------------------------------------------------------------------
//
// LdQLinked - attrName "{" sub-q "}" linked-entity sub-query
//
// Evaluated against the *target* of the named Relationship attribute on
// the entity under test. The sub-query is parsed recursively into its
// own LdQNode tree.
//
typedef struct LdQLinked
{
  char*           relName;   // expanded IRI of the Relationship attribute
  struct LdQNode* subQ;      // sub-expression evaluated against the target entity
} LdQLinked;



// -----------------------------------------------------------------------------
//
// LdQNode - expression tree node (term or group)
//
typedef struct LdQNode
{
  LdQNodeType type;
  union
  {
    LdQTerm   term;                                                       // LdQTermNode
    LdQLinked linked;                                                     // LdQLinkedNode
    struct { struct LdQNode** childV; int count; int allocated; } group;  // LdQAndNode / LdQOrNode
  };
  // Deepest chain of nested LdQLinkedNodes at/under this node — set by ldQParse
  // as a side effect. The ROOT's value is the q's relationship-follow depth,
  // bounded by joinLevel (see the q-vs-joinLevel 400 check in getEntities).
  int linkedDepth;
} LdQNode;

#endif  // CORNGSILD_LDQ_H_
