//
// FILE            ldEntityMatchTest.c
//
// AUTHOR          Ken Zangelin
//
// Copyright 2026 Seamware
// SPDX-License-Identifier: Apache-2.0
// Does an entity match a type selection, a scope query, entity selectors, a q? (TS 104-175 § 7.2)
#include "testNgsild.B.h"               // bTree, bDb, bError

#include "corNgsild/ldEntityMatch.h"    // ldEntityMatch*
#include "corNgsild/ldQExpandValues.h"  // ldQRawValuePaths
#include "corNgsild/ldQParse.h"         // ldQParse



// -----------------------------------------------------------------------------
//
// type, scopeQ, the entities[] of a subscription
//
static bool typeMatch(const char* type, const char* selection)
{
  bInit();
  LdTypeExpr* exprP = ldTypeExprParse(selection, &corRest.kalloc);
  COR_CHECK(exprP != NULL);
  return ldEntityMatchType((type == NULL) ? NULL : bTree(type), exprP);
}

COR_TEST(types)
{
  COR_CHECK(typeMatch("'^A'",           "A"));
  COR_CHECK(typeMatch("'^A'",           "B")       == false);
  COR_CHECK(typeMatch("'^A'",           "B,A"));
  COR_CHECK(typeMatch("['^A','^B']",    "B"));
  COR_CHECK(typeMatch("['^A','^B']",    "(A;B)"));
  COR_CHECK(typeMatch("['^A','^B']",    "(A;C)")   == false);
  COR_CHECK(typeMatch("['^A','^B']",    "(A;C),B"));
  COR_CHECK(typeMatch("[7]",            "A")       == false);
  COR_CHECK(typeMatch("7",              "A")       == false);
  COR_CHECK(typeMatch(NULL,             "A")       == false);
}

COR_TEST(typePatterns)
{
  regex_t re;
  bInit();
  COR_CHECK(regcomp(&re, "^Bui", REG_EXTENDED) == 0);
  COR_CHECK(ldEntityMatchTypePattern(&re, bTree("'^Building'"), NULL, &corRest.kalloc));
  COR_CHECK(ldEntityMatchTypePattern(&re, bTree("'^Room'"), NULL, &corRest.kalloc) == false);
  COR_CHECK(ldEntityMatchTypePattern(&re, bTree("[7,'^Room','^Building']"), NULL, &corRest.kalloc));
  COR_CHECK(ldEntityMatchTypePattern(&re, bTree("[7,'^Room']"), NULL, &corRest.kalloc) == false);
  COR_CHECK(ldEntityMatchTypePattern(&re, bTree("7"), NULL, &corRest.kalloc) == false);
  COR_CHECK(ldEntityMatchTypePattern(&re, NULL, NULL, &corRest.kalloc) == false);
  COR_CHECK(ldEntityMatchTypePattern(&re, bTree("'^Building'"), CORLD_CORE_CONTEXT_URL, &corRest.kalloc));
  regfree(&re);
}

static bool scopeMatch(const char* scope, const char* scopeQ)
{
  bInit();
  LdScopeExpr* exprP = ldScopeExprParse(scopeQ, &corRest.kalloc);
  COR_CHECK(exprP != NULL);
  return ldEntityMatchScope((scope == NULL) ? NULL : bTree(scope), exprP);
}

COR_TEST(scopes)
{
  COR_CHECK(scopeMatch("'/a/b'",        "/a/b"));
  COR_CHECK(scopeMatch("'/a/b'",        "/a")          == false);
  COR_CHECK(scopeMatch("'/a/b'",        "/a/+"));
  COR_CHECK(scopeMatch("'/a/b/c'",      "/a/#"));
  COR_CHECK(scopeMatch("['/a','/b']",   "/b"));
  COR_CHECK(scopeMatch("['/a','/b']",   "(/a;/b)"));
  COR_CHECK(scopeMatch("['/a','/b']",   "(/a;/c)")       == false);
  COR_CHECK(scopeMatch("['/a','/b']",   "/c,/b"));
  COR_CHECK(scopeMatch("[7]",           "/b")          == false);
  COR_CHECK(scopeMatch("7",             "/b")          == false);
  COR_CHECK(scopeMatch(NULL,            "/b")          == false);
}

