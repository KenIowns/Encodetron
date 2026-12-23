#import <Foundation/Foundation.h>
#import <Metal/Metal.h>
#import <objc/runtime.h>
#include <pthread.h>
#include <stdlib.h>
static pthread_mutex_t g_m=PTHREAD_MUTEX_INITIALIZER;static uint64_t g_u=0;
static uint64_t mlim(void){const char *e=getenv("MESA_OVERRIDE_VRAM_SIZE");return(e&&*e)?strtoull(e,0,10)*1048576ULL:0;}
static int mtry(uint64_t b){uint64_t l=mlim();if(!l)return 1;pthread_mutex_lock(&g_m);if(g_u+b>l){pthread_mutex_unlock(&g_m);return 0;}g_u+=b;pthread_mutex_unlock(&g_m);return 1;}
static id(*o_buf)(id,SEL,NSUInteger,MTLResourceOptions)=0;
static id(*o_tex)(id,SEL,MTLTextureDescriptor*)=0;
static uint64_t(*o_rec)(id,SEL)=0;
static id n_buf(id s,SEL _c,NSUInteger len,MTLResourceOptions opt){if(!mtry(len)){const char *sp=getenv("ENCODETRON_PROGRAM_VRAM_SPILLOVER");if(sp&&sp[0]=='1')return o_buf(s,_c,len,(opt&~MTLResourceStorageModeMask)|MTLResourceStorageModeShared);return nil;}return o_buf(s,_c,len,opt);}
static id n_tex(id s,SEL _c,MTLTextureDescriptor *d){uint64_t b=d?(uint64_t)d.width*(uint64_t)d.height*(uint64_t)(d.depth?:1)*4ULL*(uint64_t)(d.arrayLength?:1):0;return mtry(b)?o_tex(s,_c,d):nil;}
static uint64_t n_rec(id s,SEL _c){uint64_t l=mlim(),r=o_rec?o_rec(s,_c):0;return(l&&(!r||l<r))?l:r;}
__attribute__((constructor)) static void init_mtl_vram(void){if(!mlim())return;id<MTLDevice> dev=MTLCreateSystemDefaultDevice();if(!dev)return;Class c=object_getClass(dev);Method m1=class_getInstanceMethod(c,@selector(newBufferWithLength:options:));if(m1){o_buf=(void*)method_getImplementation(m1);method_setImplementation(m1,(IMP)n_buf);}Method m2=class_getInstanceMethod(c,@selector(newTextureWithDescriptor:));if(m2){o_tex=(void*)method_getImplementation(m2);method_setImplementation(m2,(IMP)n_tex);}Method m3=class_getInstanceMethod(c,@selector(recommendedMaxWorkingSetSize));if(m3){o_rec=(void*)method_getImplementation(m3);method_setImplementation(m3,(IMP)n_rec);}}
