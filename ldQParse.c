//
// FILE            ldQParse.c
//
// AUTHOR          Ken Zangelin
//
// Copyright 2026 Seamware
// SPDX-License-Identifier: Apache-2.0
// 
//
// Recursive descent parser for the NGSI-LD ?q= URL parameter.
//
// Grammar (precedence: OR < AND < atom):
//   expr     = andExpr *( '|' andExpr )
//   andExpr  = atom *( ';' atom )
//   atom     = '(' expr ')' | term
//   term     = attrName [ operator value ]
//
// Operators: ==  !=  >  <  >=  <=  ~=  !~=
// Values:    number, "string", true/false, date-time, range (lo..hi), list (v1,v2,...)
//
#define _GNU_SOURCE
#include <ctype.h>                                       // isdigit, isalpha
#include <math.h>                                        // isfinite
#include <stdlib.h>                                      // strtod
#include <string.h>                                      // strlen, strncmp, strcmp, strchr, memcpy

#include "corAlloc/CorAlloc.h"                         // corAlloc
#include "corAlloc/corAlloc.h"                         // corAlloc
#include "corAlloc/corAllocStrdup.h"                    // corAllocStrdup
#include "corJsonld/corLdExpand.h"                           // corLdExpand

#include "corRest/CorRestState.h"                         // corRest

#include "corNgsild/LdProblem.h"                          // LD_ERROR_BAD_REQUEST_DATA
#include "corNgsild/CorNgsild.h"                          // corNgsild
#include "corNgsild/ldError.h"                            // ldError
#include "corNgsild/ldTemporalValue.h"                     // ldTemporalValueParse, LdTemporalTime
#include "corNgsild/ldCheckDateTime.h"                    // ldIsoToNanoseconds
#include "corNgsild/ldCheckUri.h"                         // ldUriValid
#include "corNgsild/ldRegexValid.h"                       // ldRegexValid
#include "corNgsild/ldQParse.h"                           // Own interface



// -----------------------------------------------------------------------------
//
// QParseMode - which q this is (ldQParse, ldQParseStored)
//
//   QParseStrict     every value a Value of the grammar; names expanded with the request's @context
//   QParseStored     a q as STORED (ldQRenderStored): already resolved - names are IRIs, a [..] segment
//                    is an IRI or a raw language tag (langProperties) - so nothing is expanded again
//
typedef enum QParseMode
{
  QParseStrict,
  QParseStored
} QParseMode;

static LdQNode* parseOr(const char** pp, CorAlloc* kaP, QParseMode mode, int depth);



// -----------------------------------------------------------------------------
//
// skipWs - skip whitespace
//
static void skipWs(const char** pp)
{
  while (**pp == ' ' || **pp == '\t')
    (*pp)++;
}



// -----------------------------------------------------------------------------
//
// expandAttr - expand an attribute name via the request's @context - NULL, with the 400 set, if it is no name
//
static char* expandAttr(char* name, CorAlloc* kaP)
{
  if (name[0] == 0)
  {
    ldError(400, LD_ERROR_BAD_REQUEST_DATA, "Invalid q parameter", "empty name in an attribute path of a q expression");
    return NULL;
  }

  // Already a full IRI — don't expand again
  if (corLdAlreadyExpanded(name))
    return name;

  // ',' and '&' separate names in other parameters: corLdExpand's own check of a name lets them through
  if (strpbrk(name, ",&") != NULL)
  {
    ldError(400, LD_ERROR_BAD_REQUEST_DATA, "Invalid q parameter", "'%s' is not a valid attribute name (§ 5.2.2.3)", name);
    return NULL;
  }

  char* expanded = corLdExpand(corNgsild.contextP, name, kaP, NULL, NULL);

  if (expanded == NULL)                       // not a name - § 5.2.2.3: the check has set the 400
    return (corRest.out.problemType != NULL) ? NULL : name;

  // corLdExpand may return a pointer into the context structure (itemP->id),
  // which lives in the request allocator.  The q-expr tree persists in the
  // subscription cache, so copy the result into kaP (the cache allocator).
  return (expanded != name) ? corAllocStrdup(kaP, expanded) : name;
}



// -----------------------------------------------------------------------------
//
// urlDecodeSegment - %XX-decode one attrPath segment
//
// IRI dots travel %2E-encoded inside q (the dot is the attrPath
// separator), and round-tripped q strings carry fully %-encoded IRIs
// (ldQRender's compactOrEncode) — decode AFTER splitting on raw dots.
//
static char* urlDecodeSegment(const char* s, int len, CorAlloc* kaP)
{
  char* out = (char*) corAlloc(kaP, len + 1);
  int   o   = 0;

  for (int i = 0; i < len; i++)
  {
    if (s[i] == '%' && i + 2 < len && isxdigit((unsigned char) s[i + 1]) && isxdigit((unsigned char) s[i + 2]))
    {
      int hi = (s[i + 1] <= '9') ? s[i + 1] - '0' : (tolower(s[i + 1]) - 'a' + 10);
      int lo = (s[i + 2] <= '9') ? s[i + 2] - '0' : (tolower(s[i + 2]) - 'a' + 10);
      out[o++] = (char) (hi * 16 + lo);
      i += 2;
    }
    else
      out[o++] = s[i];
  }

  out[o] = 0;
  return out;
}



// -----------------------------------------------------------------------------
//
// storedDotsRestore - an IRI segment of a STORED q has its dots written as '^'; make them dots again
//
// A stored q (ldQRender without a context) writes an IRI's dots as '^' - a character no valid IRI
// contains and no attribute name may - so that the dots left are the path separators. Called on
// each segment after the split on the real separators: attribute path and value path alike.
//
static void storedDotsRestore(char* segment)
{
  if (strchr(segment, ':') == NULL)
    return;

  for (char* cP = segment; *cP != 0; ++cP)
  {
    if (*cP == '^')
      *cP = '.';
  }
}



