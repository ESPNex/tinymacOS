/* SPDX-License-Identifier: MIT
 * Freestanding integration of the independently pinned libDER Image4 chain
 * and certificate-role verifier. Only the shipped Extra Content anchor and
 * the explicitly named offline j180dap/22G74 policy are enabled.
 * Not Apple secure boot, ECID attestation, revocation or rollback protection.
 */
#include "image4.h"
#include "sha384.h"
#include "../vendor/image4-oc-1.0.8/apple-extra-content-root.inc"
#include "../vendor/image4-oc-1.0.8/libDER/DER_Decode.c"
#include "../vendor/image4-oc-1.0.8/libDER/DER_CertCrl.c"
#include "../vendor/image4-oc-1.0.8/libDER/DER_Keys.c"
#include "../vendor/image4-oc-1.0.8/libDER/oids.c"
#include "../vendor/image4-oc-1.0.8/libDERImg4/Img4oids.c"
#include "../vendor/image4-oc-1.0.8/libDERImg4/DER_Img4Manifest.c"
static const UINTN apple_extra_root_size=sizeof apple_extra_root;
const UINT8 *const DERImg4RootCertificate=apple_extra_root;
const UINTN *const DERImg4RootCertificateSize=&apple_extra_root_size;
bool DERImg4VerifySignature(DERByte*mod,DERSize n,uint32_t exponent,const uint8_t*sig,size_t sn,uint8_t*data,size_t count,const DERItem*oid){
 return exponent==65537&&DEROidCompare(oid,&oidSha384Rsa)&&!rsa_sha384_verify(mod,n,sig,sn,data,count);
}
/* Stricter DER envelope preflight: canonical lengths/tags/primitive values,
 * bounded depth and exact consumption. Applies to certificate-role DER too.
 * The imported parser remains responsible for ASN.1 structure and signatures. */
