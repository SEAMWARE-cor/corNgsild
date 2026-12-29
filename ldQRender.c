//
// FILE            ldQRender.c
//
// AUTHOR          Ken Zangelin
//
// Copyright 2026 Seamware
// SPDX-License-Identifier: Apache-2.0
//
// Render a parsed LdQNode tree back to a q-filter string.
//
#include <stdio.h>                                     // snprintf, sprintf
#include <stdlib.h>                                    // strtod
#include <string.h>                                    // strlen, strchr, strcmp, memcpy

#include "corBase/corTimeIso.h"                        // corTimeIso
#include "corAlloc/CorAlloc.h"                         // CorAlloc
#include "corAlloc/corAlloc.h"                         // corAlloc
#include "corJsonld/CorLdContext.h"                      // CorLdContext
#include "corJsonld/corLdCompact.h"                      // corLdCompact
#include "corJsonld/corLdExpand.h"                       // corLdAlreadyExpanded

#include "corNgsild/LdQ.h"                              // LdQNode, LdQTerm
#include "corNgsild/ldQRender.h"                        // Own interface



// -----------------------------------------------------------------------------
//
// isQGrammarChar - true for characters that are structural in the q grammar
//
// These would be mis-parsed if they appeared raw inside an attribute name or a
// value-path member: the term/expression delimiters, the sub-attribute path '.',
// the value-path '[' ']', the operators and the string delimiter. And '%': ldQParse
// decodes a name, so a raw %41 of an IRI would come back as 'A'.
//
static bool isQGrammarChar(unsigned char c)
{
  return (c == '.' || c == '[' || c == ']' || c == '(' || c == ')' ||
          c == '{' || c == '}' || c == ';' || c == '|' || c == ',' ||
          c == '=' || c == '!' || c == '<' || c == '>' || c == '~' ||
          c == '"' || c == ' ' || c == '%');
}



// -----------------------------------------------------------------------------
//
// urlEncode - percent-encode a string (allocates via corAlloc)
//
// qGrammarOnly = false: full encoding — everything except the RFC 3986 unreserved
//   set (A-Z a-z 0-9 - _ ~). Used when the q is rendered into a URL (forwarding).
// qGrammarOnly = true: encode ONLY the q-grammar-significant characters, leaving
//   URL-reserved chars (':' '/' '#' …) raw. Used when the q is rendered into a
//   response BODY, where there is no URL-transport reason to encode but the
//   q-grammar ambiguity (a dot meaning sub-attribute path) still must be removed.
//
static char* urlEncode(const char* s, CorAlloc* allocP, bool qGrammarOnly)
{
  // Worst case: every char becomes %XX (3x expansion)
  int   len    = strlen(s);
  int   outLen = len * 3 + 1;
  char* out    = (char*) corAlloc(allocP, outLen);
  char* p      = out;

  if (out == NULL)
    return NULL;

  for (int i = 0; i < len; i++)
  {
    unsigned char c = (unsigned char) s[i];

    bool encode;
    if (qGrammarOnly)
      encode = isQGrammarChar(c);
    else
      encode = !((c >= 'A' && c <= 'Z') || (c >= 'a' && c <= 'z') || (c >= '0' && c <= '9')
                 || c == '-' || c == '_' || c == '~');

    if (encode)
      p += sprintf(p, "%%%02X", c);
    else
      *p++ = c;
  }

  *p = 0;
  return out;
}



static CorLdContext storageMode;   // a marker, never a context: "render the stored form"



