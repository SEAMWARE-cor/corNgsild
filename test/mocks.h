#ifndef CORNGSILD_TEST_MOCKS_H_
#define CORNGSILD_TEST_MOCKS_H_

//
// FILE            mocks.h
//
// AUTHOR          Ken Zangelin
//
// Copyright 2026 Seamware
// SPDX-License-Identifier: Apache-2.0
//
// The functions that a test can replace - see COR_MOCK in corBase/corUnitTest.h. One line each: the makefile reads them.
//
#include <pthread.h>                    // pthread_t
#include <stddef.h>                     // size_t

#include "corBase/corUnitTest.h"        // COR_MOCK
#include "corRest/corRestClient.h"      // CorRestClientMulti
#include "corRest/corRestClientAsync.h" // CorRestAsyncDone
#include "corRest/corRestInit.h"        // corRestProcessInProcess

#include "corNgsild/ldPeriodicLoop.h"   // LdPeriodicTickFn

COR_MOCK(void*, malloc, (size_t size), (size))
COR_MOCK(void*, calloc, (size_t n, size_t size), (n, size))
COR_MOCK(void*, realloc, (void* p, size_t size), (p, size))
COR_MOCK(int, pthread_create, (pthread_t* tidP, const pthread_attr_t* attrP, void* (*func)(void*), void* arg), (tidP, attrP, func, arg))
COR_MOCK(CorRestClientMulti*, corRestClientMultiCreate, (int capacity), (capacity))
COR_MOCK(int, corRestClientMultiAdd, (CorRestClientMulti* multiP, CorRestVerb verb, const char* url, CorRestKeyValue* hV, int hN, const char* body, int bodyLen, CorAlloc* kaP, void* userP), (multiP, verb, url, hV, hN, body, bodyLen, kaP, userP))
COR_MOCK(int, corRestProcessInProcess, (CorRestVerb verb, const char* path, CorRestKeyValue* hV, int hN, const char* body, int bodyLen, CorAlloc* kaP, char** bP, int* bLenP, CorRestKeyValue** rhP, int* rhN), (verb, path, hV, hN, body, bodyLen, kaP, bP, bLenP, rhP, rhN))
COR_MOCK(int, corRestClientAsyncSend, (CorRestClientRequest* reqP, void* key, CorRestAsyncDone doneF, void* ctx), (reqP, key, doneF, ctx))
COR_MOCK(void, ldPeriodicLoopRegister, (LdPeriodicTickFn fn, void* ctx), (fn, ctx))

#endif  // CORNGSILD_TEST_MOCKS_H_