// -----------------------------------------------------------------------------
//
// pathDepthOk - a path of an expression: no deeper than an Entity can be
//
// 100 levels is what corJson admits, so a longer path leads nowhere. The text of a path is built again for each of its
// segments wherever a database's query is made of it: with a path as long as a request can be, that is no small matter.
//
static bool pathDepthOk(int segN)
{
  if (segN <= 100)
    return true;

  ldError(400, LD_ERROR_BAD_REQUEST_DATA, "Invalid q parameter", "a path of more than 100 names in a q expression");
  return false;
}



// -----------------------------------------------------------------------------
//
// expandAttrPath - split a § 7.2.3 attrPath on raw dots, decode + expand each segment
//
// First segment → term.attr, the rest → term.subPathV. All segments are
// context aliases (sub-attribute names expand exactly like attribute
// names do). Returns false, with the 400 set, if a segment is no name.
//
static bool expandAttrPath(LdQTerm* termP, const char* start, int len, CorAlloc* kaP)
{
  int segN = 1;
  for (int i = 0; i < len; i++)
    if (start[i] == '.') segN++;

  termP->subPathV = NULL;
  termP->subPathN = 0;
  if (pathDepthOk(segN) == false)
    return false;
  if (segN > 1)
    termP->subPathV = (char**) corAlloc(kaP, (segN - 1) * sizeof(char*));

  int segStart = 0;
  int segIx    = 0;
  for (int i = 0; i <= len; i++)
  {
    if (i == len || start[i] == '.')
    {
      char* decoded  = urlDecodeSegment(start + segStart, i - segStart, kaP);

      storedDotsRestore(decoded);
      char* expanded = expandAttr(decoded, kaP);
      if (expanded == NULL)
        return false;
      if (segIx == 0)
        termP->attr = expanded;
      else
        termP->subPathV[termP->subPathN++] = expanded;

      segIx++;
      segStart = i + 1;
    }
  }

  //
  // § 7.2.3: the name after the last dot is the target element. A member of the attribute is one too
  // (Example 9, temperature.observedAt), and valueType, objectType and unitCode are members: no value
  // of their own, they ARE the value compared. observedAt / createdAt / modifiedAt have their own,
  // timestamp, handling.
  //
  termP->memberLeaf = false;

  if (termP->subPathN > 0)
  {
    const char* leaf = termP->subPathV[termP->subPathN - 1];

    termP->memberLeaf = ((strcmp(leaf, "valueType")  == 0) ||
                         (strcmp(leaf, "objectType") == 0) ||
                         (strcmp(leaf, "unitCode")   == 0));
  }

  return true;
}



// -----------------------------------------------------------------------------
//
// twoDigits - the value of two digits the caller has already seen are digits
//
static int twoDigits(const char* s)
{
  return (s[0] - '0') * 10 + (s[1] - '0');
}



// -----------------------------------------------------------------------------
//
// looksLikeTime - hh:mm[:ss[.frac]][Z|(+|-)hh:mm], the ABNF's `time` production (and hh:mm)
//
// A bare Time has no date in front of it, so looksLikeDateTime cannot see it and
// ldUriValid rejects it (a scheme must start with a letter). Without this it
// would be the one ComparableValue the grammar allows and the parser refuses.
// Compared as a string, which is how a Time-valued Property is stored.
//
// All of s: a time with anything after it is none, nor is 25:61 - and qValueError then says so.
//
static bool looksLikeTime(const char* s)
{
  if (!isdigit((unsigned char) s[0]) || !isdigit((unsigned char) s[1]) || (s[2] != ':') || !isdigit((unsigned char) s[3]) || !isdigit((unsigned char) s[4]))
    return false;
  if ((twoDigits(&s[0]) > 23) || (twoDigits(&s[3]) > 59))
    return false;
  s += 5;

  if (*s == ':')
  {
    if (!isdigit((unsigned char) s[1]) || !isdigit((unsigned char) s[2]) || (twoDigits(&s[1]) > 60))  // 60: a leap second
      return false;
    s += 3;

    if ((*s == '.') || (*s == ','))
    {
      s++;
      if (!isdigit((unsigned char) *s))
        return false;
      while (isdigit((unsigned char) *s))
        s++;
    }
  }

  if (*s == 'Z')
    s++;
  else if ((*s == '+') || (*s == '-'))
  {
    s++;
    if (!isdigit((unsigned char) s[0]) || !isdigit((unsigned char) s[1]) || (s[2] != ':') || !isdigit((unsigned char) s[3]) || !isdigit((unsigned char) s[4]))
      return false;
    if ((twoDigits(&s[0]) > 23) || (twoDigits(&s[3]) > 59))
      return false;
    s += 5;
  }

  return (*s == 0);
}



// -----------------------------------------------------------------------------
//
// looksLikeDateTime - is all of s a DateTime or a Date (§ 5.2.2.4) that nanoseconds since the epoch can hold?
//
static bool looksLikeDateTime(const char* s)
{
  if (!isdigit((unsigned char) s[0]) || (strlen(s) < 10))
    return false;

  if (s[10] != 0)
    return ldCheckDateTime(s, NULL);

  char dateTime[24];                          // a Date is midnight of its day

  memcpy(dateTime, s, 10);
  strcpy(&dateTime[10], "T00:00:00Z");
  return ldCheckDateTime(dateTime, NULL);
}



