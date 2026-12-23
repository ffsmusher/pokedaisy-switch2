/* 7z decoding through the LZMA SDK. Never use archive paths as destinations. */
#include "7z.h"
#include "7zCrc.h"
#include "Lzma2Dec.h"
#include <pthread.h>
static pthread_once_t sevenOnce = PTHREAD_ONCE_INIT;
static void init7(void) { CrcGenerateTable(); }
typedef struct { ISeekInStream vt; FILE *fp; } SevenInput;
static SRes read7(ISeekInStreamPtr p, void *buf, size_t *n) {
  FILE *fp=((const SevenInput*)p)->fp;
  *n=fread(buf,1,*n,fp);
  return ferror(fp)?SZ_ERROR_READ:SZ_OK;
}
static SRes seek7(ISeekInStreamPtr p, Int64 *pos, ESzSeek origin) {
  FILE *fp=((const SevenInput*)p)->fp;
  if (*pos>LONG_MAX || *pos<LONG_MIN || fseek(fp,(long)*pos,origin)) return SZ_ERROR_READ;
  *pos=ftell(fp);
  return *pos<0?SZ_ERROR_READ:SZ_OK;
}
static void *alloc7(ISzAllocPtr a,size_t n) { (void)a; return n && n<=MAX_ROM?malloc(n):NULL; }
static void free7(ISzAllocPtr a,void *p) { (void)a; free(p); }
static const ISzAlloc mem7={alloc7,free7};
static bool name7(CSzArEx *db,UInt32 i,char *out,size_t cap) {
  UInt16 name[1024];
  size_t n=SzArEx_GetFileNameUtf16(db,i,NULL),j=0;
  if(n<2 || n>1024) return false;
  SzArEx_GetFileNameUtf16(db,i,name);
  for(size_t k=0;k<n-1;k++) {
    unsigned c=name[k];
    if(!c || c<32 || j+4>=cap) return false;
    if(c>=0xd800 && c<0xdc00) {
      if(++k>=n-1 || name[k]<0xdc00 || name[k]>=0xe000) return false;
      c=0x10000+((c-0xd800)<<10)+(name[k]-0xdc00);
    } else if(c>=0xdc00 && c<0xe000) return false;
    if(c<128) out[j++]=(char)c;
    else {
      if(c>=65536) {out[j++]=0xf0|(c>>18); out[j++]=0x80|((c>>12)&63);}
      else if(c>=2048) out[j++]=0xe0|(c>>12);
      else out[j++]=0xc0|(c>>6);
      if(c>=2048) out[j++]=0x80|((c>>6)&63);
      out[j++]=0x80|(c&63);
    }
  }
  out[j]=0;
  return true;
}
/* Decode a bounded prefix for library metadata, never the whole solid block. */
static size_t prefix7(FILE *fp, CSzArEx *db,UInt32 i,void *out,size_t len) {
  UInt32 b=db->FileToFolder[i];
  CSzAr *a=&db->db;
  UInt64 skip=db->UnpackPositions[i]-db->UnpackPositions[db->FolderToFile[b]];
  if(skip>1048576 || len>65536) return 0;
  if(len>SzArEx_GetFileSize(db,i)) len=SzArEx_GetFileSize(db,i);
  const Byte *base=a->CodersData+a->FoCodersOffsets[b];
  CSzData sd;
  sd.Data=base; sd.Size=a->FoCodersOffsets[b+1]-a->FoCodersOffsets[b];
  CSzFolder folder;
  if(SzGetNextFolderItem(&folder,&sd)!=SZ_OK || folder.NumCoders!=1 || folder.NumPackStreams!=1) return 0;
  UInt32 stream=a->FoStartPackStreamIndex[b];
  if(stream>=a->NumPackStreams) return 0;
  UInt64 pos=db->dataPos+a->PackPositions[stream], bytes=a->PackPositions[stream+1]-a->PackPositions[stream];
  if(pos<db->dataPos || pos>LONG_MAX || fseek(fp,(long)pos,SEEK_SET)) return 0;
  CSzCoderInfo *c=folder.Coders;
  if(!c->MethodID) return bytes>=skip+len && !fseek(fp,(long)skip,SEEK_CUR)?fread(out,1,len,fp):0;
  SizeT want=skip+len, inSize=bytes>2*want+4096?2*want+4096:bytes;
  Byte *buf=malloc(inSize+want);
  if(!buf) return 0;
  size_t result=0;
  if(fread(buf,1,inSize,fp)==inSize) {
    Byte *dst=buf+inSize;
    ELzmaStatus status;
    SRes rc=SZ_ERROR_UNSUPPORTED;
    if(c->MethodID==0x21 && c->PropsSize==1)
      rc=Lzma2Decode(dst,&want,buf,&inSize,base[c->PropsOffset],LZMA_FINISH_ANY,&status,&mem7);
    else if(c->MethodID==0x30101 && c->PropsSize==5)
      rc=LzmaDecode(dst,&want,buf,&inSize,base+c->PropsOffset,5,LZMA_FINISH_ANY,&status,&mem7);
    if(rc==SZ_OK && want==skip+len) {memcpy(out,dst+skip,len);result=len;}
  }
  free(buf);
  return result;
}
typedef struct {
  bool (*take)(void*,const void*,size_t);
  void *user;
  size_t offset,total,sent;
} EarlyWrite;
static _Thread_local EarlyWrite *active7;
int pd_decoded7(const unsigned char *data,size_t n) {
  EarlyWrite *s=active7;
  if(!s || n<=s->offset) return 1;
  n-=s->offset;
  if(n>s->total)n=s->total;
  while(n>=s->sent+1048576) {
    if(!s->take(s->user,data+s->offset+s->sent,1048576))return 0;
    s->sent+=1048576;
#ifdef PD_SWITCH
    extern void pd_zip_progress(uint32_t,uint32_t);
    pd_zip_progress(s->sent,s->total);
#endif
  }
  return 1;
}
static bool single_stream7(CSzArEx *db,UInt32 i,EarlyWrite *state) {
  UInt32 b=db->FileToFolder[i];
  CSzAr *a=&db->db;
  if(b>=a->NumFolders || a->FoCodersOffsets[b+1]<a->FoCodersOffsets[b])return false;
  CSzData sd;
  sd.Data=a->CodersData+a->FoCodersOffsets[b];
  sd.Size=a->FoCodersOffsets[b+1]-a->FoCodersOffsets[b];
  CSzFolder folder;
  if(SzGetNextFolderItem(&folder,&sd)!=SZ_OK || folder.NumCoders!=1 || folder.NumPackStreams!=1)return false;
  UInt32 method=folder.Coders[0].MethodID;
  if(method!=0x21 && method!=0x30101)return false;
  UInt64 start=db->UnpackPositions[i]-db->UnpackPositions[db->FolderToFile[b]];
  if(start>MAX_ROM || start+state->total>SzAr_GetFolderUnpackSize(a,b))return false;
  state->offset=start;
  return true;
}


