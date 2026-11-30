#!/usr/bin/env python3
"""Independent hashlib/OpenSSL mathematical reference, no project encoder.
Run on each compiled production crypto shared object. No benchmark claim.
"""
from pathlib import Path
import ctypes as C, hashlib, random, sys, json
from cryptography import x509
from cryptography.hazmat.primitives import hashes
from cryptography.hazmat.primitives.asymmetric import rsa,padding
lib=C.CDLL(str(Path(sys.argv[1]).resolve()))
lib.sha384_bytes.argtypes=[C.c_void_p,C.c_size_t,C.c_void_p]
lib.sha384_init.argtypes=[C.c_void_p]
lib.sha384_update.argtypes=[C.c_void_p,C.c_void_p,C.c_size_t]
lib.sha384_final.argtypes=[C.c_void_p,C.c_void_p]
lib.rsa_public_65537.argtypes=[C.c_void_p,C.c_size_t,C.c_void_p,C.c_void_p]
lib.rsa_sha384_verify.argtypes=[C.c_void_p,C.c_size_t,C.c_void_p,C.c_size_t,C.c_void_p,C.c_size_t]
lib.image4_manifest_digest.argtypes=[C.c_void_p,C.c_size_t,C.c_uint32,C.c_uint32,C.c_uint64,C.c_void_p]
rng=random.Random(0x1A4D22);rows=[]
for n in list(range(260))+[511,512,513,1023,1024,1025,65535,65536,65537,1_000_000]:
    data=rng.randbytes(n);expected=hashlib.sha384(data).digest();out=C.create_string_buffer(48)
    lib.sha384_bytes(data,n,out);assert out.raw==expected,n
    context=C.create_string_buffer(256);lib.sha384_init(context);at=0
    while at<n:
        k=min(n-at,rng.randint(1,233));lib.sha384_update(context,data[at:at+k],k);at+=k
    lib.sha384_final(context,out);assert out.raw==expected,n
rows.append({'test':'hashlib SHA384 one-shot + randomized streaming, boundaries and million-byte vector','cases':270})
for bits in [2048,4096]:
    key=rsa.generate_private_key(public_exponent=65537,key_size=bits);private=key.private_numbers();number=private.public_numbers.n;size=bits//8;mod=number.to_bytes(size,'big');out=C.create_string_buffer(size)
    for value in [0,1,2,number-2,number-1]+[rng.randrange(number) for _ in range(200)]:
        assert lib.rsa_public_65537(mod,size,value.to_bytes(size,'big'),out)==0
        assert int.from_bytes(out.raw,'big')==pow(value,65537,number)
    for value in [number,number+1,(1<<bits)-1]:
        assert lib.rsa_public_65537(mod,size,value.to_bytes(size,'big'),out)!=0
    assert lib.rsa_public_65537(mod[:-1]+bytes([mod[-1]&254]),size,bytes(size),out)!=0
    for data in [b'',b'abc',rng.randbytes(8193)]:
        sig=key.sign(data,padding.PKCS1v15(),hashes.SHA384())
        assert lib.rsa_sha384_verify(mod,size,sig,len(sig),data,len(data))==0
        assert lib.rsa_sha384_verify(mod,size,sig,len(sig),data+b'!',len(data)+1)!=0
        assert lib.rsa_sha384_verify(mod,size,sig[:-1],len(sig)-1,data,len(data))!=0
    data=b'strict PKCS1 v1.5 encoding';sig=key.sign(data,padding.PKCS1v15(),hashes.SHA384());em=bytearray(pow(int.from_bytes(sig,'big'),65537,number).to_bytes(size,'big'))
    sep=size-48-19-1
    for offset,value in [(0,1),(1,2),(2,0),(sep-1,254),(sep,255),(sep+1,49),(size-1,em[-1]^1)]:
        bad=em.copy();bad[offset]=value;forged=pow(int.from_bytes(bad,'big'),private.d,number).to_bytes(size,'big')
        assert lib.rsa_sha384_verify(mod,size,forged,size,data,len(data))!=0
    rows.append({'test':'OpenSSL RSA-'+str(bits)+' e65537 modular arithmetic/signatures and strict PKCS1 padding negatives','differential_exponentiations':205})
if len(sys.argv)>2:
    corpus=Path(sys.argv[2]);m=(corpus/'ticket.im4m').read_bytes();seal=(corpus/'096-63034-082.dmg.root_hash').read_bytes();image=(corpus/'096-63034-082.dmg').read_bytes()
    # Independently parse top-level DER without the project's DER reader.
    def tlv(b,at=0):
        start=at;tag=b[at];at+=1
        if tag&31==31:
            while b[at]&128:at+=1
            at+=1
        n=b[at];at+=1
        if n&128:k=n&127;n=int.from_bytes(b[at:at+k],'big');at+=k
        return start,at,at+n
    top=tlv(m);at=top[1];items=[]
    while at<top[2]:t=tlv(m,at);items.append(t);at=t[2]
    body=m[items[2][0]:items[2][2]];sig=m[items[3][1]:items[3][2]];certseq=items[4];leaf=x509.load_der_x509_certificate(m[certseq[1]:certseq[2]])
    root=x509.load_der_x509_certificate((corpus/'apple-extra-content-root.der').read_bytes())
    assert hashlib.sha256(root.public_bytes(__import__('cryptography.hazmat.primitives.serialization',fromlist=['Encoding']).Encoding.DER)).hexdigest()=='90816069386977fdd0877f76492fedc1a9437862cea0a37c9cd94071716c73b7'
    root.public_key().verify(root.signature,root.tbs_certificate_bytes,padding.PKCS1v15(),root.signature_hash_algorithm)
    root.public_key().verify(leaf.signature,leaf.tbs_certificate_bytes,padding.PKCS1v15(),leaf.signature_hash_algorithm)
    leaf.public_key().verify(sig,body,padding.PKCS1v15(),hashes.SHA384())
    for tag,data in [(b'caos',image),(b'casy',seal)]:
        digest=C.create_string_buffer(48)
        assert lib.image4_manifest_digest(m,len(m),int.from_bytes(tag,'big'),1,20261118103000,digest)==0
        assert digest.raw==hashlib.sha384(data).digest()
    rows.append({'test':'independent OpenSSL genuine Apple root selfsignature, leaf chain, IM4M signature and caos/casy payload SHA384','root_sha256':'90816069386977fdd0877f76492fedc1a9437862cea0a37c9cd94071716c73b7','manifest_sha256':hashlib.sha256(m).hexdigest()})
print(json.dumps({'passed':True,'scope':__doc__,'tests':rows},indent=2))