COR_TEST(selectors)
{
  bInit();
  char*            idV[] = { (char*) "urn:1", (char*) "urn:2", NULL };
  CorNode*         typeP = bTree("'^A'");
  LdEntitySelector selV[3];

  memset(selV, 0, sizeof(selV));
  selV[0].idV       = idV;
  selV[0].typeExpr  = ldTypeExprParse("A", &corRest.kalloc);
  selV[1].idPattern = (char*) "^urn:x";
  selV[2].typeExpr  = ldTypeExprParse("B", &corRest.kalloc);

  COR_CHECK(ldEntityMatchSelectors("urn:x1", typeP, selV, 3) == false);                   // not compiled
  COR_CHECK(ldEntitySelectorsCompile(selV, 3));
  COR_CHECK(ldEntityMatchSelectors("urn:2",  typeP, selV, 3));
  COR_CHECK(ldEntityMatchSelectors("urn:x1", typeP, selV, 3));
  COR_CHECK(ldEntityMatchSelectors("urn:3",  typeP, selV, 3) == false);
  COR_CHECK(ldEntityMatchSelectors("urn:3",  bTree("'^B'"), selV, 3));
  COR_CHECK(ldEntityMatchSelectors("urn:1",  bTree("'^C'"), selV, 3) == false);
  COR_CHECK(ldEntityMatchSelectors(NULL,     typeP, selV, 3) == false);
  ldEntitySelectorsRelease(selV, 3);
  ldEntitySelectorsRelease(selV, 3);

  selV[2].idPattern = (char*) "([";
  COR_CHECK(ldEntitySelectorsCompile(selV, 3) == false);
  COR_CHECK(ldEntityMatchSelectors("urn:x1", typeP, selV, 3));
  COR_CHECK(ldEntityMatchSelectors("([",     bTree("'^B'"), selV, 3) == false);
  ldEntitySelectorsRelease(selV, 3);
}



// -----------------------------------------------------------------------------
//
// q
//
static CorNode* entityP;

static bool q(const char* text)
{
  char buf[256];
  int  ix = 0;
  for (; text[ix] != 0; ix++)
    buf[ix] = (text[ix] == '\'') ? '"' : text[ix];
  buf[ix] = 0;

  LdQNode* nodeP = ldQParse(buf, &corRest.kalloc);
  if (nodeP == NULL)
  {
    COR_CHECK_STR(text, bError());
    return false;
  }
  char* rawV[] = { (char*) B_PREFIX "l", (char*) B_PREFIX "j", NULL };                    // langProperties, jsonKeys
  ldQRawValuePaths(nodeP, rawV);
  return ldEntityMatchQ(entityP, nodeP);
}

static void all(bool expected, const char** qV)         // every q of the list
{
  for (int ix = 0; qV[ix] != NULL; ix++)
  {
    if (q(qV[ix]) != expected)
      COR_CHECK_STR(qV[ix], expected ? "a match" : "no match");
  }
}
#define YES(...)  do { const char* qV[] = { __VA_ARGS__, NULL }; all(true,  qV); } while (0)
#define NO(...)   do { const char* qV[] = { __VA_ARGS__, NULL }; all(false, qV); } while (0)

COR_TEST(qScalars)
{
  entityP = bDb("{'id':'urn:E1','type':'T','n':{'type':'Property','value':5},'f':{'type':'Property','value':2.5},'s':{'type':'Property','value':'mid'},'b':{'type':'Property','value':true},"
                "'z':{'type':'Property','value':null}}");
  YES("n", "n==5", "n!=6", "n>4", "n<6", "n>=5", "n<=5", "n==1..5", "n==5..9", "n!=6..9", "n==4,5", "n!=4,6", "f==2.5", "f>2", "f==2..3", "f==2.5,'x'");
  NO("n==6", "n!=5", "n>5", "n<5", "n>=6", "n<=4", "n==6..9", "n!=1..5", "n==4,6", "n!=4,5", "f==2");
  YES("s=='mid'", "s!='x'", "s>'a'", "s<'z'", "s>='mid'", "s<='mid'", "s~=^m", "s!~=^x", "s=='a','mid'", "s!='a','b'");
  NO("s=='x'", "s!='mid'", "s>'z'", "s<'a'", "s>='z'", "s<='a'", "s~=^x", "s!~=^m", "s=='a','b'", "s!='a','mid'");
  YES("b==true", "b!=false", "b==true,7", "b!=false,7");
  NO("b==false", "b!=true", "b==false,7", "b!=true,7");
  YES("!x", "!x.y", "!x[y]", "!n.y", "!n[y]", "!n.y.z");
  NO("x", "!n", "x==1", "x!=1", "x!~=a", "n.y", "n.y!=1", "n[y]", "n[y]!=1", "x.y!=1", "n.y.z==1", "x~=a");
  YES("n==5;s=='mid'", "n==6|s=='mid'", "(n==6|n==5);b==true");
  NO("n==5;s=='x'", "n==6|s=='x'");
  COR_CHECK(ldEntityMatchQ(entityP, NULL));
}