// -----------------------------------------------------------------------------
//
// -----------------------------------------------------------------------------
//
// qValueError - a q value that is none of the grammar's Values: say what it most likely tried to be
//
// A Value is a Number, a quoted string, true/false, a date-time/date/time or a URI (§ 7.2.3.2) - an
// unquoted word is NOT one: § 7.2.3.2 Example 13 (gender==Male) contradicts the ABNF, and until ETSI
// settles it (KZ's proposal) a string must be quoted. The token has already failed every Value; its
// first characters only pick the message - an error path, so cost does not matter, clarity does.
//
static void qValueError(const char* tok, bool listItem)
{
  const char* what      = listItem ? "value list item " : "";
  bool        digitLike = (isdigit((unsigned char) tok[0]) != 0) || (tok[0] == '+') || (tok[0] == '-');

  if (digitLike && (strlen(tok) >= 5) && isdigit((unsigned char) tok[0]) && isdigit((unsigned char) tok[1]) &&
      isdigit((unsigned char) tok[2]) && isdigit((unsigned char) tok[3]) && (tok[4] == '-'))
    ldError(400, LD_ERROR_BAD_REQUEST_DATA, "Invalid q parameter", "%s'%s' is not a valid date-time", what, tok);
  else if (digitLike && (strlen(tok) >= 3) && (tok[2] == ':'))
    ldError(400, LD_ERROR_BAD_REQUEST_DATA, "Invalid q parameter", "%s'%s' is not a valid time", what, tok);
  else if (digitLike)
    ldError(400, LD_ERROR_BAD_REQUEST_DATA, "Invalid q parameter", "%s'%s' is not a valid number", what, tok);
  else if (strncmp(tok, "%22", 3) == 0)  // a URL's %22 is decoded before q is parsed - this one came in a JSON body
    ldError(400, LD_ERROR_BAD_REQUEST_DATA, "Invalid q parameter",
            "%s'%s' is not a valid value - a q in a JSON body is not URL-encoded: a quote is \\\"", what, tok);
  else if (strchr(tok, ':') != NULL)
    ldError(400, LD_ERROR_BAD_REQUEST_DATA, "Invalid q parameter", "%s'%s' is not a valid URI", what, tok);
  else
    ldError(400, LD_ERROR_BAD_REQUEST_DATA, "Invalid q parameter",
            "%s'%s' is not a valid value - a string must be quoted: \"%s\"", what, tok, tok);
}



// -----------------------------------------------------------------------------
//
// numberParse - is all of the token a Number?
//
// § 7.2.3.2: IETF RFC 8259 § 6 - [minus] int [frac] [exp]. strtod alone also takes "nan", "inf", "0x10", "+5", ".5"
// and "007". And finite: 1e999 is no value to compare with. A stored q was checked when it came in - what
// strtod takes, that is, before there was more to it: it is taken still.
//
static bool numberParse(const char* tok, double* numP, QParseMode mode)
{
  const char* p = tok;

  if (mode == QParseStored)
  {
    char* end = NULL;

    *numP = strtod(tok, &end);
    return (end != tok) && (*end == 0);
  }

  if (*p == '-')
    p++;

  if (*p == '0')
    p++;
  else if (isdigit((unsigned char) *p))
  {
    while (isdigit((unsigned char) *p))
      p++;
  }
  else
    return false;

  if (*p == '.')
  {
    p++;
    if (!isdigit((unsigned char) *p))
      return false;
    while (isdigit((unsigned char) *p))
      p++;
  }

  if ((*p == 'e') || (*p == 'E'))
  {
    p++;
    if ((*p == '+') || (*p == '-'))
      p++;
    if (!isdigit((unsigned char) *p))
      return false;
    while (isdigit((unsigned char) *p))
      p++;
  }

  if (*p != 0)
    return false;

  *numP = strtod(tok, NULL);                  // the grammar checked: strtod reads exactly the token
  return isfinite(*numP);
}



// -----------------------------------------------------------------------------
//
// qValueClassify - which Value production does this UNQUOTED token match?
//
// § 7.2.3.3:
//   ComparableValue = Number / quotedStr / dateTime / date / time
//   OtherValue      = false / true
//   CompEqualityValue = OtherValue / ValueList / Range / URI
//
// A quoted token never reaches here - the caller handles quotes. What is left
// must be one of the productions above, and anything else is a syntax error
// rather than something to guess at. `12B` used to become the string "12B" (or,
// inside a value list, the NUMBER 12, because strtod stops at the B and nobody
// looked at what came after); `Building` used to become the string "Building".
// Both are now 400s: the grammar has no unquoted-string production, and a
// silently wrong answer to a malformed query is worse than a refusal.
//
// A URI is admitted unquoted because the grammar admits it - `CompEqualityValue`
// lists URI - which is what makes locatedIn==urn:ngsi-ld:City:Pisa legal (and the
// conformance suite depends on it, 019_09_08). Coraine also admits a URI as a
// LIST item, which the ABNF does not; see spec-doubts-2 #122. A URI containing a
// comma has to be quoted, because the percent-encoding that would protect it is
// undone by the HTTP layer before the q grammar is ever applied.
//
// Returns LdQNoValue when the token matches nothing - the caller raises the 400.
//
static LdQValueType qValueClassify(const char* tok, double* numP, QParseMode mode)
{
  if ((tok == NULL) || (tok[0] == 0))
    return LdQNoValue;

  if (strcmp(tok, "true") == 0 || strcmp(tok, "false") == 0)
    return LdQBool;

  double n;
  if (numberParse(tok, &n, mode) == true)
  {
    if (numP != NULL)
      *numP = n;
    return LdQNumber;
  }

  if (looksLikeDateTime(tok))
    return LdQDateTime;

  if (looksLikeTime(tok) || ldUriValid(tok))
    return LdQString;

  // Stored: it was a Value when it came in. A string at least - refused, it takes the whole filter with it
  if (mode == QParseStored)
    return LdQString;
  return LdQNoValue;
}



// scanTokenLen - the length of an unquoted token: up to ; | ) } or the end
//
// The AND/OR group separators, the paren close, and - for § 7.2.3 LinkedEntityRelation - the closing '}' of a
// sub-q. The surrounding parser handles each terminator separately.
//
static int scanTokenLen(const char* p)
{
  return (int) strcspn(p, ";|)}");
}



// -----------------------------------------------------------------------------
//
// scanValueLen - the length of a value: a token, a quoted string or a list of them - or -1, a quoted string without its end
//
// A quote starts a string where a list item starts, and all up to the next one is in the string, separators too.
//
static int scanValueLen(const char* start)
{
  const char* p = start;

  while (true)
  {
    while (*p == ' ')
      p++;
    if (*p == '"')
    {
      p = strchr(&p[1], '"');
      if (p == NULL)
        return -1;
      p++;
    }

    p += strcspn(p, ",;|)}");
    if (*p != ',')
      return (int) (p - start);
    p++;
  }
}



