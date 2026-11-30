/* White-box isolation of certificate role and profile checks. Signature
 * negatives are tested separately with the actual fixed-anchor public API. */
#include <assert.h>
#include <stdio.h>
#include <stdlib.h>
#include <string.h>
#include "../crypto/image4.c"
static u8*load_role(const char*path,size_t*n){FILE*f=fopen(path,"rb");assert(f&&!fseek(f,0,SEEK_END));*n=ftell(f);rewind(f);u8*p=malloc(*n);assert(p&&fread(p,1,*n,f)==*n&&!fclose(f));return p;}
int main(int argc,char**argv){
 assert(argc==2);size_t n;u8*m=load_role(argv[1],&n);DERItem props;DERImg4Manifest manifest;assert(!properties_i4(m,n,&props,&manifest));
 Image4CertificateInfo c={.certItem=manifest.certificates};assert(!DERImg4ManifestCollectCertInfo(&c));assert(!leaf_profile_i4(&c,20261118103000ull));
 assert(leaf_profile_i4(&c,20200101000000ull)<0);assert(leaf_profile_i4(&c,20421114000000ull)<0);
 DERDecodedInfo body;DERImg4Property manb,obj;assert(!DERDecodeItem(&manifest.body,&body));assert(!DERImg4FindDecodeProperty(&body.content,DER_IMG4_ENCODE_PROPERTY_NAME(DER_IMG4_TAG_MAN_BODY),ASN1_CONSTR_SET,&manb));assert(!DERImg4FindDecodeProperty(&manb.valueItem,DER_IMG4_ENCODE_PROPERTY_NAME(IMAGE4_CRYPTEX_SEAL),ASN1_CONSTR_SET,&obj));
 assert(!DERImg4ValidateCertificateRole(&props,&obj.valueItem,&c.manCertRoleItem));
 /* Certificate role requires CEPO==1 and SDOM==1 independently of policy
  * and signature. Mutating an unconstrained BORD value remains role-valid,
  * but the public explicit-platform policy refuses the modified ticket. */
 DERImg4Property p;assert(!DERImg4FindDecodeProperty(&props,DER_IMG4_ENCODE_PROPERTY_NAME(DER_IMG4_TAG_MAN_CEPO),ASN1_INTEGER,&p));assert(p.valueItem.length==1);u8 saved=*p.valueItem.data;*p.valueItem.data=2;assert(DERImg4ValidateCertificateRole(&props,&obj.valueItem,&c.manCertRoleItem)!=0);*p.valueItem.data=saved;
 assert(!DERImg4FindDecodeProperty(&props,DER_IMG4_ENCODE_PROPERTY_NAME(DER_IMG4_TAG_MAN_SDOM),ASN1_INTEGER,&p));saved=*p.valueItem.data;*p.valueItem.data=2;assert(DERImg4ValidateCertificateRole(&props,&obj.valueItem,&c.manCertRoleItem)!=0);*p.valueItem.data=saved;
 assert(!DERImg4FindDecodeProperty(&props,DER_IMG4_ENCODE_PROPERTY_NAME(DER_IMG4_TAG_MAN_BORD),ASN1_INTEGER,&p));saved=*p.valueItem.data;*p.valueItem.data=9;assert(!DERImg4ValidateCertificateRole(&props,&obj.valueItem,&c.manCertRoleItem));u8 digest[48];assert(image4_manifest_digest(m,n,IMAGE4_CRYPTEX_SEAL,1,20261118103000ull,digest)<0);*p.valueItem.data=saved;
 /* Change DGST tag to an absent/unknown property, removing the object key
  * which the certificate role requires (regardless of digest value). */
 DERItem item;assert(!DERImg4FindPropertyItem(&obj.valueItem,DER_IMG4_ENCODE_PROPERTY_NAME(DER_IMG4_TAG_OBJ_DGST),&item));assert(item.data[0]==0x30);DERImg4Property dg;assert(!DERImg4DecodeProperty(&item,DER_IMG4_ENCODE_PROPERTY_NAME(DER_IMG4_TAG_OBJ_DGST),&dg));saved=obj.valueItem.data[5];obj.valueItem.data[5]^=1;assert(DERImg4ValidateCertificateRole(&props,&obj.valueItem,&c.manCertRoleItem)!=0);obj.valueItem.data[5]=saved;
 /* Unknown/duplicate critical leaf extensions cannot be ignored. */
 DERSequence seq;DERTag tag;DERDecodedInfo ext;assert(!DERDecodeSeqInit(&c.tbsCert.extensions,&tag,&seq));assert(!DERDecodeSeqNext(&seq,&ext));DERExtension e;assert(!DERParseSequenceContent(&ext.content,DERNumExtensionItemSpecs,DERExtensionItemSpecs,&e,sizeof e));saved=e.extnID.data[e.extnID.length-1];e.extnID.data[e.extnID.length-1]=0x7f;assert(leaf_profile_i4(&c,20261118103000ull)<0);e.extnID.data[e.extnID.length-1]=saved;
 assert(!leaf_profile_i4(&c,20261118103000ull));free(m);puts("PASS isolated Image4 certificate-role exact/required values, independent explicit board policy, validity and unknown critical certificate extension rejection");
}
