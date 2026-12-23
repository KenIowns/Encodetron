#include <stdint.h>
#include <stdlib.h>
#include <string.h>
#ifdef _WIN32
#include <windows.h>
#define LAYER_EXPORT __declspec(dllexport)
#define VKAPI_CALL __stdcall
static CRITICAL_SECTION g_mtx;static INIT_ONCE g_once=INIT_ONCE_STATIC_INIT;
static BOOL CALLBACK init_cs(PINIT_ONCE o,PVOID p,PVOID *c){(void)o;(void)p;(void)c;InitializeCriticalSection(&g_mtx);return TRUE;}
static void lock_m(void){InitOnceExecuteOnce(&g_once,init_cs,0,0);EnterCriticalSection(&g_mtx);}
static void unlock_m(void){LeaveCriticalSection(&g_mtx);}
#else
#include <pthread.h>
#define LAYER_EXPORT __attribute__((visibility("default")))
#define VKAPI_CALL
static pthread_mutex_t g_mtx=PTHREAD_MUTEX_INITIALIZER;
static void lock_m(void){pthread_mutex_lock(&g_mtx);}
static void unlock_m(void){pthread_mutex_unlock(&g_mtx);}
#endif
typedef int32_t VkResult;typedef uint32_t VkFlags;typedef uint64_t VkDeviceSize;
typedef void *VkInstance,*VkPhysicalDevice,*VkDevice,*VkDeviceMemory;
typedef void(VKAPI_CALL *PFN_vkVoidFunction)(void);
#define VK_SUCCESS 0
#define VK_ERROR_OUT_OF_DEVICE_MEMORY (-2)
#define VK_ERROR_INITIALIZATION_FAILED (-3)
#define VK_STRUCTURE_TYPE_LOADER_INSTANCE_CREATE_INFO 47
#define VK_STRUCTURE_TYPE_LOADER_DEVICE_CREATE_INFO 48
#define VK_LAYER_LINK_INFO 0
#define LAYER_NEGOTIATE_INTERFACE_STRUCT 1
typedef struct{uint32_t propertyFlags,heapIndex;}VkMemoryType;
typedef struct{VkDeviceSize size;VkFlags flags;}VkMemoryHeap;
typedef struct{uint32_t memoryTypeCount;VkMemoryType memoryTypes[32];uint32_t memoryHeapCount;VkMemoryHeap memoryHeaps[16];}VkPhysicalDeviceMemoryProperties;
typedef struct{int sType;void *pNext;VkPhysicalDeviceMemoryProperties memoryProperties;}VkPhysicalDeviceMemoryProperties2;
typedef struct{int sType;const void *pNext;VkDeviceSize allocationSize;uint32_t memoryTypeIndex;}VkMemoryAllocateInfo;
typedef struct VkLayerInstanceLink_{struct VkLayerInstanceLink_ *pNext;PFN_vkVoidFunction(VKAPI_CALL *pfnNextGetInstanceProcAddr)(VkInstance,const char*);PFN_vkVoidFunction(VKAPI_CALL *pfnNextGetPhysicalDeviceProcAddr)(VkInstance,const char*);}VkLayerInstanceLink;
typedef struct{int sType;const void *pNext;int function;union{VkLayerInstanceLink *pLayerInfo;}u;}VkLayerInstanceCreateInfo;
typedef struct VkLayerDeviceLink_{struct VkLayerDeviceLink_ *pNext;PFN_vkVoidFunction(VKAPI_CALL *pfnNextGetInstanceProcAddr)(VkInstance,const char*);PFN_vkVoidFunction(VKAPI_CALL *pfnNextGetDeviceProcAddr)(VkDevice,const char*);}VkLayerDeviceLink;
typedef struct{int sType;const void *pNext;int function;union{VkLayerDeviceLink *pLayerInfo;}u;}VkLayerDeviceCreateInfo;
typedef struct{int sType;const void *pNext;}VkGenericHeader;
typedef struct{int sType;void *pNext;uint32_t loaderLayerInterfaceVersion;PFN_vkVoidFunction(VKAPI_CALL *pfnGetInstanceProcAddr)(VkInstance,const char*);PFN_vkVoidFunction(VKAPI_CALL *pfnGetDeviceProcAddr)(VkDevice,const char*);PFN_vkVoidFunction(VKAPI_CALL *pfnGetPhysicalDeviceProcAddr)(VkInstance,const char*);}VkNegotiateLayerInterface;
typedef PFN_vkVoidFunction(VKAPI_CALL *PFN_gipa)(VkInstance,const char*);
typedef PFN_vkVoidFunction(VKAPI_CALL *PFN_gdpa)(VkDevice,const char*);
typedef void(VKAPI_CALL *PFN_mp1)(VkPhysicalDevice,VkPhysicalDeviceMemoryProperties*);
typedef void(VKAPI_CALL *PFN_mp2)(VkPhysicalDevice,VkPhysicalDeviceMemoryProperties2*);
typedef VkResult(VKAPI_CALL *PFN_al)(VkDevice,const VkMemoryAllocateInfo*,const void*,VkDeviceMemory*);
typedef void(VKAPI_CALL *PFN_fr)(VkDevice,VkDeviceMemory,const void*);
typedef VkResult(VKAPI_CALL *PFN_ci)(const VkGenericHeader*,const void*,VkInstance*);
typedef VkResult(VKAPI_CALL *PFN_cd)(VkPhysicalDevice,const VkGenericHeader*,const void*,VkDevice*);
static uint64_t g_used=0;static uint32_t g_dmask=0xFFFFFFFFu;static int g_sidx=-1;
static int spill_on(void){
#ifdef _WIN32
char b[8]={0};return GetEnvironmentVariableA("ENCODETRON_PROGRAM_VRAM_SPILLOVER",b,8)>0&&b[0]=='1';
#else
const char *e=getenv("ENCODETRON_PROGRAM_VRAM_SPILLOVER");return e&&e[0]=='1';
#endif
}struct arec{VkDeviceMemory m;uint64_t s;};static struct arec *g_a=0;static size_t g_ac=0,g_ap=0;
static PFN_gipa g_gipa=0;static PFN_mp1 g_mp1=0;static PFN_mp2 g_mp2=0;
struct drec{VkDevice d;PFN_gdpa gdpa;PFN_al al;PFN_fr fr;};static struct drec g_d[32];static size_t g_dc=0;
static uint64_t get_lim(void){
#ifdef _WIN32
char b[64]={0};return GetEnvironmentVariableA("MESA_OVERRIDE_VRAM_SIZE",b,sizeof(b))>0?strtoull(b,0,10)*1048576ULL:0;
#else
const char *e=getenv("MESA_OVERRIDE_VRAM_SIZE");return(e&&*e)?strtoull(e,0,10)*1048576ULL:0;
#endif
}
static void clamp_heaps(VkPhysicalDeviceMemoryProperties *p){uint64_t l=get_lim();if(!l||!p)return;for(uint32_t i=0;i<p->memoryHeapCount;i++)if((p->memoryHeaps[i].flags&1u)&&p->memoryHeaps[i].size>l)p->memoryHeaps[i].size=l;
	g_dmask=0;g_sidx=-1;for(uint32_t j=0;j<p->memoryTypeCount;j++){uint32_t fl=p->memoryTypes[j].propertyFlags;if(fl&1u)g_dmask|=(1u<<j);else if((fl&2u)&&g_sidx<0)g_sidx=(int)j;}}
