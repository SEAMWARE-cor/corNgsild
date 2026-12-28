//
// FILE            ldHeaderIsTransport.c
//
// AUTHOR          Ken Zangelin
//
// Copyright 2026 Seamware
// SPDX-License-Identifier: Apache-2.0
//
#include <stdbool.h>                                     // bool
#include <string.h>                                      // strspn
#include <strings.h>                                     // strcasecmp

#include "corNgsild/ldHeaderIsTransport.h"               // Own interface



// -----------------------------------------------------------------------------
//
// ldHeaderIsTransport - see ldHeaderIsTransport.h
//
bool ldHeaderIsTransport(const char* key)
{
  static const char* transportV[] =
  {
    "Content-Length", "Host",
    "Connection", "Keep-Alive", "Proxy-Connection", "Transfer-Encoding", "TE", "Trailer", "Upgrade"
  };

  for (unsigned int ix = 0; ix < sizeof(transportV) / sizeof(transportV[0]); ix++)
  {
    if (strcasecmp(key, transportV[ix]) == 0)
      return true;
  }

  return false;
}



// -----------------------------------------------------------------------------
//
// ldHeaderValid - see ldHeaderIsTransport.h
//
bool ldHeaderValid(const char* key, const char* value)
{
  size_t tokenLen = strspn(key, "ABCDEFGHIJKLMNOPQRSTUVWXYZabcdefghijklmnopqrstuvwxyz0123456789!#$%&'*+-.^_`|~");

  if ((tokenLen == 0) || (key[tokenLen] != 0))
    return false;

  for (const unsigned char* p = (const unsigned char*) value; *p != 0; p++)
  {
    if (((*p < ' ') && (*p != '\t')) || (*p == 0x7f))
      return false;
  }

  return true;
}
