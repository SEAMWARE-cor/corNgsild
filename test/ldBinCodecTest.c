//
// FILE            ldBinCodecTest.c
//
// AUTHOR          Ken Zangelin
//
// Copyright 2026 Seamware
// SPDX-License-Identifier: Apache-2.0
// An entity over the binary tree format (corTree's corTreeBin) with the NGSI-LD codec
#include "testNgsild.B.h"               // bInit, bTree, bText, bDb

#include "corTree/corTreeBin.h"         // corTreeBinEncode, corTreeBinDecode
#include "corNgsild/ldBinCodec.h"       // ldBinCodec, ldBinNamespaceV
#include "corNgsild/ldTermId.h"         // ldTermId, LD_TERM_NOT_CORE
#include "corNgsild/ldTypes.h"          // LdAttrProperty, ...



static int encodedLen;                                  // of the last tree

static CorNode* there(CorNode* treeP)                   // encoded and decoded
{
  static CorBinTables sender;
  static CorBinTables receiver;
  static bool         done = false;
  CorBinBuffer        buffer = { NULL, 0, 0 };
  const char*         error  = NULL;

  if (done == false)
  {
    COR_CHECK(corTreeBinTablesInit(&sender, 256, 4096));
    COR_CHECK(corTreeBinTablesInit(&receiver, 256, 4096));
    COR_CHECK(corTreeBinTablesPreload(&sender, ldBinNamespaceV, ldBinNamespaces));
    COR_CHECK(corTreeBinTablesPreload(&receiver, ldBinNamespaceV, ldBinNamespaces));
    done = true;
  }

  COR_CHECK(corTreeBinEncode(treeP, &ldBinCodec, &sender, &buffer));
  char* copyP = (char*) malloc(buffer.len);             // exactly as long as it is
  memcpy(copyP, buffer.buf, buffer.len);
  CorNode* backP = corTreeBinDecode(copyP, buffer.len, &ldBinCodec, &receiver, &corRest.kalloc, &error);
  COR_CHECK_STR(error, NULL);
  encodedLen = buffer.len;
  free(buffer.buf);
  if (backP != NULL)
    backP = corTreeClone(&corRest.kalloc, backP);
  free(copyP);
  return backP;
}

static const char* attrTypeV[] =
{
  "Property", "Relationship", "GeoProperty", "LanguageProperty", "VocabProperty", "ListProperty", "ListRelationship", "JsonProperty", "TemporalProperty"
};

COR_TEST(everyAttributeType)
{
  bInit();
  for (int i = 0; i < 9; i++)
  {
    char text[256];
    snprintf(text, sizeof(text), "{'id':'urn:ngsi-ld:B:1','type':'^T','^P':{'type':'%s','value':1}}", attrTypeV[i]);
    CorNode* backP = there(bTree(text));
    COR_CHECK_STR(bText(backP), text);
    CorNode* attrP = corTreeLookup(backP, B_PREFIX "P");
    COR_CHECK_INT(ldTermId(attrP->value.head), CorTermType);
  }
}

COR_TEST(typeInTheNode)                                 // as a store keeps it: CorNode.kind, and no "type" member
{
  bInit();
  for (int kind = LdAttrProperty; kind <= LdAttrTemporalProperty; kind++)
  {
    char     text[256];
    CorNode* treeP = bTree("{'^P':{'value':1}}");
    treeP->value.head->kind = kind;
    snprintf(text, sizeof(text), "{'^P':{'type':'%s','value':1}}", attrTypeV[kind - LdAttrProperty]);
    COR_CHECK_STR(bText(there(treeP)), text);
  }
}