static bool seven(FILE *fp,struct entry *e,bool (*take)(void*,const void*,size_t),void *user,size_t chunk,void *head,size_t *len) {
  pthread_once(&sevenOnce,init7);
  SevenInput in={{read7,seek7},fp};
  CLookToRead2 look={0};
  LookToRead2_CreateVTable(&look,0);
  look.realStream=&in.vt;
  look.bufSize=chunk?262144:16384;
  look.buf=malloc(look.bufSize);
  if(!look.buf) return false;
  CSzArEx db;
  SzArEx_Init(&db);
  bool ok=!fseek(fp,0,SEEK_SET) && SzArEx_Open(&db,&look.vt,&mem7,&mem7)==SZ_OK;
  if(ok && !take) {
    int best=0;
    for(UInt32 i=0;i<db.NumFiles;i++){
      UInt64 size=SzArEx_GetFileSize(&db,i);
      UInt32 b=db.FileToFolder[i];
      if(SzArEx_IsDir(&db,i) || size<MIN_ROM || size>MAX_ROM || b>=db.db.NumFolders ||
         SzAr_GetFolderUnpackSize(&db.db,b)>MAX_ROM || !SzBitWithVals_Check(&db.CRCs,i)) continue;
      char full[4096];
      if(!name7(&db,i,full,sizeof full) || !strncmp(full,"__MACOSX/",9)) continue;
      const char *name=pd_base_name(full);
      int rank=rank_of(name);
      if(!rank || *name=='.' || rank<best || (rank==best && size<=e->size)) continue;
      best=rank;
      e->size=(uint32_t)size; e->crc=db.CRCs.Vals[i]; e->offset=i; e->method=700;
      strcpy(e->ext,strrchr(name,'.'));
      for(char *c=e->ext;*c;c++) *c|=32;
      e->name[0]=0;
      if(strlen(name)<sizeof e->name && !strpbrk(name,"<>:\"|?*")) strcpy(e->name,name);
    }
    ok=best>0;
    if(ok && head) *len=prefix7(fp,&db,e->offset,head,*len);
  } else if(ok) {
    UInt32 i=e->offset,block=(UInt32)-1;
    Byte *data=NULL;
    size_t capacity=0,off=0,n=0;
    EarlyWrite state={take,user,0,e->size,0};
    bool streaming=chunk==1048576 && i<db.NumFiles && single_stream7(&db,i,&state);
    if(streaming) active7=&state;
    ok=i<db.NumFiles && SzBitWithVals_Check(&db.CRCs,i) && db.CRCs.Vals[i]==e->crc && db.FileToFolder[i]<db.db.NumFolders &&
       SzAr_GetFolderUnpackSize(&db.db,db.FileToFolder[i])<=MAX_ROM &&
       SzArEx_Extract(&db,&look.vt,i,&block,&data,&capacity,&off,&n,&mem7,&mem7)==SZ_OK &&
       n==e->size && off<=capacity && n<=capacity-off && (!state.sent || off==state.offset);
    active7=NULL;
    if(chunk==1048576) fprintf(stderr,"7z: %zu bytes queued during decode\n",state.sent);
    for(size_t j=state.sent;ok && j<n;) {
      size_t k=n-j<chunk?n-j:chunk;
      ok=take(user,data+off+j,k);
      j+=k;
#ifdef PD_SWITCH
      if(ok && chunk>CHUNK){
        extern void pd_zip_progress(uint32_t,uint32_t);
        pd_zip_progress(j,n);
      }
#endif
    }
    if (take==queue_block && !drain_blocks(user)) ok=false;
    free(data);
  }
  SzArEx_Free(&db,&mem7);
  free(look.buf);
  return ok;
}
static bool is7(const char *path) {
  const char *p=strrchr(path,'.');
  return p && !strcasecmp(p,".7z");
}
static bool archive_find(FILE *fp,const char *path,struct entry *e) {
  return is7(path)?seven(fp,e,NULL,NULL,0,NULL,NULL):find(fp,e);
}