COR_TEST(qTypesThatDiffer)                              // "considered unequal", and otherwise "not matching"
{
  entityP = bDb("{'id':'urn:E1','type':'T','n':{'type':'Property','value':5},'s':{'type':'Property','value':'5'},'b':{'type':'Property','value':true},'o':{'type':'Property','value':{'a':1}}}");
  YES("n!='5'", "n!=true", "n!=2026-01-01T00:00:00Z", "n!='5','x'", "n!=2026-01-01T00:00:00Z..2026-01-02T00:00:00Z");
  YES("s!=5", "s!=true", "s!=2026-01-01T00:00:00Z", "s!=1..9", "s!=5,6", "s!=2026-01-01T00:00:00Z..2026-01-02T00:00:00Z", "b!=1", "b!='true'", "o!=1", "o!='a'");
  NO("n=='5'", "n==true", "n==2026-01-01T00:00:00Z", "n=='5','x'", "n>'4'", "n~=5", "n!~=6", "b!~=x", "o!~=x");
  YES("n!='2026-01-01T00:00:00Z'", "n!=1970-01-01T00:00:00.000000005Z");
  NO("n<2026-01-01T00:00:00Z", "n<'2026-01-01T00:00:00Z'", "n==1970-01-01T00:00:00.000000005Z", "n==1970-01-01T00:00:00Z..2026-01-01T00:00:00Z", "n=='1970-01-01T00:00:00.000000005Z','x'");
  NO("s==5", "s==true", "s==1..9", "s>4", "s<6", "s==5,6", "s>2025-01-01T00:00:00Z", "b==1", "b=='true'", "o==1");
}

COR_TEST(qOperatorsThatDoNotApply)                      // no q can say these: the parser refuses them
{
  const char* qV[] = { "n==5", "s=='mid'", "b==true", "o==true", "a==1", "a=='x'", "a==true", "createdAt==" "2026-01-01T00:00:00Z", "createdAt==2026-01-01T00:00:00Z..2027-01-01T00:00:00Z", "n==1..5", "a==1..5",
                       "createdAt=='2026-01-01T00:00:00Z','x'" };
  entityP = bDb("{'id':'urn:E1','type':'T','n':{'type':'Property','value':5},'s':{'type':'Property','value':'mid'},'b':{'type':'Property','value':true},'a':{'type':'Property','value':[1,true]}}");
  for (int ix = 0; ix < 12; ix++)
  {
    char buf[128];
    int  c = 0;
    for (; qV[ix][c] != 0; c++)
      buf[c] = (qV[ix][c] == '\'') ? '"' : qV[ix][c];
    buf[c] = 0;
    LdQNode* nodeP = ldQParse(buf, &corRest.kalloc);
    nodeP->term.op = (nodeP->term.valueType == LdQString) ? (LdQOperator) 99 : LdQPattern;
    if (ldEntityMatchQ(entityP, nodeP) == true)
      COR_CHECK_STR(qV[ix], "no match");
  }

  LdQNode* nodeP = ldQParse("n", &corRest.kalloc);
  nodeP->term.op = LdQEqual;                                                              // without a value
  COR_CHECK(ldEntityMatchQ(entityP, nodeP) == false);
  nodeP->term.op        = LdQPattern;
  nodeP->term.valueType = LdQString;
  nodeP->term.value.s   = (char*) "([";                                                   // no regular expression
  nodeP->term.attr      = (char*) B_PREFIX "s";
  COR_CHECK(ldEntityMatchQ(entityP, nodeP) == false);
  nodeP->type = (LdQNodeType) 99;
  COR_CHECK(ldEntityMatchQ(entityP, nodeP) == false);
}

