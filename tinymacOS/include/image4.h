/* SPDX-License-Identifier: MIT
 * Offline Apple Image4 content authentication, NOT platform secure boot.
 * Fixed independently provisioned Apple Extra Content Global Root CA - G1.
 * Policy is supplied by the caller, never selected from the manifest itself.
 */
#pragma once
#include "base.h"
#define IMAGE4_MAX_MANIFEST 131072u
#define IMAGE4_POLICY_J180D_22G74 1u
#define IMAGE4_FOURCC(a,b,c,d) ((u32)(a)<<24|(u32)(b)<<16|(u32)(c)<<8|(u32)(d))
#define IMAGE4_CRYPTEX_DMG IMAGE4_FOURCC('c','a','o','s')
#define IMAGE4_CRYPTEX_SEAL IMAGE4_FOURCC('c','a','s','y')
/* Return 0 only after anchor chain, IM4M signature, certificate role and
 * explicit production CHiP/BORD/CEPO/SDOM/version policy pass. Output is
 * cleared on ALL failures. Payload bytes must subsequently match this digest.
 * No trust-on-first-use, caller-supplied root, network fetch or bypass flag. */
/* utc14 is the verification UTC date YYYYMMDDhhmmss, not a trusted timestamp.
 * No revocation/network freshness or device anti-rollback claim is made. */
int image4_manifest_digest(const void*,size_t,u32 object,u32 policy,u64 utc14,u8 digest[48]);
/* Verify SHA-384 of the entire immutable payload, in bounded scratch. */
int image4_verify_payload(const void*,size_t,u32 object,u32 policy,u64 utc14,void*context,u64 bytes,int(*read)(void*,u64,void*,size_t),u8*scratch,size_t capacity);
/* Decode the authenticated casy IM4P version-2 SHA256 root-hash structure.
 * This parser alone confers NO trust: caller must authenticate the complete
 * original packet as casy first. */
int image4_seal_root(const void*,size_t,u8 root[32]);
/* S_DISK operation 17, hdiutil apple4-verify. Separate from legacy checksum
 * ABI. Paths are pinned together before any verification; no published disk. */
typedef struct {char image[256],manifest[256],seal[256],message[256];u32 policy;u32 authenticated;u64 hash_segments,data_bytes;} Image4Request;
