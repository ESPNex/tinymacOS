/* SPDX-License-Identifier: MIT — FIPS 180-4 SHA-384, streaming, no allocation. */
#pragma once
#include "base.h"
typedef struct {u64 h[8],bytes_lo,bytes_hi;u8 tail[128];unsigned used;} SHA384;
void sha384_init(SHA384*);
void sha384_update(SHA384*,const void*,size_t);
void sha384_final(SHA384*,u8[48]);
void sha384_bytes(const void*,size_t,u8[48]);
/* Public-key verification ONLY, RSA-2048/4096, e=65537, strict EMSA-PKCS1-v1_5.
 * No signing, encryption, secret-key operations or constant-time claim. */
int rsa_sha384_verify(const u8*,size_t,const u8*,size_t,const void*,size_t);
