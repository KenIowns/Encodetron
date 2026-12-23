#define WIN32_LEAN_AND_MEAN
#include <windows.h>
#include <objbase.h>
#include <stdint.h>
#include <stdlib.h>
#include <string.h>
static CRITICAL_SECTION g_cs;static INIT_ONCE g_io=INIT_ONCE_STATIC_INIT;static uint64_t g_used=0;
static BOOL CALLBACK io_cb(PINIT_ONCE o,PVOID p,PVOID *c){(void)o;(void)p;(void)c;InitializeCriticalSection(&g_cs);return TRUE;}
static void dread_cfg(uint64_t *mb,int *sp){*mb=0;*sp=0;char b[64]={0};if(GetEnvironmentVariableA("ENCODETRON_PROGRAM_VRAM_LIMIT_MB",b,64)>0)*mb=strtoull(b,0,10);else if(GetEnvironmentVariableA("MESA_OVERRIDE_VRAM_SIZE",b,64)>0)*mb=strtoull(b,0,10);if(GetEnvironmentVariableA("ENCODETRON_PROGRAM_VRAM_SPILLOVER",b,8)>0&&b[0]=='1')*sp=1;if(*mb==0&&GetEnvironmentVariableA("LOCALAPPDATA",b,64)>0){char fp[512];lstrcpyA(fp,b);lstrcatA(fp,"\\Encodetron\\encodetron_vram.conf");HANDLE hf=CreateFileA(fp,GENERIC_READ,FILE_SHARE_READ,0,OPEN_EXISTING,0,0);if(hf!=INVALID_HANDLE_VALUE){char rb[64]={0};DWORD br=0;if(ReadFile(hf,rb,63,&br,0)&&br>0){char *nx=0;*mb=strtoull(rb,&nx,10);while(nx&&*nx==' ')nx++;if(nx&&*nx=='1')*sp=1;}CloseHandle(hf);}}}
static int spill_on(void){uint64_t m=0;int sp=0;dread_cfg(&m,&sp);return sp;}
static uint64_t dlim(void){uint64_t m=0;int sp=0;dread_cfg(&m,&sp);return m*1048576ULL;}
static int dtry(uint64_t b){uint64_t l=dlim();if(!l)return 1;InitOnceExecuteOnce(&g_io,io_cb,0,0);EnterCriticalSection(&g_cs);if(g_used+b>l){LeaveCriticalSection(&g_cs);return 0;}g_used+=b;LeaveCriticalSection(&g_cs);return 1;}
typedef HRESULT(STDMETHODCALLTYPE *PFN_C11B)(void*,const void*,const void*,void**);
typedef HRESULT(STDMETHODCALLTYPE *PFN_C11T2)(void*,const void*,const void*,void**);
typedef HRESULT(STDMETHODCALLTYPE *PFN_C12CR)(void*,const void*,int,const void*,int,const void*,REFIID,void**);
typedef HRESULT(STDMETHODCALLTYPE *PFN_C12H)(void*,const void*,REFIID,void**);
static PFN_C11B o_c11b=0;static PFN_C11T2 o_c11t2=0;static PFN_C12CR o_c12cr=0;static PFN_C12H o_c12h=0;
static HRESULT STDMETHODCALLTYPE h_c11b(void *s,const void *d,const void *i,void **o){uint64_t b=d?*(const UINT*)d:0;return (dtry(b)||spill_on())?o_c11b(s,d,i,o):E_OUTOFMEMORY;}
static HRESULT STDMETHODCALLTYPE h_c11t2(void *s,const void *d,const void *i,void **o){const UINT *u=(const UINT*)d;uint64_t b=u?(uint64_t)u[0]*(uint64_t)u[1]*4ULL*(uint64_t)(u[3]?u[3]:1):0;return (dtry(b)||spill_on())?o_c11t2(s,d,i,o):E_OUTOFMEMORY;}
static HRESULT STDMETHODCALLTYPE h_c12cr(void *s,const void *hp,int hf,const void *rd,int st,const void *cv,REFIID ri,void **o){const uint64_t *q=(const uint64_t*)rd;uint64_t w=q?q[2]:0;uint32_t h=rd?*(const UINT*)((const char*)rd+24):1;uint16_t d=rd?*(const USHORT*)((const char*)rd+28):1;uint64_t b=w*(uint64_t)(h?h:1)*(uint64_t)(d?d:1)*4ULL;if(!dtry(b)){if(spill_on()&&hp&&*(const int*)hp==1){int m[5]={4,2,1,0,0};HRESULT hr=o_c12cr(s,m,hf,rd,st,cv,ri,o);return SUCCEEDED(hr)?hr:o_c12cr(s,hp,hf,rd,st,cv,ri,o);}return E_OUTOFMEMORY;}return o_c12cr(s,hp,hf,rd,st,cv,ri,o);}
static HRESULT STDMETHODCALLTYPE h_c12h(void *s,const void *hd,REFIID ri,void **o){uint64_t b=hd?*(const uint64_t*)hd:0;return (dtry(b)||spill_on())?o_c12h(s,hd,ri,o):E_OUTOFMEMORY;}
static void patch_vt(void **vt,size_t idx,void *hk,void **orig){DWORD op;if(vt&&VirtualProtect(&vt[idx],sizeof(void*),PAGE_EXECUTE_READWRITE,&op)){if(!*orig)*orig=vt[idx];vt[idx]=hk;VirtualProtect(&vt[idx],sizeof(void*),op,&op);}}
typedef HRESULT(WINAPI *PFN_D11)(void*,int,HMODULE,UINT,const void*,UINT,UINT,void**,void*,void**);
typedef HRESULT(WINAPI *PFN_D12)(void*,int,REFIID,void**);
static PFN_D11 o_d11=0;static PFN_D12 o_d12=0;
static HRESULT WINAPI hk_d11(void *a,int dt,HMODULE sw,UINT fl,const void *lv,UINT nl,UINT sdk,void **dev,void *ul,void **ctx){HRESULT hr=o_d11(a,dt,sw,fl,lv,nl,sdk,dev,ul,ctx);if(SUCCEEDED(hr)&&dev&&*dev){void **vt=*(void***)(*dev);patch_vt(vt,3,(void*)h_c11b,(void**)&o_c11b);patch_vt(vt,5,(void*)h_c11t2,(void**)&o_c11t2);}return hr;}
static HRESULT WINAPI hk_d12(void *a,int ml,REFIID ri,void **dev){HRESULT hr=o_d12(a,ml,ri,dev);if(SUCCEEDED(hr)&&dev&&*dev){void **vt=*(void***)(*dev);patch_vt(vt,27,(void*)h_c12cr,(void**)&o_c12cr);patch_vt(vt,28,(void*)h_c12h,(void**)&o_c12h);}return hr;}