// -----------------------------------------------------------------------------
//
// quoteMissing - the 400 for a quoted string without its end
//
static void quoteMissing(void)
{
  ldError(400, LD_ERROR_BAD_REQUEST_DATA, "Invalid q parameter", "a quoted string without its closing quote in q expression");
}



// -----------------------------------------------------------------------------
//
// parseValueList - parse a comma-separated value list: v1,v2,...
//
// ValueList = Value 1*("," Value): quoted strings and unquoted Values, of any mix of types - and none empty.
//
static bool parseValueList(const char* raw, int rawLen, LdQTerm* term, CorAlloc* kaP, QParseMode mode)
{
  // Count commas to determine size (those inside quoted strings make it more than needed)
  int count = 1;
  for (int i = 0; i < rawLen; i++)
  {
    if (raw[i] == ',')
      count++;
  }

  char**        values      = (char**) corAlloc(kaP, count * sizeof(char*));
  LdQValueType* itemTypeV   = (LdQValueType*) corAlloc(kaP, count * sizeof(LdQValueType));
  bool*         quotedTimeV = NULL;   // allocated at the first quoted DateTime
  int           ix          = 0;
  const char*   p           = raw;
  const char*   end         = raw + rawLen;

  while (true)
  {
    // Skip leading whitespace
    while (p < end && *p == ' ')
      p++;

    bool        quoted    = (p < end) && (*p == '"');
    const char* itemStart = p;
    int         itemLen;

    if (quoted == true)
    {
      itemStart = ++p;
      p         = (const char*) memchr(p, '"', end - p);     // it is there: scanValueLen has seen it
      itemLen   = (int) (p - itemStart);
      p++;
      while (p < end && *p == ' ')
        p++;
      if (p < end && *p != ',')
      {
        ldError(400, LD_ERROR_BAD_REQUEST_DATA, "Invalid q parameter", "a value list has a ',' after \"%.*s\"", itemLen, itemStart);
        return false;
      }
    }
    else
    {
      while (p < end && *p != ',')
        p++;
      itemLen = (int) (p - itemStart);

      // Trim trailing whitespace
      while (itemLen > 0 && itemStart[itemLen - 1] == ' ')
        itemLen--;
    }

    char* item = (char*) corAlloc(kaP, itemLen + 1);
    memcpy(item, itemStart, itemLen);
    item[itemLen] = 0;

    if (quoted == true)
    {
      itemTypeV[ix] = LdQString;   // quoted: a string - and a time too when it is a Date or a DateTime (quotedTimeV)
      if (looksLikeDateTime(item))
      {
        if (quotedTimeV == NULL)
          quotedTimeV = (bool*) corAlloc(kaP, count * sizeof(bool));
        quotedTimeV[ix] = true;
      }
    }
    else
    {
      //
      // Classify THIS item, and reject it if it is not a Value. The old code
      // declared the whole list's type from the first item and called anything
      // that was not true/false a number, without ever converting it - so the
      // matcher's strtod turned `[3` into 0 and `7]` into 7, and a list of
      // unquoted URIs compared as numbers and matched nothing at all.
      //
      itemTypeV[ix] = qValueClassify(item, NULL, mode);
      if (itemTypeV[ix] == LdQNoValue)
      {
        qValueError(item, true);
        return false;
      }
    }

    values[ix++] = item;

    if (p >= end)
      break;
    p++;  // skip comma
  }

  term->valueType              = LdQValueList;
  term->value.list.values      = values;
  term->value.list.count       = ix;
  term->value.list.itemTypeV   = itemTypeV;
  term->value.list.quotedTimeV = quotedTimeV;

  return true;
}



// -----------------------------------------------------------------------------
//
// parseRange - parse a range value: lo..hi
//
static bool parseRange(const char* raw, int rawLen, const char* dotdot, LdQTerm* term, CorAlloc* kaP, QParseMode mode)
{
  int loLen = (int)(dotdot - raw);
  int hiLen = rawLen - loLen - 2;  // skip ".."

  char* lo = (char*) corAlloc(kaP, loLen + 1);
  memcpy(lo, raw, loLen);
  lo[loLen] = 0;

  char* hi = (char*) corAlloc(kaP, hiLen + 1);
  memcpy(hi, dotdot + 2, hiLen);
  hi[hiLen] = 0;

  //
  // Both ends have to be Values, and of the same kind - a Range is
  // "ComparableValue dots ComparableValue". The numeric branch used to call
  // strtod(lo, NULL) with no endptr at all, so `2..8x` was silently 2..8 and
  // `x..y` was 0..0.
  //
  double loNum = 0;
  double hiNum = 0;

  if (looksLikeDateTime(lo))
  {
    if (!looksLikeDateTime(hi))
    {
      ldError(400, LD_ERROR_BAD_REQUEST_DATA, "Invalid q parameter",
              "range '%s..%s' mixes a date-time with something else", lo, hi);
      return false;
    }

    term->valueType            = LdQDateRange;
    term->value.dateRange.lo   = lo;
    term->value.dateRange.hi   = hi;
    term->value.dateRange.loNs = ldIsoToNanoseconds(lo);
    term->value.dateRange.hiNs = ldIsoToNanoseconds(hi);
  }
  else if ((qValueClassify(lo, &loNum, mode) == LdQNumber) && (qValueClassify(hi, &hiNum, mode) == LdQNumber))
  {
    term->valueType         = LdQRange;
    term->value.numRange.lo = loNum;
    term->value.numRange.hi = hiNum;
  }
  else
  {
    ldError(400, LD_ERROR_BAD_REQUEST_DATA, "Invalid q parameter",
            "range '%s..%s' needs two numbers or two date-times", lo, hi);
    return false;
  }

  return true;
}



// isoToNanoseconds is provided by ldCheckDateTime (ldIsoToNanoseconds) — the
// single ISO 8601 → epoch-nanoseconds converter (handles fractional seconds and
// the timezone offset). See ldCheckDateTime.h.



