#include <fcntl.h>
#include <errno.h>
#include <stdarg.h>
#include <stdio.h>
#include <string.h>
#include <stdlib.h>
#include <sys/stat.h>
#include <unistd.h>
static int lf=-1;
static void L(const char *fmt, ...){ char b[512]; va_list ap; va_start(ap,fmt); int n=vsnprintf(b,sizeof b,fmt,ap); va_end(ap); if(n<=0) return; if(lf<0) lf=open("/data/ttpc/fswprobe.log",O_WRONLY|O_CREAT|O_APPEND,0666); if(lf>=0){ ssize_t r=write(lf,b,(size_t)n); (void)r; r=write(lf,"\n",1); (void)r; } }
static void wt(const char *path, const char *text){ int fd=open(path,O_WRONLY|O_CREAT|O_TRUNC,0644); if(fd<0){ L("open %s failed errno=%d",path,errno); return; } ssize_t w=write(fd,text,strlen(text)); fsync(fd); close(fd); struct stat st; int r=stat(path,&st); L("write %s w=%zd stat=%d size=%lld",path,w,r,r==0?(long long)st.st_size:-1LL); }
int main(){ L("=== fswprobe pid=%d",(int)getpid()); wt("/data/ttpc/zzz_payload.txt","hello from payload"); wt("/system_data/priv/home/1a5b96d7/np/zzz_probe.dat","hello np dir"); wt("/system_data/priv/home/1a5b96d7/np/auth2.dat","hello auth2");
 { static char big[8192]; memset(big,'A',sizeof big); int fd=open("/system_data/priv/home/1a5b96d7/np/config.dat",O_WRONLY|O_CREAT|O_TRUNC,0644); if(fd<0){L("open config.dat failed errno=%d",errno);} else { ssize_t w=write(fd,big,sizeof big); fsync(fd); close(fd); struct stat st; int r=stat("/system_data/priv/home/1a5b96d7/np/config.dat",&st); L("write config.dat w=%zd stat=%d size=%lld",w,r,r==0?(long long)st.st_size:-1LL); } }
 L("done"); return 0; }
