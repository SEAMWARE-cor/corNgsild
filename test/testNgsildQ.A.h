#ifndef CORNGSILD_TEST_TESTNGSILDQ_A_H_
#define CORNGSILD_TEST_TESTNGSILDQ_A_H_

//
// FILE            testNgsildQ.A.h
//
// AUTHOR          Ken Zangelin
//
// Copyright 2026 Seamware
// SPDX-License-Identifier: Apache-2.0
//
#include <stdio.h>                      // snprintf
#include <string.h>                     // strlen, strcpy, strncmp

#include "testNgsild.A.h"               // VOCAB

#include "corNgsild/LdQ.h"              // LdQNode



// -----------------------------------------------------------------------------
//
// text - an expression tree, with everything in it, as text: "(a==N:5 AND b.c[d]~=S:x)"
//
static char  textBuf[8192];
static int   textLen;

static inline void add(const char* s)
{
  int len = strlen(s);

  if (textLen + len < (int) sizeof(textBuf))
  {
    strcpy(&textBuf[textLen], s);
    textLen += len;
  }
}

static inline void addName(const char* name)
{
  add((strncmp(name, VOCAB, sizeof(VOCAB) - 1) == 0) ? &name[sizeof(VOCAB) - 1] : name);
}

static inline void addNumber(double n)
{
  char buf[32];

  snprintf(buf, sizeof(buf), "%.17g", n);
  add(buf);
}

static inline void addNs(long long ns)
{
  char buf[32];

  snprintf(buf, sizeof(buf), "%lld", ns);
  add(buf);
}

static inline void addNode(LdQNode* nodeP)
{
  static const char* opV[] = { "", "", "==", "!=", ">", "<", ">=", "<=", "~=", "!~=" };

  if (nodeP->type == LdQLinkedNode)
  {
    addName(nodeP->linked.relName);
    add("{");
    addNode(nodeP->linked.subQ);
    add("}");
    return;
  }
  if (nodeP->type != LdQTermNode)
  {
    add("(");
    for (int ix = 0; ix < nodeP->group.count; ix++)
    {
      if (ix > 0)
        add((nodeP->type == LdQAndNode) ? " AND " : " OR ");
      addNode(nodeP->group.childV[ix]);
    }
    add(")");
    return;
  }

  LdQTerm* termP = &nodeP->term;

  if (termP->op == LdQNotExists)
    add("!");
  addName(termP->attr);
  for (int ix = 0; ix < termP->subPathN; ix++)
  {
    add(".");
    addName(termP->subPathV[ix]);
  }
  if (termP->memberLeaf == true)
    add("(member)");
  for (int ix = 0; ix < termP->valuePathN; ix++)
  {
    add((ix == 0) ? "[" : ".");
    addName(termP->valuePathV[ix]);
  }
  if (termP->valuePathN > 0)
    add("]");
  add(opV[termP->op]);

  switch (termP->valueType)
  {
  case LdQNoValue:    break;
  case LdQNumber:     add("N:"); addNumber(termP->value.n); break;
  case LdQString:     add("S:"); add(termP->value.s); break;
  case LdQBool:       add(termP->value.b ? "true" : "false"); break;
  case LdQDateTime:   add("T:"); addNs(termP->value.ns); break;
  case LdQRange:      add("N:"); addNumber(termP->value.numRange.lo); add(".."); addNumber(termP->value.numRange.hi); break;
  case LdQDateRange:  add("T:"); addNs(termP->value.dateRange.loNs); add(".."); addNs(termP->value.dateRange.hiNs); break;
  case LdQValueList:
    add("L");
    for (int ix = 0; ix < termP->value.list.count; ix++)
    {
      static const char* typeV[] = { "?", "N", "S", "B", "T" };
      add(":");
      add(typeV[termP->value.list.itemTypeV[ix]]);
      if ((termP->value.list.quotedTimeV != NULL) && (termP->value.list.quotedTimeV[ix] == true))
        add("t");
      add(":");
      add(termP->value.list.values[ix]);
    }
  }
  if (termP->quotedTime == true)
  {
    add("/T:");
    addNs(termP->quotedNs);
  }
  if (termP->timeOfDay == true)
  {
    add("/D:");
    addNs(termP->timeOfDayNs);
  }
}

static inline const char* treeText(LdQNode* nodeP)
{
  if (nodeP == NULL)
    return NULL;

  textBuf[0] = 0;
  textLen    = 0;
  addNode(nodeP);
  return textBuf;
}

#endif  // CORNGSILD_TEST_TESTNGSILDQ_A_H_
