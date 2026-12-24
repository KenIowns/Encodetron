#define _GNU_SOURCE
#include <stdint.h>
#include <stdlib.h>
#include <string.h>
#include <stddef.h>
#ifdef _WIN32
#include <windows.h>
static CRITICAL_SECTION g_m;static INIT_ONCE g_o=INIT_ONCE_STATIC_INIT;
static BOOL CALLBACK ic(PINIT_ONCE o,PVOID p,PVOID *c){(void)o;(void)p;(void)c;InitializeCriticalSection(&g_m);return TRUE;}
static uint64_t glim(void){char b[64]={0};return GetEnvironmentVariableA("MESA_OVERRIDE_VRAM_SIZE",b,sizeof(b))>0?strtoull(b,0,10)*1048576ULL:0;}
static int gtry(uint64_t b){const char *sp=getenv("ENCODETRON_PROGRAM_VRAM_SPILLOVER");if(sp&&sp[0]=='1')return 1;uint64_t l=glim();if(!l)return 1;InitOnceExecuteOnce(&g_o,ic,0,0);EnterCriticalSection(&g_m);static uint64_t u=0;if(u+b>l){LeaveCriticalSection(&g_m);return 0;}u+=b;LeaveCriticalSection(&g_m);return 1;}
#else
#include <dlfcn.h>
#include <pthread.h>
static pthread_mutex_t g_m=PTHREAD_MUTEX_INITIALIZER;static uint64_t u=0;
static struct { unsigned int k, id; uint64_t sz; } g_tr[4096];
static uint64_t glim(void){const char *e=getenv("MESA_OVERRIDE_VRAM_SIZE");if(!e||!*e)e=getenv("ENCODETRON_VRAM_LIMIT_MB");return(e&&*e)?strtoull(e,0,10)*1048576ULL:0;}
static int gset(unsigned int k, unsigned int id, uint64_t b){if(getenv("LIBGL_ALWAYS_SOFTWARE"))return 1;uint64_t l=glim();if(!l)return 1;pthread_mutex_lock(&g_m);uint64_t old=0;int sl=-1;if(id){for(int i=0;i<4096;i++){if(g_tr[i].k==k&&g_tr[i].id==id){old=g_tr[i].sz;sl=i;break;}if(sl<0&&!g_tr[i].id)sl=i;}}uint64_t nu=(u>=old)?(u-old+b):b;if(nu>l){pthread_mutex_unlock(&g_m);return 0;}u=nu;if(id&&sl>=0){g_tr[sl].k=k;g_tr[sl].id=id;g_tr[sl].sz=b;}pthread_mutex_unlock(&g_m);return 1;}
static void gdel(unsigned int k, int n, const unsigned int *ids){if(!ids||n<=0)return;pthread_mutex_lock(&g_m);for(int j=0;j<n;j++){if(!ids[j])continue;for(int i=0;i<4096;i++){if(g_tr[i].k==k&&g_tr[i].id==ids[j]){u=(u>=g_tr[i].sz)?(u-g_tr[i].sz):0;g_tr[i].id=0;g_tr[i].sz=0;break;}}}pthread_mutex_unlock(&g_m);}
static unsigned int gcur(unsigned int p){static void(*gi)(unsigned int,int*)=0;if(!gi)gi=dlsym(RTLD_NEXT,"glGetIntegerv");int v=0;if(gi)gi(p,&v);return v>0?(unsigned int)v:0;}
static unsigned int gbid(unsigned int t){switch(t){case 0x8892:return gcur(0x8894);case 0x8893:return gcur(0x8895);case 0x88EB:return gcur(0x88ED);case 0x88EC:return gcur(0x88EF);case 0x8A11:return gcur(0x8A28);case 0x90D2:return gcur(0x90D3);default:return 0;}}
#define GL_API __attribute__((visibility("default")))
#include <sys/mman.h>
GL_API int posix_memalign(void **memptr, size_t alignment, size_t size){static int(*f)(void**,size_t,size_t)=0;if(!f)f=dlsym(RTLD_NEXT,"posix_memalign");int r=f?f(memptr,alignment,size):-1;const char *vc=getenv("ENCODETRON_VRAM_COMPRESS");if(r==0&&memptr&&*memptr&&size>=1048576&&vc&&vc[0]=='1')madvise((void*)((uintptr_t)(*memptr)&~(uintptr_t)4095),size&~(size_t)4095,MADV_MERGEABLE);return r;}