// -----------------------------------------------------------------------------
//
// storageEncode - an expanded attribute name as a STORED q carries it
//
// A subscription's q is stored with its attribute names EXPANDED: the short name is only an
// alias, valid in the @context it came with, and the stored q outlives that request - the
// caches parse it again at every restart, with no context at all. But an IRI's own dots are
// the q-grammar's sub-attribute separator, so raw, "https://uri.etsi.org/.../speed" parses as
// an attribute "https://uri" with a path "etsi", "org/...".
//
// So every dot of the IRI is written as '^', which a valid IRI never contains (RFC 3986 has no
// raw '^') and the q grammar does not use; ldQParse turns it back into a dot. Same length as the
// IRI - the common case, a dotted host name and nothing else. Any OTHER q-grammar character in
// the IRI ('=', ';', ',', ...: legal in an IRI, rare in an attribute name) is %-encoded, which
// ldQParse already decodes.
//
// A value-path member stored as the client sent it (jsonKeys, langProperties) is no IRI - it has no ':' - and
// ldQParse leaves a '^' of it alone: its dots are %-encoded.
//
static const char* storageEncode(const char* iri, CorAlloc* allocP)
{
  bool  isIri = (strchr(iri, ':') != NULL);
  bool  other = false;

  for (const char* p = iri; *p != 0; ++p)
  {
    if (((*p != '.') || (isIri == false)) && isQGrammarChar((unsigned char) *p))
    {
      other = true;
      break;
    }
  }

  int   len = strlen(iri);
  char* out = (char*) corAlloc(allocP, (other == true) ? 3 * len + 1 : len + 1);
  char* o   = out;

  if (out == NULL)
    return NULL;

  for (const char* p = iri; *p != 0; ++p)
  {
    unsigned char c = (unsigned char) *p;

    if ((c == '.') && (isIri == true))
      *o++ = '^';
    else if (isQGrammarChar(c))
      o += sprintf(o, "%%%02X", c);
    else
      *o++ = c;
  }

  *o = 0;
  return out;
}



// -----------------------------------------------------------------------------
//
// ldCompactOrEncode - compact an IRI against the @context, URL-encode if uncompactable
//
// For a URL (qGrammarOnly false) a short name is encoded too when it needs to be: @vocab makes a name of anything.
//
const char* ldCompactOrEncode(const char* iri, CorLdContext* contextP, CorAlloc* allocP, bool qGrammarOnly)
{
  // The STORED form of a q (ldQRenderStored, see storageEncode)
  if (contextP == &storageMode)
    return storageEncode(iri, allocP);

  // No context: the raw IRI unchanged
  if (contextP == NULL)
    return iri;

  const char* compacted = corLdCompact(contextP, iri, allocP);

  // corLdCompact's contract: returns a different pointer for an actual short
  // term, returns iri unchanged otherwise. Belt-and-suspenders, also reject
  // any result that is itself still an IRI (urn:, http://, https://) — a
  // future corLdCompact change that re-emits an IRI form mustn't slip past.
  if (compacted != NULL && compacted != iri && corLdAlreadyExpanded(compacted) == false)
  {
    // A short name with the grammar's own characters in it: the member "b.c" of a JSON object is not c inside b
    for (const char* p = compacted; *p != 0; ++p)
    {
      if (isQGrammarChar((unsigned char) *p))
        return urlEncode(compacted, allocP, qGrammarOnly);
    }

    // ... or, in a URL, with what a URL cannot carry
    if ((qGrammarOnly == false) && (compacted[strspn(compacted, "ABCDEFGHIJKLMNOPQRSTUVWXYZabcdefghijklmnopqrstuvwxyz0123456789-_~:")] != 0))
      return urlEncode(compacted, allocP, false);

    return compacted;
  }

  // Can't compact — percent-encode the IRI. In a response body only the
  // q-grammar chars are encoded; for a forward URL the whole IRI is encoded.
  return urlEncode(iri, allocP, qGrammarOnly);
}



// -----------------------------------------------------------------------------
//
// opToString - render an operator
//
static const char* opToString(LdQOperator op)
{
  switch (op)
  {
  case LdQEqual:      return "==";
  case LdQUnequal:    return "!=";
  case LdQGreater:    return ">";
  case LdQLess:       return "<";
  case LdQGreaterEq:  return ">=";
  case LdQLessEq:     return "<=";
  case LdQPattern:    return "~=";
  case LdQNotPattern: return "!~=";
  case LdQExists:     break;
  case LdQNotExists:  break;      // rendered as a '!' prefix on the attribute, not an infix op
  }
  return "";
}



