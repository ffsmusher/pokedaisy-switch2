#include <pthread.h>
#ifdef PD_SWITCH
#include <switch.h>
#endif
#define SLOT (1u<<20)
#define SLOTS 4
typedef struct {
  pthread_mutex_t lock;
  pthread_cond_t changed;
  pthread_t worker;
  FILE *out;
  unsigned head, count;
  bool done, failed, zip;
  uLong crc;
  unsigned char *buf;
  const unsigned char *blocks[SLOTS];
  size_t lengths[SLOTS];
#ifdef PD_SWITCH
  int cpu;
#endif
} ArchiveWriter;
static void *flush_blocks(void *arg) {
  ArchiveWriter *q=arg;
#ifdef PD_SWITCH
  u64 allowed=0;
  if(R_SUCCEEDED(svcGetInfo(&allowed,InfoType_CoreMask,CUR_PROCESS_HANDLE,0))) {
    unsigned others=(unsigned)allowed & ~(1u<<q->cpu);
    if(others) {
      int core=__builtin_ctz(others);
      Result rc=svcSetThreadCoreMask(CUR_THREAD_HANDLE,core,others);
      fprintf(stderr,"Archive: decoder core %d, writer core %d, affinity 0x%x\n",q->cpu,(int)svcGetCurrentProcessorNumber(),rc);
    }
  }
#endif
  pthread_mutex_lock(&q->lock);
  for (;;) {
    while(!q->count && !q->done) pthread_cond_wait(&q->changed,&q->lock);
    if(!q->count) break;
    const unsigned char *p=q->blocks[q->head];
    size_t n=q->lengths[q->head];
    pthread_mutex_unlock(&q->lock);
    if(q->zip) q->crc=crc32(q->crc,p,n);
    bool ok=file_take(q->out,p,n);
    pthread_mutex_lock(&q->lock);
    q->head=(q->head+1)%SLOTS;
    q->count--;
    if(!ok) q->failed=true;
    pthread_cond_signal(&q->changed);
    if(!ok) break;
  }
  pthread_mutex_unlock(&q->lock);
  return NULL;
}
static bool queue_block(void *user,const void *data,size_t n) {
  ArchiveWriter *q=user;
  if(n>SLOT) return false;
  pthread_mutex_lock(&q->lock);
  while(q->count==SLOTS && !q->failed) pthread_cond_wait(&q->changed,&q->lock);
  if(q->failed) { pthread_mutex_unlock(&q->lock); return false; }
  unsigned i=(q->head+q->count)%SLOTS;
  pthread_mutex_unlock(&q->lock);
  if(q->zip) {
    memcpy(q->buf+SLOT*i,data,n);
    data=q->buf+SLOT*i;
  }
  q->blocks[i]=data;
  pthread_mutex_lock(&q->lock);
  q->lengths[i]=n;
  q->count++;
  pthread_cond_signal(&q->changed);
  pthread_mutex_unlock(&q->lock);
  return true;
}
// The SDK owns the 7z dictionary. Wait until the writer releases it, even on a CRC error.
static bool drain_blocks(void *user) {
  ArchiveWriter *q=user;
  pthread_mutex_lock(&q->lock);
  while(q->count && !q->failed) pthread_cond_wait(&q->changed,&q->lock);
  bool ok=!q->failed;
  pthread_mutex_unlock(&q->lock);
  return ok;
}
static bool unpack_blocks(FILE *f,const struct entry *e,FILE *w) {
  ArchiveWriter q={.lock=PTHREAD_MUTEX_INITIALIZER,.changed=PTHREAD_COND_INITIALIZER,
    .out=w,.zip=e->method!=700,.buf=e->method==700?NULL:malloc(SLOT*SLOTS)};
#ifdef PD_SWITCH
  q.cpu=svcGetCurrentProcessorNumber();
#endif
  bool ok;
  if((!q.zip || q.buf) && !pthread_create(&q.worker,NULL,flush_blocks,&q)) {
    ok=read_entry(f,e,queue_block,&q,SLOT);
    pthread_mutex_lock(&q.lock);
    q.done=true;
    pthread_cond_signal(&q.changed);
    pthread_mutex_unlock(&q.lock);
    pthread_join(q.worker,NULL);
    ok=ok && !q.failed && (!q.zip || q.crc==e->crc);
  } else ok=read_entry(f,e,file_take,w,SLOT);
  free(q.buf);
  pthread_cond_destroy(&q.changed);
  pthread_mutex_destroy(&q.lock);
  return ok;
}