// -----------------------------------------------------------------------------
//
// parseTerm - parse: attrName [operator value]
//
static LdQNode* parseTerm(const char** pp, CorAlloc* kaP, QParseMode mode, int depth)
{
  const char* p = *pp;

  skipWs(&p);

  //
  // Leading '!' — unary not-exists prefix (q=!attr). Distinct from the infix
  // '!=' / '!~=' operators, which follow an attribute name. A '!' here, before
  // any attribute name, negates an existence check.
  //
  bool notExists = false;
  if (*p == '!')
  {
    notExists = true;
    p++;
    skipWs(&p);
  }

  //
  // Scan attribute name — ends at operator char or delimiter
  // Attribute names can contain: letters, digits, '_', ':', '/', '.', '-', '#', '~' (for URIs)
  //
  const char* attrStart = p;

  while (*p != 0 && *p != '=' && *p != '!' && *p != '>' && *p != '<' && *p != '~' && *p != ';' && *p != '|' && *p != ')' && *p != '{' && *p != '}' && *p != '[' && *p != ' ')
    p++;

  if (p == attrStart)
  {
    ldError(400, LD_ERROR_BAD_REQUEST_DATA, "Invalid q parameter", "empty attribute name in q expression");
    return NULL;
  }

  int attrLen = (int)(p - attrStart);

  //
  // § 7.2.3 LinkedEntityRelation: attrName "{" sub-q "}" — sub-query is
  // evaluated against the target of the named Relationship attribute.
  // Detected before the normal operator scan so the term doesn't first
  // become an existence check that the surrounding expression has to
  // re-interpret.
  //
  skipWs(&p);
  if (*p == '{')
  {
    if (notExists == true)
    {
      ldError(400, LD_ERROR_BAD_REQUEST_DATA, "Invalid q parameter", "the '!' not-exists operator is not supported on a linked-entity sub-query");
      return NULL;
    }

    p++;  // consume '{'
    LdQNode* subQ = parseOr(&p, kaP, mode, depth + 1);
    if (subQ == NULL)
      return NULL;

    skipWs(&p);
    if (*p != '}')
    {
      ldError(400, LD_ERROR_BAD_REQUEST_DATA, "Invalid q parameter",
              "expected '}' after linked-entity sub-query");
      return NULL;
    }
    p++;  // consume '}'

    LdQNode* linkedP        = (LdQNode*) corAlloc(kaP, sizeof(LdQNode));
    linkedP->type           = LdQLinkedNode;
    linkedP->linked.subQ    = subQ;

    char* relName = urlDecodeSegment(attrStart, attrLen, kaP);
    storedDotsRestore(relName);
    linkedP->linked.relName = expandAttr(relName, kaP);
    if (linkedP->linked.relName == NULL)
      return NULL;
    *pp = p;
    return linkedP;
  }

  //
  // Allocate the node
  //
  LdQNode* nodeP = (LdQNode*) corAlloc(kaP, sizeof(LdQNode));
  nodeP->type = LdQTermNode;
  if (expandAttrPath(&nodeP->term, attrStart, attrLen, kaP) == false)
    return NULL;
  //
  // § 7.2.3 "[...]" — path INTO the value. Dots separate members, %XX decoded per
  // segment (a literal dot inside a member name travels %2E-encoded), and each
  // member name is a TERM, expanded with the request @context exactly as the
  // compound value's own keys were when it was stored (TS 104 175 clause 7: the
  // attribute path, trailing path included, is "a composition of short hand
  // names"). "*" stays the wildcard.
  //
  nodeP->term.valuePathV    = NULL;
  nodeP->term.valuePathRawV = NULL;
  nodeP->term.valuePathN    = 0;
  if (*p == '[')
  {
    p++;  // consume '['
    const char* vpStart = p;
    while (*p != 0 && *p != ']')
      p++;
    if (*p != ']')
    {
      ldError(400, LD_ERROR_BAD_REQUEST_DATA, "Invalid q parameter", "expected ']' after value path");
      return NULL;
    }
    int vpLen = (int) (p - vpStart);
    p++;  // consume ']'

    int segN = 1;
    for (int i = 0; i < vpLen; i++)
      if (vpStart[i] == '.') segN++;
    if (pathDepthOk(segN) == false)
      return NULL;
    nodeP->term.valuePathV    = (char**) corAlloc(kaP, segN * sizeof(char*));
    nodeP->term.valuePathRawV = (char**) corAlloc(kaP, segN * sizeof(char*));

    int segStart = 0;
    for (int i = 0; i <= vpLen; i++)
    {
      if (i == vpLen || vpStart[i] == '.')
      {
        char* segP = urlDecodeSegment(vpStart + segStart, i - segStart, kaP);

        if (segP[0] == 0)
        {
          ldError(400, LD_ERROR_BAD_REQUEST_DATA, "Invalid q parameter", "empty name in the value path '[%.*s]' of a q expression", vpLen, vpStart);
          return NULL;
        }
        storedDotsRestore(segP);   // a value's member names are stored expanded too (they are JSON-LD)

        char* rawP = segP;                                  // as sent: a language tag stays this (langProperties)

        if ((mode != QParseStored) && (strcmp(segP, "*") != 0) && (corLdAlreadyExpanded(segP) == false))
        {
          //
          // Expanded exactly as the value's own member names were (corLdExpandValueKey:
          // no name-grammar check - "es-419" or "my key" are valid member names), and
          // copied: the result may point into the request's context, and a q tree
          // outlives the request in the subscription cache.
          //
          char* expandedP = corLdExpandValueKey(corNgsild.contextP, segP, kaP, NULL, NULL);

          if ((expandedP != NULL) && (expandedP != segP))
            segP = corAllocStrdup(kaP, expandedP);
        }

        nodeP->term.valuePathRawV[nodeP->term.valuePathN] = rawP;
        nodeP->term.valuePathV[nodeP->term.valuePathN++]    = segP;
        segStart = i + 1;
      }
    }
  }

  //
  // Detect operator
  //
  if (*p == 0 || *p == ';' || *p == '|' || *p == ')' || *p == '}')
  {
    // No operator — existence check (also matches end-of-sub-q '}'). A leading
    // '!' negates it.
    nodeP->term.op        = notExists ? LdQNotExists : LdQExists;
    nodeP->term.valueType = LdQNoValue;
    *pp = p;
    return nodeP;
  }

  if (notExists)
  {
    ldError(400, LD_ERROR_BAD_REQUEST_DATA, "Invalid q parameter", "the '!' not-exists operator cannot be combined with a comparison");
    return NULL;
  }

  if (p[0] == '=' && p[1] == '=')
  {
    nodeP->term.op = LdQEqual;
    p += 2;
  }
  else if (p[0] == '!' && p[1] == '=')
  {
    nodeP->term.op = LdQUnequal;
    p += 2;
  }
  else if (p[0] == '>' && p[1] == '=')
  {
    nodeP->term.op = LdQGreaterEq;
    p += 2;
  }
  else if (p[0] == '<' && p[1] == '=')
  {
    nodeP->term.op = LdQLessEq;
    p += 2;
  }
  else if (p[0] == '>')
  {
    nodeP->term.op = LdQGreater;
    p += 1;
  }
  else if (p[0] == '<')
  {
    nodeP->term.op = LdQLess;
    p += 1;
  }
  else if (p[0] == '~' && p[1] == '=')
  {
    nodeP->term.op = LdQPattern;
    p += 2;
  }
  else if (p[0] == '!' && p[1] == '~' && p[2] == '=')
  {
    nodeP->term.op = LdQNotPattern;
    p += 3;
  }
  else
  {
    ldError(400, LD_ERROR_BAD_REQUEST_DATA, "Invalid q parameter", "unrecognized operator in q expression");
    return NULL;
  }

  //
  // Parse value
  //
  skipWs(&p);

  // An operator (==, !=, >, ...) with no value — "A==" — is an unfinished
  // statement, not "attr equals the number 0". A deliberately empty value must
  // be a quoted empty string (A=="").
  if (*p == 0 || *p == ';' || *p == '|' || *p == ')' || *p == '}')
  {
    ldError(400, LD_ERROR_BAD_REQUEST_DATA, "Invalid q parameter", "unfinished statement (operator with no value) in q expression");
    return NULL;
  }

  bool pattern = (nodeP->term.op == LdQPattern) || (nodeP->term.op == LdQNotPattern);

  if ((pattern == true) && (*p != '"'))
  {
    //
    // An unquoted regular expression: everything until the delimiter, "true" and 5 too
    //
    int   rLen = scanTokenLen(p);
    char* s    = (char*) corAlloc(kaP, rLen + 1);

    memcpy(s, p, rLen);
    s[rLen] = 0;
    p += rLen;

    nodeP->term.valueType = LdQString;
    nodeP->term.value.s   = s;
  }
  else if (*p == '"')
  {
    const char* sStart = &p[1];
    const char* sEnd   = strchr(sStart, '"');

    if (sEnd == NULL)
    {
      quoteMissing();
      return NULL;
    }

    //
    // The first of a list?  "red","blue"
    //
    if (sEnd[1] == ',' && (nodeP->term.op == LdQEqual || nodeP->term.op == LdQUnequal))
    {
      int listLen = scanValueLen(p);

      if (listLen < 0)
      {
        quoteMissing();
        return NULL;
      }
      if (parseValueList(p, listLen, &nodeP->term, kaP, mode) == false)
        return NULL;   // parseValueList raised the ProblemDetails

      *pp = p + listLen;
      return nodeP;
    }

    int   sLen = (int) (sEnd - sStart);
    char* s    = (char*) corAlloc(kaP, sLen + 1);

    memcpy(s, sStart, sLen);
    s[sLen] = 0;
    p = &sEnd[1];

    // No %-decoding here: a URL's q was decoded ONCE by the HTTP layer, and a q in a JSON body (POST
    // Query, Subscription) is a JSON string - its only escaping is JSON's (\"). Decoding again made a
    // literal "50%25 off" unfindable, and a stored q changed on every re-read.
    nodeP->term.valueType = LdQString;
    nodeP->term.value.s   = s;

    //
    // A quoted Date or DateTime: a string, and a time too - LdQTerm::quotedTime - as the unquoted one is a time. A
    // quoted Time: a string, and a time of day too - LdQTerm::timeOfDay - as the unquoted one is. A string that only
    // starts like a date (2026-12-01x) is a string.
    //
    int64_t dayNs;
    if (pattern == true)
      ;
    else if (looksLikeDateTime(s))
    {
      nodeP->term.quotedTime = true;
      nodeP->term.quotedNs   = (long long) ldIsoToNanoseconds(s);
    }
    else if (looksLikeTime(s) && ldTemporalValueParse(LdTemporalTime, s, &dayNs))
    {
      nodeP->term.timeOfDay   = true;
      nodeP->term.timeOfDayNs = (long long) dayNs;
    }
  }
  else
  {
    //
    // Boolean, number, date-time, URI, range or value list - a copy of it: nothing below looks at the rest of q
    //
    int vLen = scanValueLen(p);
    if (vLen < 0)
    {
      quoteMissing();
      return NULL;
    }

    char* tok = (char*) corAlloc(kaP, vLen + 1);
    memcpy(tok, p, vLen);
    tok[vLen] = 0;
    p += vLen;

    bool        list   = (strchr(tok, ',') != NULL) && (nodeP->term.op == LdQEqual || nodeP->term.op == LdQUnequal);
    const char* dotdot = (list == true) ? NULL : strstr(tok, "..");

    if (list == true)
    {
      if (parseValueList(tok, vLen, &nodeP->term, kaP, mode) == false)
        return NULL;   // parseValueList raised the ProblemDetails
    }
    else if ((dotdot != NULL) && (ldUriValid(tok) == false))      // a URI may have two dots in it
    {
      if (parseRange(tok, vLen, dotdot, &nodeP->term, kaP, mode) == false)
        return NULL;   // parseRange raised the ProblemDetails
    }
    else
    {
      //
      // A single unquoted Value. It has to BE one of the grammar's Values -
      // see qValueClassify. There used to be a fallback here that made any
      // leftover token a string, justified by unquoted URIs; the grammar
      // admits those on its own (`CompEqualityValue` lists URI), so the
      // fallback was only ever covering tokens that are not Values at all.
      //
      double       num  = 0;
      LdQValueType type = qValueClassify(tok, &num, mode);
      if (type == LdQNoValue)
      {
        qValueError(tok, false);
        return NULL;
      }

      nodeP->term.valueType = type;
      if      (type == LdQNumber)   nodeP->term.value.n  = num;
      else if (type == LdQBool)     nodeP->term.value.b  = (strcmp(tok, "true") == 0);
      else if (type == LdQDateTime) nodeP->term.value.ns = (long long) ldIsoToNanoseconds(tok);
      else                          nodeP->term.value.s  = tok;

      //
      // An unquoted Time: a string, and a time of day too - LdQTerm::timeOfDay
      //
      int64_t dayNs;
      if ((type == LdQString) && looksLikeTime(tok) && ldTemporalValueParse(LdTemporalTime, tok, &dayNs))
      {
        nodeP->term.timeOfDay   = true;
        nodeP->term.timeOfDayNs = (long long) dayNs;
      }
    }
  }

  //
  // § 7.2.3.3 - the ordering operators take a ComparableValue and nothing else:
  //
  //   QueryTerm =/ Attribute Operator ComparableValue
  //   ComparableValue = Number / quotedStr / dateTime / date / time
  //
  // The richer right-hand sides - a boolean, a value list, a range - belong to
  // CompEqualityValue, which only == and != accept. `A>=true` is therefore not a
  // query with a debatable answer, it is not a query at all; the pushdown used
  // to answer it with EVERY Entity, including ones that have no A, which breaks
  // even "a matching entity shall contain the target element".
  //
  if ((nodeP->term.op == LdQGreater) || (nodeP->term.op == LdQLess) ||
      (nodeP->term.op == LdQGreaterEq) || (nodeP->term.op == LdQLessEq))
  {
    const char* what = NULL;

    if      (nodeP->term.valueType == LdQBool)      what = "a boolean";
    else if (nodeP->term.valueType == LdQValueList) what = "a value list";
    else if (nodeP->term.valueType == LdQRange)     what = "a range";
    else if (nodeP->term.valueType == LdQDateRange) what = "a range";

    if (what != NULL)
    {
      ldError(400, LD_ERROR_BAD_REQUEST_DATA, "Invalid q parameter",
              "%s cannot be compared with an ordering operator - only a number, "
              "a quoted string, a date-time, a date or a time can", what);
      return NULL;
    }
  }


  //
  // ~= and !~= take a POSIX extended regular expression (§ 7.2.3.2: RegExp as per IEEE 1003.2) - checked
  // here, as idPattern is: one that does not compile matched nothing, silently, and (?i) is not POSIX.
  // A q read back from storage was checked when it came in - and one stored before this check still
  // loads, matching what it matched.
  //
  if (((nodeP->term.op == LdQPattern) || (nodeP->term.op == LdQNotPattern)) && (nodeP->term.valueType == LdQString) && (mode != QParseStored))
  {
    char errBuf[160];

    if (ldRegexValid(nodeP->term.value.s, errBuf, sizeof(errBuf)) == false)
    {
      ldError(400, LD_ERROR_BAD_REQUEST_DATA, "Invalid q parameter",
              "'%s' is not a POSIX extended regular expression: %s", nodeP->term.value.s, errBuf);
      return NULL;
    }
  }


  // expandValues handling moved to ldExpandParams: at parse time, URL param
  // order may not have set expandValuesV yet, and term.attr is already in
  // expanded form — both sides need to be expanded for the match to work.
  *pp = p;
  return nodeP;
}