// -----------------------------------------------------------------------------
//
// QRender - the text so far, and what the whole tree is rendered with
//
typedef struct QRender
{
  CorLdContext*  contextP;
  CorAlloc*      allocP;
  bool           qGrammarOnly;
  char**         cvV;            // the (expanded) attributes whose string values are compacted - or NULL
  char*          buf;
  int            size;
  int            len;
  bool           failed;         // out of memory: there is no text
} QRender;



// -----------------------------------------------------------------------------
//
// add - append 'len' bytes, in a buffer twice the size if need be
//
static void add(QRender* rP, const char* s, int len)
{
  if (rP->failed == true)
    return;

  if (rP->len + len >= rP->size)
  {
    int   size = 2 * (rP->len + len) + 512;
    char* buf  = (char*) corAlloc(rP->allocP, size);

    if (buf == NULL)
    {
      rP->failed = true;
      return;
    }

    if (rP->len > 0)
      memcpy(buf, rP->buf, rP->len);
    rP->buf  = buf;
    rP->size = size;
  }

  memcpy(&rP->buf[rP->len], s, len);
  rP->len          += len;
  rP->buf[rP->len]  = 0;
}



// -----------------------------------------------------------------------------
//
// addText - append a string; NULL is a string there was no memory for
//
static void addText(QRender* rP, const char* s)
{
  if (s == NULL)
    rP->failed = true;
  else
    add(rP, s, strlen(s));
}



// -----------------------------------------------------------------------------
//
// addName - append an attribute name, compacted or %-encoded: IRI dots become %2E, keeping the raw '.' the path separator
//
static void addName(QRender* rP, const char* name)
{
  addText(rP, ldCompactOrEncode(name, rP->contextP, rP->allocP, rP->qGrammarOnly));
}



// -----------------------------------------------------------------------------
//
// addNumber - append a number: the shortest text that reads back as the same double
//
static void addNumber(QRender* rP, double n)
{
  char buf[40];

  for (int digits = 15; digits <= 17; digits++)
  {
    snprintf(buf, sizeof(buf), "%.*g", digits, n);
    if (strtod(buf, NULL) == n)
      break;
  }
  addText(rP, buf);
}



// -----------------------------------------------------------------------------
//
// addString - append a String value, between quotes
//
// The grammar has no escape for a '"' inside the quotes. A string with one in it came without quotes - a pattern, a
// URI - and that is how it is rendered.
//
static void addString(QRender* rP, const char* s, bool compactValues)
{
  if (compactValues == true)
    s = corLdCompact(rP->contextP, s, rP->allocP);

  bool quote = (strchr(s, '"') == NULL);

  if (quote == true)
    add(rP, "\"", 1);
  addText(rP, s);
  if (quote == true)
    add(rP, "\"", 1);
}