typedef struct {const u8*start,*value;size_t total,size;u64 tag;u8 lead;} I4Tlv;
static int tlv_i4(const u8*p,size_t n,I4Tlv*out){
 if(n<2)return -1;size_t at=1;u64 tag=p[0]&31;
 if(tag==31){tag=0;unsigned count=0;do{if(at>=n||++count>8||(!tag&&!(p[at]&127)))return -1;tag=(tag<<7)|(p[at]&127);}while(p[at++]&128);if(tag<31)return -1;}
 if(at>=n)return -1;u8 b=p[at++];size_t len=b;
 if(b&128){unsigned k=b&127;if(!k||k>sizeof(size_t)||k>n-at||!p[at])return -1;len=0;while(k--){if(len>SIZE_MAX/256)return -1;len=(len<<8)|p[at++];}if(len<128)return -1;}
 if(len>n-at)return -1;*out=(I4Tlv){p,p+at,at+len,len,tag,p[0]};return 0;
}
static int der_i4(const u8*p,size_t n,unsigned depth,unsigned*nodes){
 if(depth>24||!*nodes)return -1;(*nodes)--;I4Tlv t;if(tlv_i4(p,n,&t)||t.total!=n)return -1;
 if(t.lead&32){
  if(!(t.lead&192)&&t.lead!=0x30&&t.lead!=0x31)return -1;
  size_t at=0;I4Tlv previous={0};
  while(at<t.size){I4Tlv c;if(tlv_i4(t.value+at,t.size-at,&c))return -1;
   if(t.lead==0x31&&previous.start){size_t k=MIN(previous.total,c.total);int order=memcmp(previous.start,c.start,k);if(order>0||(!order&&previous.total>=c.total))return -1;if((c.lead&192)==192&&previous.tag==c.tag)return -1;}
   if(der_i4(c.start,c.total,depth+1,nodes))return -1;previous=c;at+=c.total;
  }
 }else if(!(t.lead&192)){
  if(!t.tag||t.tag==16||t.tag==17)return -1;
  if(t.tag==1&&(t.size!=1||(t.value[0]!=0&&t.value[0]!=255)))return -1;
  if(t.tag==2&&(!t.size||(t.size>1&&((t.value[0]==0&&!(t.value[1]&128))||(t.value[0]==255&&(t.value[1]&128))))))return -1;
  if(t.tag==3&&(!t.size||t.value[0]>7||(t.size==1&&t.value[0])||(t.size>1&&t.value[0]&&(t.value[t.size-1]&((1u<<t.value[0])-1)))))return -1;
  if(t.tag==5&&t.size)return -1;
 }
 return 0;
}
static int strict_i4(const void*p,size_t n){unsigned nodes=16384;return !p||!n||n>IMAGE4_MAX_MANIFEST?-1:der_i4(p,n,0,&nodes);}
static int next_i4(DERSequence*s,DERDecodedInfo*i){return DERDecodeSeqNext(s,i)==DR_Success?0:-1;}
static u64 date_i4(const DERItem*item){
 I4Tlv t;if(tlv_i4(item->data,item->length,&t)||t.total!=item->length||((t.lead!=23||t.size!=13)&&(t.lead!=24||t.size!=15))||t.value[t.size-1]!='Z')return 0;
 u64 v=0;for(size_t j=0;j<t.size-1;j++){if(t.value[j]<'0'||t.value[j]>'9')return 0;v=v*10+t.value[j]-'0';}
 if(t.lead==23)v+=(v<500000000000ull?20000000000000ull:19000000000000ull);
 unsigned year=v/10000000000ull,month=v/100000000%100,day=v/1000000%100,hour=v/10000%100,minute=v/100%100,second=v%100;
 static const u8 days[12]={31,28,31,30,31,30,31,31,30,31,30,31};
 if(month<1||month>12||day<1||day>days[month-1]+(month==2&&year%4==0&&(year%100!=0||year%400==0))||hour>23||minute>59||second>59)return 0;return v;
}
static int validity_i4(const Image4CertificateInfo*c,u64 now){
 DERValidity v;if(DERParseSequenceContent(&c->tbsCert.validity,DERNumValidityItemSpecs,DERValidityItemSpecs,&v,sizeof v))return -1;
 u64 a=date_i4(&v.notBefore),b=date_i4(&v.notAfter);return !a||!b||now<a||now>b?-1:0;
}
/* This policy intentionally accepts a direct leaf only, not an arbitrary CA
 * hierarchy. Verify basic constraints/key usage/unknown critical extensions,
 * duplicate extension IDs and both signatureAlgorithm fields. */