// -----------------------------------------------------------------------------
//
// parseAtom - parse: '(' expr ')' | term
//
static LdQNode* parseAtom(const char** pp, CorAlloc* kaP, QParseMode mode, int depth)
{
  skipWs(pp);

  if (**pp == '(')
  {
    (*pp)++;  // skip '('
    LdQNode* inner = parseOr(pp, kaP, mode, depth + 1);

    if (inner == NULL)
      return NULL;

    skipWs(pp);

    if (**pp != ')')
    {
      ldError(400, LD_ERROR_BAD_REQUEST_DATA, "Invalid q parameter", "missing ')' in q expression");
      return NULL;
    }
    (*pp)++;

    return inner;
  }

  return parseTerm(pp, kaP, mode, depth);
}



// -----------------------------------------------------------------------------
//
// groupAdd - add a child to an AND/OR group, growing the array if needed
//
static void groupAdd(LdQNode* groupP, LdQNode* childP, CorAlloc* kaP)
{
  if (groupP->group.count >= groupP->group.allocated)
  {
    int newAlloc = (groupP->group.allocated == 0) ? 4 : groupP->group.allocated * 2;
    LdQNode** newV = (LdQNode**) corAlloc(kaP, newAlloc * sizeof(LdQNode*));

    if (groupP->group.childV != NULL)
      memcpy(newV, groupP->group.childV, groupP->group.count * sizeof(LdQNode*));

    groupP->group.childV    = newV;
    groupP->group.allocated = newAlloc;
  }

  groupP->group.childV[groupP->group.count++] = childP;
}