static void VKAPI_CALL my_mp1(VkPhysicalDevice ph,VkPhysicalDeviceMemoryProperties *p){if(g_mp1)g_mp1(ph,p);clamp_heaps(p);}
static void VKAPI_CALL my_mp2(VkPhysicalDevice ph,VkPhysicalDeviceMemoryProperties2 *p){if(g_mp2)g_mp2(ph,p);if(p)clamp_heaps(&p->memoryProperties);}
static VkResult VKAPI_CALL my_al(VkDevice d,const VkMemoryAllocateInfo *in,const void *cb,VkDeviceMemory *m){lock_m();struct drec *r=0;for(size_t i=0;i<g_dc;i++)if(g_d[i].d==d){r=&g_d[i];break;}PFN_al fn=r?r->al:0;uint64_t l=get_lim();VkMemoryAllocateInfo mod;const VkMemoryAllocateInfo *ain=in;int count=1;if(l&&r&&in&&(g_dmask&(1u<<in->memoryTypeIndex))&&(g_used+in->allocationSize>l)){if(spill_on()&&g_sidx>=0){mod=*in;mod.memoryTypeIndex=(uint32_t)g_sidx;ain=&mod;count=0;}else{unlock_m();return VK_ERROR_OUT_OF_DEVICE_MEMORY;}}unlock_m();
if(!fn)return VK_ERROR_INITIALIZATION_FAILED;VkResult res=fn(d,ain,cb,m);if(res!=VK_SUCCESS&&ain!=in){res=fn(d,in,cb,m);}if(res==VK_SUCCESS&&r&&in&&m&&count){lock_m();g_used+=in->allocationSize;if(g_ac==g_ap){g_ap=g_ap?g_ap*2:256;g_a=(struct arec*)realloc(g_a,g_ap*sizeof(struct arec));}g_a[g_ac++]=(struct arec){*m,in->allocationSize};unlock_m();}return res;}
static void VKAPI_CALL my_fr(VkDevice d,VkDeviceMemory m,const void *cb){lock_m();PFN_fr fn=0;for(size_t i=0;i<g_dc;i++)if(g_d[i].d==d){fn=g_d[i].fr;break;}if(m)for(size_t i=0;i<g_ac;i++)if(g_a[i].m==m){g_used=g_used>=g_a[i].s?g_used-g_a[i].s:0;g_a[i]=g_a[--g_ac];break;}unlock_m();if(fn)fn(d,m,cb);}
static PFN_vkVoidFunction VKAPI_CALL my_gdpa(VkDevice d,const char *n){if(!strcmp(n,"vkGetDeviceProcAddr"))return(PFN_vkVoidFunction)my_gdpa;if(!strcmp(n,"vkAllocateMemory"))return(PFN_vkVoidFunction)my_al;if(!strcmp(n,"vkFreeMemory"))return(PFN_vkVoidFunction)my_fr;lock_m();PFN_gdpa fn=0;for(size_t i=0;i<g_dc;i++)if(g_d[i].d==d){fn=g_d[i].gdpa;break;}unlock_m();return fn?fn(d,n):0;}
static VkResult VKAPI_CALL my_cd(VkPhysicalDevice ph,const VkGenericHeader *ci,const void *cb,VkDevice *d){VkLayerDeviceCreateInfo *l=(VkLayerDeviceCreateInfo*)ci->pNext;while(l&&(l->sType!=VK_STRUCTURE_TYPE_LOADER_DEVICE_CREATE_INFO||l->function!=VK_LAYER_LINK_INFO))l=(VkLayerDeviceCreateInfo*)l->pNext;if(!l)return VK_ERROR_INITIALIZATION_FAILED;
PFN_gipa gi=l->u.pLayerInfo->pfnNextGetInstanceProcAddr;PFN_gdpa gd=l->u.pLayerInfo->pfnNextGetDeviceProcAddr;l->u.pLayerInfo=l->u.pLayerInfo->pNext;VkResult res=((PFN_cd)gi(0,"vkCreateDevice"))(ph,ci,cb,d);if(res==VK_SUCCESS&&d){if(g_mp1){VkPhysicalDeviceMemoryProperties mp;g_mp1(ph,&mp);clamp_heaps(&mp);}lock_m();if(g_dc<32)g_d[g_dc++]=(struct drec){*d,gd,(PFN_al)gd(*d,"vkAllocateMemory"),(PFN_fr)gd(*d,"vkFreeMemory")};unlock_m();}return res;}
static VkResult VKAPI_CALL my_ci(const VkGenericHeader *ci,const void *cb,VkInstance *in){VkLayerInstanceCreateInfo *l=(VkLayerInstanceCreateInfo*)ci->pNext;while(l&&(l->sType!=VK_STRUCTURE_TYPE_LOADER_INSTANCE_CREATE_INFO||l->function!=VK_LAYER_LINK_INFO))l=(VkLayerInstanceCreateInfo*)l->pNext;if(!l)return VK_ERROR_INITIALIZATION_FAILED;
g_gipa=l->u.pLayerInfo->pfnNextGetInstanceProcAddr;l->u.pLayerInfo=l->u.pLayerInfo->pNext;VkResult res=((PFN_ci)g_gipa(0,"vkCreateInstance"))(ci,cb,in);if(res==VK_SUCCESS&&in){g_mp1=(PFN_mp1)g_gipa(*in,"vkGetPhysicalDeviceMemoryProperties");g_mp2=(PFN_mp2)g_gipa(*in,"vkGetPhysicalDeviceMemoryProperties2");if(!g_mp2)g_mp2=(PFN_mp2)g_gipa(*in,"vkGetPhysicalDeviceMemoryProperties2KHR");}return res;}
static PFN_vkVoidFunction VKAPI_CALL my_gipa(VkInstance in,const char *n){if(!strcmp(n,"vkGetInstanceProcAddr"))return(PFN_vkVoidFunction)my_gipa;if(!strcmp(n,"vkCreateInstance"))return(PFN_vkVoidFunction)my_ci;if(!strcmp(n,"vkCreateDevice"))return(PFN_vkVoidFunction)my_cd;if(!strcmp(n,"vkGetPhysicalDeviceMemoryProperties"))return(PFN_vkVoidFunction)my_mp1;if(!strcmp(n,"vkGetPhysicalDeviceMemoryProperties2")||!strcmp(n,"vkGetPhysicalDeviceMemoryProperties2KHR"))return(PFN_vkVoidFunction)my_mp2;return g_gipa?g_gipa(in,n):0;}
LAYER_EXPORT VkResult VKAPI_CALL vkNegotiateLoaderLayerInterfaceVersion(VkNegotiateLayerInterface *v){if(!v||v->sType!=LAYER_NEGOTIATE_INTERFACE_STRUCT)return VK_ERROR_INITIALIZATION_FAILED;if(v->loaderLayerInterfaceVersion>=2){v->loaderLayerInterfaceVersion=2;v->pfnGetInstanceProcAddr=my_gipa;v->pfnGetDeviceProcAddr=my_gdpa;v->pfnGetPhysicalDeviceProcAddr=0;}return VK_SUCCESS;}