COR_TEST(qArrays)                                       // "is included in the target value, and the latter is an array"
{
  entityP = bDb("{'id':'urn:E1','type':'T','n':{'type':'Property','value':[1,2.5,'x',true]},'s':{'type':'ListProperty','valueList':['a','b']},'e':{'type':'Property','value':[]},'i':{'type':'Property','value':[1,2]}}");
  YES("n==1", "n==2.5", "n=='x'", "n==true", "n!=3", "n!='y'", "n!=false", "n==2..3", "n!=5..6", "n==7,1", "n=='y','x'", "n==false,true", "n!=7,8", "n~=x", "n!~=y");
  NO("n==3", "n=='y'", "n==false", "n!=1", "n!='x'", "n!=true", "n==5..6", "n!=2..3", "n==7,8", "n!=7,1", "n>0", "n<9", "n>'a'", "n~=y", "n!~=x");
  YES("s=='a'", "s!='c'", "s~=a", "s=='c','b'", "e!=1", "e");
  NO("s=='c'", "s!='a'", "s!~=a", "i~=1", "i!~=x", "e==1", "e!~=x");
}

COR_TEST(qValuePaths)
{
  entityP = bDb("{'id':'urn:E1','type':'T','o':{'type':'Property','value':{'city':'Berlin','geo':{'x':1}}},"
                "'a':{'type':'Property','value':[{'city':'London','n':1},{'city':'Paris'},7,{'city':'Berlin','in':[{'k':1},{'k':2}]}]},"
                "'j':{'type':'JsonProperty','json':[{'city':'Rome'},{'city':['Oslo','Bern']}]}}");
  YES("o[city]", "o[city]=='Berlin'", "o[city]!='x'", "o[geo.x]==1", "!o[geo.y]", "!o[city.x]", "o[city]=='Tokyo','Berlin'", "o[city]~=^Ber");
  NO("o[city]=='x'", "!o[city]", "o[geo.y]", "o[geo.y]==1", "o[geo.y]!=1", "o[city.x]!=1", "o[*]=='Berlin'", "o[geo.*]==1");
  YES("a[city]=='Berlin'", "a[city]=='London'", "a[city]=='Berlin','Tokyo'", "a[city]!='Oslo'", "a[city]", "a[n]==1", "a[n]", "a[n]!=2", "a[in.k]==2", "!a[x]", "!a[in.x]", "j[city]=='Bern'", "j[city]=='Rome'", "a[city]!~=^O");
  NO("a[city]=='Oslo'", "a[city]!='Paris'", "a[x]", "a[x]!=1", "a[x]==1", "!a[n]", "a[in.k]==3", "a[in.k]!=2", "j[city]!='Oslo'", "a[city]!~=^P");
}

COR_TEST(qLanguages)
{
  entityP = bDb("{'id':'urn:E1','type':'T','l':{'type':'LanguageProperty','languageMap':{'fr':'pain','de':['Brot','Schmerz']}},'p':{'type':'Property','value':{'fr':'pain'}}}");
  YES("l[fr]=='pain'", "l[de]=='Brot'", "l[*]=='pain'", "l[*]=='Schmerz'", "l[*]!='bread'", "l[*]", "l[*]~=^Sch", "l[*]!~=x");
  NO("l[de]=='pain'", "l[*]=='bread'", "l[*]!='Brot'", "!l[*]", "l[*]!~=pain", "p[*]", "p[*]=='pain'");
  YES("!p[*]");
}

COR_TEST(qSubAttributes)
{
  entityP = bDb("{'id':'urn:E1','type':'T','P':{'type':'Property','value':1,'unitCode':'MTR','valueType':'x','Q':{'type':'Property','value':2,'R':{'type':'Property','value':{'k':'v'}}},"
                "'S':{'type':'Relationship','object':'urn:a:b'},'L':{'type':'LanguageProperty','languageMap':{'en':'x'}}}}");
  YES("P.Q", "P.Q==2", "P.Q!=3", "P.Q.R[k]=='v'", "!P.Q.X", "!P.X.Y", "P.unitCode=='MTR'", "P.unitCode!='CEL'", "P.S=='urn:a:b'", "P.L[*]=='x'");
  NO("P.Q==3", "!P.Q", "P.Q.X", "P.X.Y==1", "P.unitCode=='CEL'", "P.S>'a'", "P.unitCode>'Z'");
}

COR_TEST(qRelationships)                                // equal and unequal only
{
  entityP = bDb("{'id':'urn:E1','type':'T','r':{'type':'Relationship','object':'urn:a:b'},'m':{'type':'Relationship','object':['urn:a:b','urn:a:c']},"
                "'l':{'type':'ListRelationship','objectList':['urn:a:b','urn:a:c']}}");
  YES("r", "r=='urn:a:b'", "r!='urn:x'", "r=='urn:x','urn:a:b'", "m=='urn:a:c'", "l=='urn:a:c'", "l!='urn:x'", "l=='urn:x','urn:a:c'");
  NO("r>'a'", "r<'z'", "r>='urn:a:b'", "r~=urn", "r!~=x", "m!='urn:a:c'", "l~=urn");
}