// -----------------------------------------------------------------------------
//
// parseAnd - parse: atom *(';' atom)
//
static LdQNode* parseAnd(const char** pp, CorAlloc* kaP, QParseMode mode, int depth)
{
  LdQNode* left = parseAtom(pp, kaP, mode, depth);

  if (left == NULL)
    return NULL;

  skipWs(pp);

  if (**pp != ';')
    return left;  // single atom, no AND

  // Build AND group
  LdQNode* andP = (LdQNode*) corAlloc(kaP, sizeof(LdQNode));
  andP->type              = LdQAndNode;
  andP->group.childV      = NULL;
  andP->group.count       = 0;
  andP->group.allocated   = 0;

  groupAdd(andP, left, kaP);

  while (**pp == ';')
  {
    (*pp)++;  // skip ';'
    LdQNode* right = parseAtom(pp, kaP, mode, depth);

    if (right == NULL)
      return NULL;

    groupAdd(andP, right, kaP);
    skipWs(pp);
  }

  return andP;
}



// -----------------------------------------------------------------------------
//
// parseOr - parse: andExpr *('|' andExpr)
//
static LdQNode* parseOr(const char** pp, CorAlloc* kaP, QParseMode mode, int depth)
{
  if (depth > 100)                            // the depth corJson admits; every level is stack, here and wherever the tree is walked
  {
    ldError(400, LD_ERROR_BAD_REQUEST_DATA, "Invalid q parameter", "q expression nested deeper than 100 levels");
    return NULL;
  }

  LdQNode* left = parseAnd(pp, kaP, mode, depth);

  if (left == NULL)
    return NULL;

  skipWs(pp);

  if (**pp != '|')
    return left;  // single andExpr, no OR

  // Build OR group
  LdQNode* orP = (LdQNode*) corAlloc(kaP, sizeof(LdQNode));
  orP->type              = LdQOrNode;
  orP->group.childV      = NULL;
  orP->group.count       = 0;
  orP->group.allocated   = 0;

  groupAdd(orP, left, kaP);

  while (**pp == '|')
  {
    (*pp)++;  // skip '|'
    LdQNode* right = parseAnd(pp, kaP, mode, depth);

    if (right == NULL)
      return NULL;

    groupAdd(orP, right, kaP);
    skipWs(pp);
  }

  return orP;
}