static int leaf_profile_i4(const Image4CertificateInfo*c,u64 now){
 if(validity_i4(c,now)||!DERItemCompare(&c->tbsCert.tbsSigAlg,&c->certCtrl.sigAlg))return -1;
 DERSequence seq;DERTag tag;if(DERDecodeSeqInit(&c->tbsCert.extensions,&tag,&seq)||tag!=ASN1_CONSTR_SEQUENCE)return -1;
 DERDecodedInfo i;unsigned seen=0;DERReturn r;
 static const u8 bc[]={0x55,0x1d,0x13},ku[]={0x55,0x1d,0x0f},aki[]={0x55,0x1d,0x23},ski[]={0x55,0x1d,0x0e};
 static const u8 bcval[]={0x30,0},kuval[]={3,2,7,128};
 while((r=DERDecodeSeqNext(&seq,&i))==DR_Success){
  DERExtension e;if(i.tag!=ASN1_CONSTR_SEQUENCE||DERParseSequenceContent(&i.content,DERNumExtensionItemSpecs,DERExtensionItemSpecs,&e,sizeof e))return -1;
  unsigned bit=0;if(e.extnID.length==3){if(!memcmp(e.extnID.data,bc,3))bit=1;else if(!memcmp(e.extnID.data,ku,3))bit=2;else if(!memcmp(e.extnID.data,aki,3))bit=4;else if(!memcmp(e.extnID.data,ski,3))bit=8;}
  if(DEROidCompare(&e.extnID,&oidAppleImg4ManifestCertSpec))bit=16;
  if(!bit||(seen&bit))return -1;seen|=bit;
  int critical=e.critical.length==1&&e.critical.data[0]==255;
  if((bit==1||bit==2||bit==16)&&!critical)return -1;
  if(bit==1&&(e.extnValue.length!=sizeof bcval||memcmp(e.extnValue.data,bcval,sizeof bcval)))return -1;
  if(bit==2&&(e.extnValue.length!=sizeof kuval||memcmp(e.extnValue.data,kuval,sizeof kuval)))return -1;
  if(strict_i4(e.extnValue.data,e.extnValue.length))return -1;
 }
 return r==DR_EndOfSequence&&seen==31?0:-1;
}
static int properties_i4(const void*manifest,size_t n,DERItem*props,DERImg4Manifest*out){
 DERItem whole={(DERByte*)manifest,n};DERDecodedInfo body;DERImg4Property manb,manp;
 if(DERParseSequence(&whole,DERNumImg4ManifestItemSpecs,DERImg4ManifestItemSpecs,out,sizeof *out)||DERDecodeItem(&out->body,&body)||body.tag!=ASN1_CONSTR_SET)return -1;
 if(DERImg4FindDecodeProperty(&body.content,DER_IMG4_ENCODE_PROPERTY_NAME(DER_IMG4_TAG_MAN_BODY),ASN1_CONSTR_SET,&manb)||DERImg4FindDecodeProperty(&manb.valueItem,DER_IMG4_ENCODE_PROPERTY_NAME(DER_IMG4_TAG_MAN_PROPS),ASN1_CONSTR_SET,&manp))return -1;
 *props=manp.valueItem;return 0;
}
static int integer_i4(const DERItem*p,u32 tag,u32 value){u32 got;return DERImg4DecodePropertyInteger32(p,tag,&got)||got!=value?-1:0;}
/* The imported integer/property helpers take one property item, not a set. */
static int scalar_i4(const DERItem*p,u32 tag,u32 value){DERItem item;if(DERImg4FindPropertyItem(p,DER_IMG4_ENCODE_PROPERTY_NAME(tag),&item))return -1;return integer_i4(&item,tag,value);}
static int bytes_i4(const DERItem*p,u32 tag,DERTag type,const void*expected,size_t size){DERImg4Property prop;if(DERImg4FindDecodeProperty(p,DER_IMG4_ENCODE_PROPERTY_NAME(tag),type,&prop)||prop.valueItem.length!=size||memcmp(prop.valueItem.data,expected,size))return -1;return 0;}
int image4_manifest_digest(const void*manifest,size_t n,u32 object,u32 policy,u64 now,u8 digest[48]){
 if(!digest)return -1;memset(digest,0,48);
 if(policy!=IMAGE4_POLICY_J180D_22G74||(object!=IMAGE4_CRYPTEX_DMG&&object!=IMAGE4_CRYPTEX_SEAL)||now<20200101000000ull||now>20991231235959ull||strict_i4(manifest,n))return -1;
 DERItem props;DERImg4Manifest m;if(properties_i4(manifest,n,&props,&m))return -1;
 /* No certificate supplied by the caller is ever elevated to an anchor. */
 DERItem certs=m.certificates;DERDecodedInfo leaf;if(DERDecodeItem(&certs,&leaf)||leaf.tag!=ASN1_CONSTR_SEQUENCE||leaf.content.data+leaf.content.length!=certs.data+certs.length)return -1;
 Image4CertificateInfo c={.certItem=certs},root={.certItem={(DERByte*)apple_extra_root,sizeof apple_extra_root}};
 if(DERImg4ManifestCollectCertInfo(&c)||DERImg4ManifestCollectCertInfo(&root)||validity_i4(&root,now)||leaf_profile_i4(&c,now))return -1;
 /* Independent caller-selected platform and build policy. Exact version is
  * deliberate; this does not infer a device identity or authorize OS boot. */
 static const char version[]="22.7.74.0.0,0";static const u8 yes=255;
 #define TAG4(a,b,c,d) IMAGE4_FOURCC(a,b,c,d)
 if(scalar_i4(&props,TAG4('B','O','R','D'),8)||scalar_i4(&props,TAG4('C','H','I','P'),0x6022)||scalar_i4(&props,TAG4('C','E','P','O'),1)||scalar_i4(&props,TAG4('S','D','O','M'),1)||scalar_i4(&props,TAG4('a','u','g','s'),1)||scalar_i4(&props,TAG4('c','l','a','s'),0xf1)||scalar_i4(&props,TAG4('f','c','h','p'),0xff10)||scalar_i4(&props,TAG4('s','t','y','p'),1)||scalar_i4(&props,TAG4('t','y','p','e'),1)||bytes_i4(&props,TAG4('C','P','R','O'),ASN1_BOOLEAN,&yes,1)||bytes_i4(&props,TAG4('p','a','v','e'),ASN1_OCTET_STRING,version,sizeof version-1)||bytes_i4(&props,TAG4('v','n','u','m'),ASN1_OCTET_STRING,version,sizeof version-1))return -1;
 DERItem unwanted;if(DERImg4FindPropertyItem(&props,DER_IMG4_ENCODE_PROPERTY_NAME(DER_IMG4_TAG_MAN_ECID),&unwanted)!=DR_EndOfSequence||DERImg4FindPropertyItem(&props,DER_IMG4_ENCODE_PROPERTY_NAME(DER_IMG4_TAG_MAN_IUOB),&unwanted)!=DR_EndOfSequence)return -1;
 DERImg4ManifestInfo info;if(DERImg4ParseManifest(&info,manifest,n,object)||info.imageDigestSize!=48)return -1;
 memcpy(digest,info.imageDigest,48);return 0;
}
int image4_verify_payload(const void*m,size_t n,u32 object,u32 policy,u64 now,void*ctx,u64 bytes,int(*read)(void*,u64,void*,size_t),u8*scratch,size_t capacity){
 u8 expected[48],actual[48];if(!read||!scratch||!capacity||capacity>65536||!bytes||image4_manifest_digest(m,n,object,policy,now,expected))return -1;
 SHA384 hash;sha384_init(&hash);for(u64 at=0;at<bytes;){size_t k=MIN((u64)capacity,bytes-at);if(read(ctx,at,scratch,k))return -1;sha384_update(&hash,scratch,k);at+=k;}sha384_final(&hash,actual);return memcmp(actual,expected,48)?-1:0;
}
int image4_seal_root(const void*packet,size_t n,u8 root[32]){
 if(!root)return -1;memset(root,0,32);if(strict_i4(packet,n))return -1;
 DERItem item={(DERByte*)packet,n};DERSequence seq;DERTag tag;DERDecodedInfo i;
 if(DERDecodeSeqInit(&item,&tag,&seq)||tag!=ASN1_CONSTR_SEQUENCE||next_i4(&seq,&i)||i.tag!=ASN1_IA5_STRING||i.content.length!=4||memcmp(i.content.data,"IM4P",4)||next_i4(&seq,&i)||i.tag!=ASN1_IA5_STRING||i.content.length!=4||memcmp(i.content.data,"casy",4)||next_i4(&seq,&i)||i.tag!=ASN1_IA5_STRING||i.content.length!=1||i.content.data[0]!='0'||next_i4(&seq,&i)||i.tag!=ASN1_OCTET_STRING||i.content.length!=208)return -1;
 const u8*p=i.content.data;static const u8 header[]={2,0,0,0,0,0,0,0,1,0,0,0,32,0,0,0};
 if(memcmp(p,header,sizeof header))return -1;for(unsigned j=48;j<208;j++)if(p[j])return -1;
 u8 value[32];memcpy(value,p+16,32);if(DERDecodeSeqNext(&seq,&i)!=DR_EndOfSequence)return -1;memcpy(root,value,32);return 0;
}