COR_TEST(qTimes)
{
  entityP = bDb("{'id':'urn:E1','type':'T','expiresAt':'2023-11-14T22:13:20Z','P':{'type':'Property','value':1,'observedAt':'2023-11-14T22:13:20Z'}}");      // all of them T0
#define T    "2023-11-14T22:13:20Z"
#define PAST "2020-01-01T00:00:00Z"
#define NEXT "2030-01-01T00:00:00Z"
  const char* pathV[] = { "createdAt", "modifiedAt", "expiresAt", "P.observedAt", "P.createdAt", "P.modifiedAt" };
  const char* yesV[]  =
  {
    "", "==" T, "=='" T "'", "!=" PAST, ">" PAST, "<" NEXT, ">=" T, "<=" T, ">'" PAST "'", "==" PAST ".." NEXT, "!=" PAST ".." PAST, "=='" PAST "','" T "'", "!='" PAST "','" NEXT "'",
    "!='x'", "!=5", "!=true", "!=1..5", "!='x','y'"
  };
  const char* noV[] =
  {
    "!=" T, "==" PAST, ">" T, "<" T, ">=" NEXT, "<=" PAST, "==" PAST ".." PAST, "!=" PAST ".." NEXT, "=='" PAST "','" NEXT "'", "!='" PAST "','" T "'",
    "=='x'", "==5", ">5", "==1..1800000000000000000", "~=2", "!~=x", "==true"
  };

  for (int p = 0; p < 6; p++)
  {
    char text[128];
    for (int ix = 0; ix < (int) (sizeof(yesV) / sizeof(yesV[0])); ix++)
    {
      snprintf(text, sizeof(text), "%s%s", pathV[p], yesV[ix]);
      YES(text);
    }
    for (int ix = 0; ix < (int) (sizeof(noV) / sizeof(noV[0])); ix++)
    {
      snprintf(text, sizeof(text), "%s%s", pathV[p], noV[ix]);
      NO(text);
    }
  }
  NO("!createdAt");

  entityP = bTree("{'id':'urn:E1'}");
  YES("!createdAt", "!modifiedAt");
  NO("createdAt", "createdAt!=5", "createdAt==" T);
}

COR_TEST(qTemporalProperties)                           // a time compares with a time
{
  entityP = bDb("{'id':'urn:E1','type':'T','d':{'type':'TemporalProperty','dateTimeValue':'2026-01-02T00:00:00Z'},'a':{'type':'TemporalProperty','dateValue':'2026-01-02'},"
                "'t':{'type':'TemporalProperty','timeValue':'12:00:00Z'}}");
  YES("d==2026-01-02T00:00:00Z", "d=='2026-01-02T00:00:00Z'", "d==2026-01-02", "a==2026-01-02", "a>2026-01-01", "a==2026-01-02T01:00:00+01:00", "d==2026-01-01..2026-01-03", "d!=5", "d!='x'", "d!='x','y'",
      "d=='2026-01-02','2026-01-05'", "d!=1..5", "d");
  NO("d==2026-01-03", "d>2026-01-02", "d==5", "d>5", "d=='x'", "d~=2", "d!='2026-01-02','2026-01-05'", "d==12:00:00Z", "a==1..5");
  YES("t==12:00:00Z", "t=='12:00:00Z'", "t>11:59:59Z", "t==13:00:00+01:00", "t!=12:00:01Z", "t!=5", "t!=2026-01-02", "t=='11:00:00Z','12:00:00Z'", "t!='11:00:00Z','x'");
  NO("t==11:00:00Z", "t<12:00:00Z", "t==5", "t==2026-01-02", "t=='11:00:00Z','x'", "t!='12:00:00Z','x'", "t>5");
}

COR_TEST(qInstances)                                    // "the target value shall be any Value of such instances"
{
  entityP = bDb("{'id':'urn:E1','type':'T','P':[{'type':'Property','value':1,'Q':{'type':'Property','value':10}},{'type':'Property','value':2,'datasetId':'urn:d:1'}],"
                "'R':[{'type':'Relationship','object':'urn:a:b','datasetId':'urn:d:1'},{'type':'Relationship','object':'urn:a:c','datasetId':'urn:d:2'}]}");
  YES("P==1", "P==2", "P!=3", "P>1", "P", "P.Q==10", "R=='urn:a:c'", "R!='urn:x'");
  NO("P==3", "P!=2", "P!=1", "P>2", "!P", "R!='urn:a:c'", "R>'a'");
}

