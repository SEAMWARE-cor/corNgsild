//
// FILE            ldHeaderIsTransport.c
//
// AUTHOR          Ken Zangelin
//
// Copyright 2026 Seamware
// SPDX-License-Identifier: Apache-2.0
//
#include <stdbool.h>                                     // bool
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
