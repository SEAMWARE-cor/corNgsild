#ifndef CORNGSILD_LD_HEADER_IS_TRANSPORT_H_
#define CORNGSILD_LD_HEADER_IS_TRANSPORT_H_

//
// FILE            ldHeaderIsTransport.h
//
// AUTHOR          Ken Zangelin
//
// Copyright 2026 Seamware
// SPDX-License-Identifier: Apache-2.0
//
#include <stdbool.h>                                     // bool



// -----------------------------------------------------------------------------
//
// ldHeaderIsTransport - is the header HTTP's own: one the client sets from the request itself (Content-Length,
// Host), or one of the connection's (RFC 9110 § 7.6.1, RFC 9112 § 9.6: Connection, Keep-Alive, Proxy-Connection,
// Transfer-Encoding, TE, Trailer, Upgrade)? A registration's contextSourceInfo and a subscription's receiverInfo
// cannot set them (TS 104 175 § 9.5.1, TS 104 176 § 6.5.4: "shall be ignored"). Case-insensitive.
//
extern bool ldHeaderIsTransport(const char* key);



// -----------------------------------------------------------------------------
//
// ldHeaderValid - can it be sent as an HTTP header? The name is a token (RFC 9110 § 5.6.2), and the value has no control
// characters but tabs (§ 5.5)
//
extern bool ldHeaderValid(const char* key, const char* value);

#endif  // CORNGSILD_LD_HEADER_IS_TRANSPORT_H_