static bool v2(const char* text)                        // the default instance only
{
  LdQNode* nodeP = ldQParse(text, &corRest.kalloc);
  nodeP->term.defaultInstance = true;
  return ldEntityMatchQ(entityP, nodeP);
}

COR_TEST(qDefaultInstance)
{
  entityP = bDb("{'id':'urn:E1','type':'T','P':[{'type':'Property','value':2,'datasetId':'urn:d:1'},{'type':'Property','value':1}],'R':{'type':'Property','value':1,'datasetId':'urn:d:1'}}");
  COR_CHECK(v2("P==1"));
  COR_CHECK(v2("P==2") == false);
  COR_CHECK(v2("P!=2"));
  COR_CHECK(v2("R") == false);
  COR_CHECK(v2("R==1") == false);
  COR_CHECK(v2("!R"));
  COR_CHECK(v2("!X"));
  COR_CHECK(v2("createdAt"));

  entityP = bTree("{'^P':{'type':'Property','value':1},'^Q':{'type':'Property','value':1,'datasetId':'urn:d:1'},'^R':1,'^S':{'type':'Relationship','object':'urn:a:b'}}");
  COR_CHECK(v2("P==1"));
  COR_CHECK(v2("Q==1") == false);
  COR_CHECK(v2("R==1"));
  COR_CHECK(v2("S"));
}

COR_TEST(qOtherShapes)                                  // the API's normalized format, and the plain members of a registration
{
  bInit();
  entityP = bTree("{'^P':{'type':'Property','value':1,'^Q':{'type':'Property','value':2},'^U':{'type':'Relationship','object':'urn:a:b'},'^V':7,'^E':{},'^W':{'@none':{'type':'Property','value':3,'^Z':{'type':'Property','value':4}}}},'^R':{'type':'Relationship','object':'urn:a:b'},'^S':'x','^N':7,'^A':[1,2],'^E':{},'^X':{'a':7}}");
  YES("P==1", "P.Q==2", "R=='urn:a:b'", "S=='x'", "N>6", "A==2", "!N.Q", "P.V==7", "E", "!P.V.x", "P.U=='urn:a:b'", "P.W==3", "P.W.Z==4", "!P.V.x.y", "!S[*]", "!P.E.x.y");
  NO("P==2", "P.Q==3", "R>'a'", "E==1", "X==7", "P.V.x.y==7", "P.U>'a'", "S~=y", "P.E==1", "X.Q==1");
}



// -----------------------------------------------------------------------------
//
// rel{q}: on the entity the Relationship points to
//
static CorNode* linkedP;

static int fetch(const char* entityId, CorNode** entityPP, void* userData)
{
  *(int*) userData += 1;
  if (strcmp(entityId, "urn:gone") == 0)
    return 1;
  *entityPP = (strcmp(entityId, "urn:L1") == 0) ? linkedP : NULL;
  return 0;
}

static bool linked(const char* text)
{
  int      fetches = 0;
  LdQNode* nodeP   = ldQParse(text, &corRest.kalloc);
  COR_CHECK(nodeP != NULL);
  return ldEntityMatchQEx(entityP, nodeP, fetch, &fetches);
}

COR_TEST(qLinked)
{
  linkedP = bDb("{'id':'urn:L1','type':'T','P':{'type':'Property','value':7}}");
  entityP = bDb("{'id':'urn:E1','type':'T','r':{'type':'Relationship','object':'urn:L1'},'g':{'type':'Relationship','object':'urn:gone'},'n':{'type':'Relationship','object':'urn:none'},"
                "'p':{'type':'Property','value':'urn:L1'}}");
  COR_CHECK(linked("r{P==7}"));
  COR_CHECK(linked("r{P==8}") == false);
  COR_CHECK(linked("g{P==7}") == false);
  COR_CHECK(linked("n{P==7}") == false);
  COR_CHECK(linked("p{P==7}") == false);
  COR_CHECK(linked("x{P==7}") == false);
  NO("r{P==7}");
  entityP = bTree("[]");
  COR_CHECK(linked("r{P==7}") == false);
  entityP = bTree("{'^r':{'@none':7}}");
  COR_CHECK(linked("r{P==7}") == false);
}
