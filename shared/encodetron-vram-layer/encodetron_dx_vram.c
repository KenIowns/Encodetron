#define WIN32_LEAN_AND_MEAN
#include <windows.h>
#include <stdint.h>
#include <stdlib.h>
#include <string.h>
static CRITICAL_SECTION g_cs;static INIT_ONCE g_io=INIT_ONCE_STATIC_INIT;static uint64_t g_used=0;
static BOOL CALLBACK io_cb(PINIT_ONCE o,PVOID p,PVOID *c){(void)o;(void)p;(void)c;InitializeCriticalSection(&g_cs);return TRUE;}
static uint64_t dlim(void){char b[64]={0};return GetEnvironmentVariableA("MESA_OVERRIDE_VRAM_SIZE",b,sizeof(b))>0?strtoull(b,0,10)*1048576ULL:0;}
static int dtry(uint64_t b){uint64_t l=dlim();if(!l)return 1;InitOnceExecuteOnce(&g_io,io_cb,0,0);EnterCriticalSection(&g_cs);if(g_used+b>l){LeaveCriticalSection(&g_cs);return 0;}g_used+=b;LeaveCriticalSection(&g_cs);return 1;}
typedef HRESULT(STDMETHODCALLTYPE *PFN_C11B)(void*,const void*,const void*,void**);
typedef HRESULT(STDMETHODCALLTYPE *PFN_C11T2)(void*,const void*,const void*,void**);
typedef HRESULT(STDMETHODCALLTYPE *PFN_C12CR)(void*,const void*,int,const void*,int,const void*,REFIID,void**);
typedef HRESULT(STDMETHODCALLTYPE *PFN_C12H)(void*,const void*,REFIID,void**);
static PFN_C11B o_c11b=0;static PFN_C11T2 o_c11t2=0;static PFN_C12CR o_c12cr=0;static PFN_C12H o_c12h=0;
static HRESULT STDMETHODCALLTYPE h_c11b(void *s,const void *d,const void *i,void **o){uint64_t b=d?*(const UINT*)d:0;return dtry(b)?o_c11b(s,d,i,o):E_OUTOFMEMORY;}
static HRESULT STDMETHODCALLTYPE h_c11t2(void *s,const void *d,const void *i,void **o){const UINT *u=(const UINT*)d;uint64_t b=u?(uint64_t)u[0]*(uint64_t)u[1]*4ULL*(uint64_t)(u[3]?u[3]:1):0;return dtry(b)?o_c11t2(s,d,i,o):E_OUTOFMEMORY;}
static HRESULT STDMETHODCALLTYPE h_c12cr(void *s,const void *hp,int hf,const void *rd,int st,const void *cv,REFIID ri,void **o){const uint64_t *q=(const uint64_t*)rd;uint64_t w=q?q[2]:0;uint32_t h=rd?*(const UINT*)((const char*)rd+24):1;uint16_t d=rd?*(const USHORT*)((const char*)rd+28):1;uint64_t b=w*(uint64_t)(h?h:1)*(uint64_t)(d?d:1)*4ULL;return dtry(b)?o_c12cr(s,hp,hf,rd,st,cv,ri,o):E_OUTOFMEMORY;}
static HRESULT STDMETHODCALLTYPE h_c12h(void *s,const void *hd,REFIID ri,void **o){uint64_t b=hd?*(const uint64_t*)hd:0;return dtry(b)?o_c12h(s,hd,ri,o):E_OUTOFMEMORY;}
static void patch_vt(void **vt,size_t idx,void *hk,void **orig){DWORD op;if(vt&&VirtualProtect(&vt[idx],sizeof(void*),PAGE_EXECUTE_READWRITE,&op)){if(!*orig)*orig=vt[idx];vt[idx]=hk;VirtualProtect(&vt[idx],sizeof(void*),op,&op);}}
typedef HRESULT(WINAPI *PFN_D11)(void*,int,HMODULE,UINT,const void*,UINT,UINT,void**,void*,void**);
typedef HRESULT(WINAPI *PFN_D12)(void*,int,REFIID,void**);
static PFN_D11 o_d11=0;static PFN_D12 o_d12=0;
static HRESULT WINAPI hk_d11(void *a,int dt,HMODULE sw,UINT fl,const void *lv,UINT nl,UINT sdk,void **dev,void *ul,void **ctx){HRESULT hr=o_d11(a,dt,sw,fl,lv,nl,sdk,dev,ul,ctx);if(SUCCEEDED(hr)&&dev&&*dev){void **vt=*(void***)(*dev);patch_vt(vt,3,(void*)h_c11b,(void**)&o_c11b);patch_vt(vt,5,(void*)h_c11t2,(void**)&o_c11t2);}return hr;}
static HRESULT WINAPI hk_d12(void *a,int ml,REFIID ri,void **dev){HRESULT hr=o_d12(a,ml,ri,dev);if(SUCCEEDED(hr)&&dev&&*dev){void **vt=*(void***)(*dev);patch_vt(vt,27,(void*)h_c12cr,(void**)&o_c12cr);patch_vt(vt,28,(void*)h_c12h,(void**)&o_c12h);}return hr;}
static void hook_iat(HMODULE m){if(!m)return;BYTE *b=(BYTE*)m;IMAGE_DOS_HEADER *dh=(IMAGE_DOS_HEADER*)b;if(dh->e_magic!=IMAGE_DOS_SIGNATURE)return;IMAGE_NT_HEADERS *nt=(IMAGE_NT_HEADERS*)(b+dh->e_lfanew);DWORD rva=nt->OptionalHeader.DataDirectory[IMAGE_DIRECTORY_ENTRY_IMPORT].VirtualAddress;if(!rva)return;for(IMAGE_IMPORT_DESCRIPTOR *id=(IMAGE_IMPORT_DESCRIPTOR*)(b+rva);id->Name;id++){IMAGE_THUNK_DATA *ot=(IMAGE_THUNK_DATA*)(b+id->OriginalFirstThunk),*ft=(IMAGE_THUNK_DATA*)(b+id->FirstThunk);for(;ot&&ot->u1.AddressOfData;ot++,ft++){if(IMAGE_SNAP_BY_ORDINAL(ot->u1.Ordinal))continue;const char *fn=(const char*)((IMAGE_IMPORT_BY_NAME*)(b+ot->u1.AddressOfData))->Name;if(!strcmp(fn,"D3D11CreateDevice"))patch_vt((void**)&ft->u1.Function,0,(void*)hk_d11,(void**)&o_d11);else if(!strcmp(fn,"D3D12CreateDevice"))patch_vt((void**)&ft->u1.Function,0,(void*)hk_d12,(void**)&o_d12);}}}
BOOL WINAPI DllMain(HINSTANCE h,DWORD r,LPVOID p){(void)h;(void)p;if(r==DLL_PROCESS_ATTACH&&dlim())hook_iat(GetModuleHandleW(0));return TRUE;}
