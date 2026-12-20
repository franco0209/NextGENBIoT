#include <fcntl.h>
#include <sys/mman.h>
#include <sys/stat.h>
#include <stdint.h>
#include <time.h>
#include <unistd.h>
#include <string.h>
#include <sched.h>
namespace trace_nb {
struct Row {int64_t begin,end,tick,thread,async_tick; int32_t count,event,cpu,tx;};
static Row *rows;
static const int capacity=650000;
static unsigned pos;
inline int64_t ns(clockid_t id=CLOCK_MONOTONIC_RAW) {
 struct timespec t; clock_gettime(id,&t); return int64_t(t.tv_sec)*1000000000+t.tv_nsec;
}
static void init() {
 int fd=open("/tmp/nb-trace.bin",O_RDWR|O_CREAT|O_TRUNC|O_NOFOLLOW,0600);
 if(fd<0) return;
 size_t bytes=capacity*sizeof(Row);
 if(ftruncate(fd,bytes)==0) {
  void* addr=mmap(NULL,bytes,PROT_READ|PROT_WRITE,MAP_SHARED,fd,0);
  if(addr!=MAP_FAILED){ rows=(Row*)addr; memset(addr,0,bytes); pos=0; }
 }
 close(fd);
}
static void record(int64_t start,int64_t end,int64_t tick,int n,int error,int tx,int64_t at=-1) {
 if(!rows) return;
 unsigned idx=__atomic_fetch_add(&pos,1u,__ATOMIC_RELAXED);
 if(idx<capacity) rows[idx]=Row{start,end,tick,ns(CLOCK_THREAD_CPUTIME_ID),at,n,error,sched_getcpu(),tx};
}
}