typedef unsigned int GLenum;typedef unsigned int GLuint;typedef int GLint;typedef int GLsizei;typedef ptrdiff_t GLsizeiptr;
GL_API void glBufferData(GLenum t,GLsizeiptr sz,const void *d,GLenum us){static void(*f)(GLenum,GLsizeiptr,const void*,GLenum)=0;if(!f)f=dlsym(RTLD_NEXT,"glBufferData");int ok=(sz<=0)||gset(1,gbid(t),(uint64_t)sz);if(f)f(t,ok?sz:(GLsizeiptr)-1,d,us);}
GL_API void glBufferStorage(GLenum t,GLsizeiptr sz,const void *d,unsigned int fl){static void(*f)(GLenum,GLsizeiptr,const void*,unsigned int)=0;if(!f)f=dlsym(RTLD_NEXT,"glBufferStorage");int ok=(sz<=0)||gset(1,gbid(t),(uint64_t)sz);if(f)f(t,ok?sz:(GLsizeiptr)-1,d,fl);}
GL_API void glDeleteBuffers(GLsizei n,const GLuint *b){static void(*f)(GLsizei,const GLuint*)=0;if(!f)f=dlsym(RTLD_NEXT,"glDeleteBuffers");gdel(1,n,b);if(f)f(n,b);}
GL_API void glTexImage2D(GLenum t,GLint lv,GLint inf,GLsizei w,GLsizei h,GLint b,GLenum fm,GLenum ty,const void *px){static void(*f)(GLenum,GLint,GLint,GLsizei,GLsizei,GLint,GLenum,GLenum,const void*)=0;if(!f)f=dlsym(RTLD_NEXT,"glTexImage2D");uint64_t rq=(w>0&&h>0)?(uint64_t)w*(uint64_t)h*4ULL:0;int ok=(lv>0)||gset(2,gcur(0x8069),rq);if(f)f(t,lv,inf,ok?w:-1,h,b,fm,ty,px);}
GL_API void glTexStorage2D(GLenum t,GLsizei lv,GLenum inf,GLsizei w,GLsizei h){static void(*f)(GLenum,GLsizei,GLenum,GLsizei,GLsizei)=0;if(!f)f=dlsym(RTLD_NEXT,"glTexStorage2D");uint64_t rq=(w>0&&h>0)?(uint64_t)w*(uint64_t)h*4ULL:0;int ok=gset(2,gcur(0x8069),rq);if(f)f(t,lv,inf,ok?w:-1,h);}
GL_API void glDeleteTextures(GLsizei n,const GLuint *tx){static void(*f)(GLsizei,const GLuint*)=0;if(!f)f=dlsym(RTLD_NEXT,"glDeleteTextures");gdel(2,n,tx);if(f)f(n,tx);}
GL_API void glRenderbufferStorage(GLenum t,GLenum inf,GLsizei w,GLsizei h){static void(*f)(GLenum,GLenum,GLsizei,GLsizei)=0;if(!f)f=dlsym(RTLD_NEXT,"glRenderbufferStorage");uint64_t rq=(w>0&&h>0)?(uint64_t)w*(uint64_t)h*4ULL:0;int ok=gset(3,gcur(0x8CA7),rq);if(f)f(t,inf,ok?w:-1,h);}
GL_API void glDeleteRenderbuffers(GLsizei n,const GLuint *rb){static void(*f)(GLsizei,const GLuint*)=0;if(!f)f=dlsym(RTLD_NEXT,"glDeleteRenderbuffers");gdel(3,n,rb);if(f)f(n,rb);}
GL_API void(*glXGetProcAddress(const unsigned char *n))(void){static void*(*f)(const unsigned char*)=0;if(!f)f=dlsym(RTLD_NEXT,"glXGetProcAddress");if(n){void *m=dlsym(RTLD_DEFAULT,(const char*)n);if(m&&(!strcmp((const char*)n,"glBufferData")||!strcmp((const char*)n,"glBufferStorage")||!strcmp((const char*)n,"glDeleteBuffers")||!strcmp((const char*)n,"glTexImage2D")||!strcmp((const char*)n,"glTexStorage2D")||!strcmp((const char*)n,"glDeleteTextures")||!strcmp((const char*)n,"glRenderbufferStorage")||!strcmp((const char*)n,"glDeleteRenderbuffers")))return m;}return f?f(n):0;}
GL_API void(*glXGetProcAddressARB(const unsigned char *n))(void){return glXGetProcAddress(n);}
GL_API void(*eglGetProcAddress(const char *n))(void){static void*(*f)(const char*)=0;if(!f)f=dlsym(RTLD_NEXT,"eglGetProcAddress");if(n&&(!strcmp(n,"glBufferData")||!strcmp(n,"glBufferStorage")||!strcmp(n,"glDeleteBuffers")||!strcmp(n,"glTexImage2D")||!strcmp(n,"glTexStorage2D")||!strcmp(n,"glDeleteTextures")||!strcmp(n,"glRenderbufferStorage")||!strcmp(n,"glDeleteRenderbuffers"))){void *m=dlsym(RTLD_DEFAULT,n);if(m)return m;}return f?f(n):0;}
#endif
