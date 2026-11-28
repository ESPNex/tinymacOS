/* SPDX-License-Identifier: MIT */
#pragma once
/* Parse the signed-int block-device ABI, not a provisional eight-disk UI
 * limit. Device existence/permissions are always checked by the kernel. */
static inline int disk_identifier_parse(const char*s){
 if(!s)return -1;
 if(s[0]=='/'&&s[1]=='d'&&s[2]=='e'&&s[3]=='v'&&s[4]=='/')s+=5;
 if(s[0]!='d'||s[1]!='i'||s[2]!='s'||s[3]!='k')return -1;s+=4;
 if(!*s)return -1;unsigned value=0;
 for(;*s;s++){
  if(*s<'0'||*s>'9')return -1;unsigned digit=*s-'0';
  if(value>(2147483647u-digit)/10)return -1;value=value*10+digit;
 }return value;
}