// -----------------------------------------------------------------------------
//
// linkedDepth - deepest chain of nested LdQLinkedNodes (relationship follows)
// at/under a node. Computed once by ldQParse and cached on the root, so the
// q-vs-joinLevel check need not re-walk the tree.
//
static int linkedDepth(LdQNode* nodeP)
{
  if (nodeP->type == LdQLinkedNode)
    return 1 + linkedDepth(nodeP->linked.subQ);
  if (nodeP->type == LdQAndNode || nodeP->type == LdQOrNode)
  {
    int maxD = 0;
    for (int i = 0; i < nodeP->group.count; i++)
    {
      int d = linkedDepth(nodeP->group.childV[i]);
      if (d > maxD)
        maxD = d;
    }
    return maxD;
  }
  return 0;
}



// ldQParse - parse a ?q= expression into an expression tree
//
static LdQNode* qParse(const char* q, CorAlloc* kaP, QParseMode mode)
{
  if (q == NULL || q[0] == 0)
    return NULL;

  const char* p = q;

  LdQNode* root = parseOr(&p, kaP, mode, 0);

  if (root == NULL)
    return NULL;

  skipWs(&p);

  if (*p != 0)
  {
    ldError(400, LD_ERROR_BAD_REQUEST_DATA, "Invalid q parameter", "unexpected characters at end of q expression");
    return NULL;
  }

  // Bieffekt: cache the relationship-follow depth on the root for the
  // q-vs-joinLevel check (§ 7.7), so consumers need not re-walk the tree.
  root->linkedDepth = linkedDepth(root);

  return root;
}



// -----------------------------------------------------------------------------
//
// ldQParse - strict: every value must be a Value of the grammar
//
LdQNode* ldQParse(const char* q, CorAlloc* kaP)
{
  return qParse(q, kaP, QParseStrict);
}



// -----------------------------------------------------------------------------
//
// ldQParseStored - a q read back from where it was stored: resolved already, nothing expanded again
//
LdQNode* ldQParseStored(const char* q, CorAlloc* kaP)
{
  return qParse(q, kaP, QParseStored);
}



// -----------------------------------------------------------------------------
//
// ldQStripLinked - the DB-evaluable "layer 0" of a q expression
//
// A § 7.2.3 LinkedEntityRelation sub-query (q=rel{...}) cannot be evaluated by
// the storage layer — following the link to its (possibly distributed) target
// needs the broker. So the DB query must return an INCLUSIVE candidate set,
// with every linked sub-query deferred to the broker's post-filter
// (applyLinkedQPostFilter, which carries a fetcher). This returns a pruned
// copy of the tree with the linked layers removed, preserving boolean
// semantics — i.e. each linked node is treated as "true" (no DB constraint):
//
//   * term             → kept as-is (shared; the DB query only reads it)
//   * linked           → NULL          (no constraint — true)
//   * AND group        → AND of the non-NULL stripped children; all-NULL → NULL
//   * OR group         → if ANY branch strips to NULL (unconstrained), the whole
//                        OR matches everything → NULL; else OR of the children
//
// Returns NULL when the whole expression is unconstrained at the DB layer (the
// caller then queries with no q at all). The original tree is never mutated;
// the full q (with the linked layers) stays in corNgsild.qExpr for the
// post-filter.
//
LdQNode* ldQStripLinked(LdQNode* node, CorAlloc* kaP)
{
  if (node == NULL)
    return NULL;

  if (node->type == LdQTermNode)
    return node;

  if (node->type == LdQLinkedNode)
    return NULL;

  // AND / OR group
  LdQNode** keep = (LdQNode**) corAlloc(kaP, node->group.count * sizeof(LdQNode*));
  int       n    = 0;

  for (int i = 0; i < node->group.count; i++)
  {
    LdQNode* child = ldQStripLinked(node->group.childV[i], kaP);

    if (node->type == LdQOrNode && child == NULL)
      return NULL;                       // one OR branch is unconstrained → match all

    if (child != NULL)
      keep[n++] = child;                 // AND drops "true" (NULL) branches
  }

  if (n == 0)
    return NULL;
  if (n == 1)
    return keep[0];

  LdQNode* groupP = (LdQNode*) corAlloc(kaP, sizeof(LdQNode));
  groupP->type             = node->type;
  groupP->group.childV     = keep;
  groupP->group.count      = n;
  groupP->group.allocated  = node->group.count;
  groupP->linkedDepth      = 0;

  return groupP;
}