COR_TEST(notAttributeTypes)                             // objects that travel member by member
{
  const char* textV[] =
  {
    "{}", "[]", "{'^P':{}}", "{'^P':{'type':7}}", "{'^P':{'type':'Number','value':1}}", "{'^P':{'type':'','value':1}}", "{'^P':{'type':'Propertys','value':1}}",
    "{'^P':{'t':'Property'}}", "{'^P':{'ty':'Property'}}", "{'^P':{'typ':'Property'}}", "{'^P':{'types':'Property'}}", "{'^P':{'Type':'Property'}}",
    "{'^P':{'value':1,'type':'Property'}}", "['type',{'type':'Property'}]", "{'^P':[{'type':'Property','value':[null,true,1.5,-7,'value','x y','urn:ngsi-ld:x']}]}",
    "{'ngsildproofOfALongNameThatIsNoTerm':1,'':2,'vocab':{'vocab':'vocab'}}"
  };
  for (int i = 0; i < (int) (sizeof(textV) / sizeof(textV[0])); i++)
    COR_CHECK_STR(bText(there(bTree(textV[i]))), textV[i]);
}

COR_TEST(everyTerm)                                     // as a name and as a value, found with and without an id in the node
{
  bInit();
  there(bTree("{}"));                                   // the first tree of a connection carries more
  for (int id = 1; id < CorTermLast; id++)
  {
    char text[256];
    snprintf(text, sizeof(text), "{'%s':'%s'}", ldCoreTermNameV[id], ldCoreTermNameV[id]);
    CorNode* treeP = bTree(text);
    CorNode* termP = treeP->value.head;

    termP->termId = 0;
    COR_CHECK_STR(bText(there(treeP)), text);
    int asTerm = encodedLen;

    COR_CHECK_INT(ldTermId(termP), id);
    COR_CHECK_STR(bText(there(treeP)), text);
    COR_CHECK_INT(encodedLen, asTerm);

    snprintf(text, sizeof(text), "{'%s_':'%s_'}", ldCoreTermNameV[id], ldCoreTermNameV[id]);
    COR_CHECK_STR(bText(there(bTree(text))), text);
  }
}

COR_TEST(idThatIsNotOfTheName)                          // the name is what counts
{
  CorNode* treeP = bTree("{'https://uri.etsi.org/ngsi-ld/unitCode':1,'^P':2}");
  treeP->value.head->termId       = CorTermUnitCode;
  treeP->value.head->next->termId = LD_TERM_NOT_CORE;
  COR_CHECK_STR(bText(there(treeP)), "{'https://uri.etsi.org/ngsi-ld/unitCode':1,'^P':2}");
  treeP->value.head->next->termId = CorTermLast;
  COR_CHECK_STR(bText(there(treeP)), "{'https://uri.etsi.org/ngsi-ld/unitCode':1,'^P':2}");
}

#if defined(__linux__)    // mocks
COR_TEST(codecItself)                                   // ids and kinds no encoder of ours writes
{
  CorNode* objectP = bTree("{'value':1}");
  COR_CHECK_STR(ldBinCodec.termName(CorTermValue), "value");
  COR_CHECK_STR(ldBinCodec.termName(0),            NULL);
  COR_CHECK_STR(ldBinCodec.termName(CorTermLast),  NULL);
  ldBinCodec.objectKindExpand(objectP, 0, &corRest.kalloc);
  ldBinCodec.objectKindExpand(objectP, LdAttrTemporalProperty + 1, &corRest.kalloc);
  ldBinCodec.objectKindExpand(objectP, LdAttrProperty, bOomMock(0));
  COR_CHECK(bOomDoneMock());
  COR_CHECK_STR(bText(objectP), "{'value':1}");
}
#endif  // mocks


COR_TEST(anEntityInTheDatabasesForm)
{
  CorNode* dbP = bDb("{'id':'urn:ngsi-ld:B:1','type':'T','scope':['/a','/b'],'P':[{'type':'Property','value':{'a':[1,2.5,null]},'unitCode':'MTR'},"
                     "{'type':'Property','value':'x','datasetId':'urn:d:1','Q':{'type':'Relationship','object':'urn:ngsi-ld:B:2'}}],"
                     "'location':{'type':'GeoProperty','value':{'type':'Point','coordinates':[1,2,3]}}}");
  COR_CHECK_STR(bText(there(dbP)), bText(dbP));
}