// -----------------------------------------------------------------------------
//
// renderTerm - render a single term
//
static void renderTerm(QRender* rP, LdQTerm* term)
{
  if (term->op == LdQNotExists)
    add(rP, "!", 1);

  //
  // § 7.2.3 attrPath: the attribute and the sub-attribute segments
  //
  addName(rP, term->attr);
  for (int ix = 0; ix < term->subPathN; ix++)
  {
    add(rP, ".", 1);
    addName(rP, term->subPathV[ix]);
  }

  //
  // § 7.2.3 "[...]" — value-path members are terms (expanded by ldQParse), so they
  // are compacted back like the sub-attribute segments above. "*" is the wildcard, rendered as it is.
  //
  if (term->valuePathN > 0)
  {
    add(rP, "[", 1);
    for (int ix = 0; ix < term->valuePathN; ix++)
    {
      if (ix > 0)
        add(rP, ".", 1);
      if (strcmp(term->valuePathV[ix], "*") == 0)
        add(rP, "*", 1);
      else
        addName(rP, term->valuePathV[ix]);
    }
    add(rP, "]", 1);
  }

  addText(rP, opToString(term->op));

  //
  // cvV: the (expanded) attributes whose string values were EXPANDED because expandValues named them
  // - a stored Subscription's q. The client sent them compact and gets them back compact.
  //
  bool compactValues = false;
  for (int ix = 0; (rP->cvV != NULL) && (rP->cvV[ix] != NULL); ix++)
  {
    if (strcmp(rP->cvV[ix], term->attr) == 0)
    {
      compactValues = true;
      break;
    }
  }

  switch (term->valueType)
  {
  case LdQNumber:
    addNumber(rP, term->value.n);
    break;

  case LdQString:
    addString(rP, term->value.s, compactValues);
    break;

  case LdQBool:
    addText(rP, (term->value.b == true) ? "true" : "false");
    break;

  case LdQRange:
    addNumber(rP, term->value.numRange.lo);
    add(rP, "..", 2);
    addNumber(rP, term->value.numRange.hi);
    break;

  case LdQDateRange:
    addText(rP, term->value.dateRange.lo);
    add(rP, "..", 2);
    addText(rP, term->value.dateRange.hi);
    break;

  case LdQValueList:
    for (int ix = 0; ix < term->value.list.count; ix++)
    {
      if (ix > 0)
        add(rP, ",", 1);
      if (term->value.list.itemTypeV[ix] == LdQString)
        addString(rP, term->value.list.values[ix], compactValues);
      else
        addText(rP, term->value.list.values[ix]);
    }
    break;

  case LdQDateTime:
  {
    // Render back to the ISO 8601 string it was parsed from — emitting the raw nanosecond integer would re-parse
    // as a Number (semantics silently changed). Every digit there is: this is the client's own filter value.
    char isoBuf[40];
    corTimeIso(term->value.ns, 9, true, isoBuf);
    addText(rP, isoBuf);
    break;
  }

  case LdQNoValue:             // LdQExists and LdQNotExists
    break;
  }
}



// -----------------------------------------------------------------------------
//
// renderNode - recursively render a node
//
static void renderNode(QRender* rP, LdQNode* nodeP)
{
  if (nodeP->type == LdQTermNode)
  {
    renderTerm(rP, &nodeP->term);
    return;
  }

  if (nodeP->type == LdQLinkedNode)
  {
    // § 7.2.3 LinkedEntityRelation: attrName "{" sub-q "}"
    addName(rP, nodeP->linked.relName);
    add(rP, "{", 1);
    renderNode(rP, nodeP->linked.subQ);
    add(rP, "}", 1);
    return;
  }

  for (int ix = 0; ix < nodeP->group.count; ix++)
  {
    LdQNode* childP = nodeP->group.childV[ix];
    bool     group  = ((childP->type == LdQAndNode) || (childP->type == LdQOrNode)) && (childP->type != nodeP->type);

    if (ix > 0)
      add(rP, (nodeP->type == LdQAndNode) ? ";" : "|", 1);

    // A group of the other operator: a;(b|c) is not a;b|c - while (a;b);c is a;b;c
    if (group == true)
      add(rP, "(", 1);
    renderNode(rP, childP);
    if (group == true)
      add(rP, ")", 1);
  }
}



// -----------------------------------------------------------------------------
//
// ldQRender -
//
char* ldQRender(LdQNode* nodeP, CorLdContext* contextP, CorAlloc* allocP, bool qGrammarOnly)
{
  return ldQRenderCompactValues(nodeP, contextP, allocP, qGrammarOnly, NULL);
}



// -----------------------------------------------------------------------------
//
// ldQRenderCompactValues - ldQRender, plus the string values of the attributes cvV names compacted
//
char* ldQRenderCompactValues(LdQNode* nodeP, CorLdContext* contextP, CorAlloc* allocP, bool qGrammarOnly, char** cvV)
{
  if (nodeP == NULL)
    return NULL;

  QRender render = { contextP, allocP, qGrammarOnly, cvV, NULL, 0, 0, false };

  renderNode(&render, nodeP);
  return (render.failed == true) ? NULL : render.buf;
}



// -----------------------------------------------------------------------------
//
// ldQRenderStored - a q as it is STORED: attribute names expanded, their dots as '^'
//
// See storageEncode. What ldQParse reads back with no @context at all.
//
char* ldQRenderStored(LdQNode* nodeP, CorAlloc* allocP)
{
  return ldQRender(nodeP, &storageMode, allocP, true);
}
