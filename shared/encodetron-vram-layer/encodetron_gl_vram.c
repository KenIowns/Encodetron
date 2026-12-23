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
static uint64_t glim(void){const char *e=getenv("MESA_OVERRIDE_VRAM_SIZE");return(e&&*e)?strtoull(e,0,10)*1048576ULL:0;}
static int gtry(uint64_t b){uint64_t l=glim();if(!l)return 1;pthread_mutex_lock(&g_m);if(u+b>l){pthread_mutex_unlock(&g_m);return 0;}u+=b;pthread_mutex_unlock(&g_m);return 1;}
#endif
#ifndef _WIN32
#define GL_API __attribute__((visibility("default")))
typedef unsigned int GLenum;typedef int GLint;typedef int GLsizei;typedef ptrdiff_t GLsizeiptr;
GL_API void glBufferData(GLenum t,GLsizeiptr sz,const void *d,GLenum us){static void(*f)(GLenum,GLsizeiptr,const void*,GLenum)=0;if(!f)f=dlsym(RTLD_NEXT,"glBufferData");if(f)f(t,(sz>0&&!gtry((uint64_t)sz))?(GLsizeiptr)-1:sz,d,us);}
GL_API void glBufferStorage(GLenum t,GLsizeiptr sz,const void *d,unsigned int fl){static void(*f)(GLenum,GLsizeiptr,const void*,unsigned int)=0;if(!f)f=dlsym(RTLD_NEXT,"glBufferStorage");if(f)f(t,(sz>0&&!gtry((uint64_t)sz))?(GLsizeiptr)-1:sz,d,fl);}
GL_API void glTexImage2D(GLenum t,GLint lv,GLint inf,GLsizei w,GLsizei h,GLint b,GLenum fm,GLenum ty,const void *px){static void(*f)(GLenum,GLint,GLint,GLsizei,GLsizei,GLint,GLenum,GLenum,const void*)=0;if(!f)f=dlsym(RTLD_NEXT,"glTexImage2D");uint64_t rq=(w>0&&h>0)?(uint64_t)w*(uint64_t)h*4ULL:0;if(f)f(t,lv,inf,gtry(rq)?w:-1,h,b,fm,ty,px);}
GL_API void glTexStorage2D(GLenum t,GLsizei lv,GLenum inf,GLsizei w,GLsizei h){static void(*f)(GLenum,GLsizei,GLenum,GLsizei,GLsizei)=0;if(!f)f=dlsym(RTLD_NEXT,"glTexStorage2D");uint64_t rq=(w>0&&h>0)?(uint64_t)w*(uint64_t)h*4ULL:0;if(f)f(t,lv,inf,gtry(rq)?w:-1,h);}
GL_API void glTexImage3D(GLenum t,GLint lv,GLint inf,GLsizei w,GLsizei h,GLsizei dp,GLint b,GLenum fm,GLenum ty,const void *px){static void(*f)(GLenum,GLint,GLint,GLsizei,GLsizei,GLsizei,GLint,GLenum,GLenum,const void*)=0;if(!f)f=dlsym(RTLD_NEXT,"glTexImage3D");uint64_t rq=(w>0&&h>0&&dp>0)?(uint64_t)w*(uint64_t)h*(uint64_t)dp*4ULL:0;if(f)f(t,lv,inf,gtry(rq)?w:-1,h,dp,b,fm,ty,px);}
GL_API void glRenderbufferStorage(GLenum t,GLenum inf,GLsizei w,GLsizei h){static void(*f)(GLenum,GLenum,GLsizei,GLsizei)=0;if(!f)f=dlsym(RTLD_NEXT,"glRenderbufferStorage");uint64_t rq=(w>0&&h>0)?(uint64_t)w*(uint64_t)h*4ULL:0;if(f)f(t,inf,gtry(rq)?w:-1,h);}
GL_API void(*glXGetProcAddress(const unsigned char *n))(void){static void*(*f)(const unsigned char*)=0;if(!f)f=dlsym(RTLD_NEXT,"glXGetProcAddress");if(n){void *m=dlsym(RTLD_DEFAULT,(const char*)n);if(m&&(!strcmp((const char*)n,"glBufferData")||!strcmp((const char*)n,"glBufferStorage")||!strcmp((const char*)n,"glTexImage2D")||!strcmp((const char*)n,"glTexStorage2D")||!strcmp((const char*)n,"glTexImage3D")||!strcmp((const char*)n,"glRenderbufferStorage")))return m;}return f?f(n):0;}
GL_API void(*glXGetProcAddressARB(const unsigned char *n))(void){return glXGetProcAddress(n);}
GL_API void(*eglGetProcAddress(const char *n))(void){static void*(*f)(const char*)=0;if(!f)f=dlsym(RTLD_NEXT,"eglGetProcAddress");if(n&&(!strcmp(n,"glBufferData")||!strcmp(n,"glBufferStorage")||!strcmp(n,"glTexImage2D")||!strcmp(n,"glTexStorage2D")||!strcmp(n,"glTexImage3D")||!strcmp(n,"glRenderbufferStorage"))){void *m=dlsym(RTLD_DEFAULT,n);if(m)return m;}return f?f(n):0;}
#endif