typedef HRESULT(STDMETHODCALLTYPE *PFN_D9T)(void*,UINT,UINT,UINT,DWORD,int,int,void**,void*);
typedef HRESULT(STDMETHODCALLTYPE *PFN_D9B)(void*,UINT,DWORD,DWORD,int,void**,void*);
typedef HRESULT(STDMETHODCALLTYPE *PFN_D9C)(void*,UINT,int,HWND,DWORD,void*,void**);
static PFN_D9T o_d9t=0;static PFN_D9B o_d9b=0;static PFN_D9C o_d9c=0;static PFN_D9C o_d8c=0;
static HRESULT STDMETHODCALLTYPE h_d9t(void *s,UINT w,UINT h,UINT l,DWORD u,int f,int p,void **t,void *sh){if(!dtry((uint64_t)w*(uint64_t)h*4ULL)){if(spill_on()){HRESULT hr=o_d9t(s,w,h,l,u,f,p==0?1:p,t,sh);return SUCCEEDED(hr)?hr:o_d9t(s,w,h,l,u,f,p,t,sh);}return(HRESULT)0x8876017CL;}return o_d9t(s,w,h,l,u,f,p,t,sh);}
static HRESULT STDMETHODCALLTYPE h_d9b(void *s,UINT ln,DWORD u,DWORD fv,int p,void **b,void *sh){if(!dtry(ln)){if(spill_on()){HRESULT hr=o_d9b(s,ln,u,fv,p==0?1:p,b,sh);return SUCCEEDED(hr)?hr:o_d9b(s,ln,u,fv,p,b,sh);}return(HRESULT)0x8876017CL;}return o_d9b(s,ln,u,fv,p,b,sh);}
static HRESULT STDMETHODCALLTYPE h_d9c(void *s,UINT a,int dt,HWND w,DWORD bf,void *pp,void **dv){HRESULT hr=o_d9c(s,a,dt,w,bf,pp,dv);if(SUCCEEDED(hr)&&dv&&*dv){void **vt=*(void***)(*dv);patch_vt(vt,23,(void*)h_d9t,(void**)&o_d9t);patch_vt(vt,26,(void*)h_d9b,(void**)&o_d9b);}return hr;}
static HRESULT STDMETHODCALLTYPE h_d8c(void *s,UINT a,int dt,HWND w,DWORD bf,void *pp,void **dv){HRESULT hr=o_d8c(s,a,dt,w,bf,pp,dv);if(SUCCEEDED(hr)&&dv&&*dv){void **vt=*(void***)(*dv);patch_vt(vt,20,(void*)h_d9t,(void**)&o_d9t);patch_vt(vt,23,(void*)h_d9b,(void**)&o_d9b);}return hr;}
typedef void*(WINAPI *PFN_C89)(UINT);static PFN_C89 o_c8=0,o_c9=0;
static void* WINAPI hk_c8(UINT v){void *d=o_c8(v);if(d)patch_vt(*(void***)d,15,(void*)h_d8c,(void**)&o_d8c);return d;}
static void* WINAPI hk_c9(UINT v){void *d=o_c9(v);if(d)patch_vt(*(void***)d,16,(void*)h_d9c,(void**)&o_d9c);return d;}
typedef HRESULT(WINAPI *PFN_D10)(void*,int,HMODULE,UINT,UINT,void**);static PFN_D10 o_d10=0;
static HRESULT WINAPI hk_d10(void *a,int dt,HMODULE sw,UINT fl,UINT sdk,void **dev){HRESULT hr=o_d10(a,dt,sw,fl,sdk,dev);if(SUCCEEDED(hr)&&dev&&*dev){void **vt=*(void***)(*dev);patch_vt(vt,71,(void*)h_c11b,(void**)&o_c11b);patch_vt(vt,73,(void*)h_c11t2,(void**)&o_c11t2);}return hr;}
typedef void(WINAPI *PFN_GLT2)(UINT,int,int,int,int,int,UINT,UINT,const void*);static PFN_GLT2 o_glt2=0;
static void WINAPI hk_glt2(UINT t,int lv,int inf,int w,int h,int b,UINT fm,UINT ty,const void *px){uint64_t rq=(w>0&&h>0)?(uint64_t)w*(uint64_t)h*4ULL:0;if(o_glt2)o_glt2(t,lv,inf,(dtry(rq)||spill_on())?w:-1,h,b,fm,ty,px);}
typedef void(APIENTRY *PFN_GLBD)(UINT,ptrdiff_t,const void*,UINT);static PFN_GLBD o_glbd=0;
static void APIENTRY hk_glbd(UINT t,ptrdiff_t sz,const void *d,UINT u){if(o_glbd)o_glbd(t,(sz>0&&!dtry((uint64_t)sz)&&!spill_on())?-1:sz,d,u);}
typedef PROC(WINAPI *PFN_WGL)(LPCSTR);static PFN_WGL o_wgl=0;
static PROC WINAPI hk_wgl(LPCSTR n){PROC p=o_wgl?o_wgl(n):0;if(p&&n&&(!strcmp(n,"glBufferData")||!strcmp(n,"glBufferStorage"))){o_glbd=(PFN_GLBD)p;return(PROC)hk_glbd;}return p;}
static void hook_iat(HMODULE m){if(!m)return;BYTE *b=(BYTE*)m;IMAGE_DOS_HEADER *dh=(IMAGE_DOS_HEADER*)b;if(dh->e_magic!=IMAGE_DOS_SIGNATURE)return;IMAGE_NT_HEADERS *nt=(IMAGE_NT_HEADERS*)(b+dh->e_lfanew);DWORD rva=nt->OptionalHeader.DataDirectory[IMAGE_DIRECTORY_ENTRY_IMPORT].VirtualAddress;if(!rva)return;for(IMAGE_IMPORT_DESCRIPTOR *id=(IMAGE_IMPORT_DESCRIPTOR*)(b+rva);id->Name;id++){IMAGE_THUNK_DATA *ot=(IMAGE_THUNK_DATA*)(b+id->OriginalFirstThunk),*ft=(IMAGE_THUNK_DATA*)(b+id->FirstThunk);for(;ot&&ot->u1.AddressOfData;ot++,ft++){if(IMAGE_SNAP_BY_ORDINAL(ot->u1.Ordinal))continue;const char *fn=(const char*)((IMAGE_IMPORT_BY_NAME*)(b+ot->u1.AddressOfData))->Name;if(!strcmp(fn,"D3D11CreateDevice"))patch_vt((void**)&ft->u1.Function,0,(void*)hk_d11,(void**)&o_d11);else if(!strcmp(fn,"D3D12CreateDevice"))patch_vt((void**)&ft->u1.Function,0,(void*)hk_d12,(void**)&o_d12);else if(!strcmp(fn,"Direct3DCreate8"))patch_vt((void**)&ft->u1.Function,0,(void*)hk_c8,(void**)&o_c8);else if(!strcmp(fn,"Direct3DCreate9"))patch_vt((void**)&ft->u1.Function,0,(void*)hk_c9,(void**)&o_c9);else if(!strcmp(fn,"D3D10CreateDevice"))patch_vt((void**)&ft->u1.Function,0,(void*)hk_d10,(void**)&o_d10);else if(!strcmp(fn,"glTexImage2D"))patch_vt((void**)&ft->u1.Function,0,(void*)hk_glt2,(void**)&o_glt2);else if(!strcmp(fn,"wglGetProcAddress"))patch_vt((void**)&ft->u1.Function,0,(void*)hk_wgl,(void**)&o_wgl);}}}
BOOL WINAPI DllMain(HINSTANCE h,DWORD r,LPVOID p){(void)h;(void)p;if(r==DLL_PROCESS_ATTACH&&dlim())hook_iat(GetModuleHandleW(0));return TRUE;}
