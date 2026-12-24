#include "vk-internal.h"

typedef struct shaderc_compiler *shaderc_compiler_t;
typedef struct shaderc_compile_options *shaderc_compile_options_t;
typedef struct shaderc_compilation_result *shaderc_compilation_result_t;
typedef shaderc_compiler_t (*PFN_shaderc_compiler_initialize)(void);
typedef void (*PFN_shaderc_compiler_release)(shaderc_compiler_t);
typedef shaderc_compile_options_t (*PFN_shaderc_compile_options_initialize)(void);
typedef void (*PFN_shaderc_compile_options_set_optimization_level)(shaderc_compile_options_t, int);
typedef void (*PFN_shaderc_compile_options_release)(shaderc_compile_options_t);
typedef shaderc_compilation_result_t (*PFN_shaderc_compile_into_spv)(const shaderc_compiler_t, const char *, size_t, int, const char *, const char *, const shaderc_compile_options_t);
typedef int (*PFN_shaderc_result_get_compilation_status)(const shaderc_compilation_result_t);
typedef size_t (*PFN_shaderc_result_get_length)(const shaderc_compilation_result_t);
typedef const char *(*PFN_shaderc_result_get_bytes)(const shaderc_compilation_result_t);
typedef void (*PFN_shaderc_result_release)(shaderc_compilation_result_t);

static void *sc_lib = NULL;
static shaderc_compiler_t sc_comp = NULL;
static PFN_shaderc_compile_options_initialize p_opt_init = NULL;
static PFN_shaderc_compile_options_set_optimization_level p_opt_level = NULL;
static PFN_shaderc_compile_options_release p_opt_rel = NULL;
static PFN_shaderc_compile_into_spv p_compile = NULL;
static PFN_shaderc_result_get_compilation_status p_status = NULL;
static PFN_shaderc_result_get_length p_len = NULL;
static PFN_shaderc_result_get_bytes p_bytes = NULL;
static PFN_shaderc_result_release p_res_rel = NULL;

bool vk_init_shaderc(void)
{
        if (sc_comp) return true;
#if defined(_WIN32)
        const char *cands[] = {"shaderc_shared.dll", NULL};
#elif defined(__APPLE__)
        const char *cands[] = {"libshaderc_shared.1.dylib", "libshaderc_shared.dylib", NULL};
#else
        const char *cands[] = {"libshaderc_shared.so.1", "libshaderc_shared.so", NULL};
#endif
        for (int i = 0; *(cands + i); i++) { sc_lib = os_dlopen(*(cands + i)); if (sc_lib) break; }
        if (!sc_lib) return false;
        PFN_shaderc_compiler_initialize p_init = (PFN_shaderc_compiler_initialize)os_dlsym(sc_lib, "shaderc_compiler_initialize");
        p_opt_init = (PFN_shaderc_compile_options_initialize)os_dlsym(sc_lib, "shaderc_compile_options_initialize");
        p_opt_level = (PFN_shaderc_compile_options_set_optimization_level)os_dlsym(sc_lib, "shaderc_compile_options_set_optimization_level");
        p_opt_rel = (PFN_shaderc_compile_options_release)os_dlsym(sc_lib, "shaderc_compile_options_release");
        p_compile = (PFN_shaderc_compile_into_spv)os_dlsym(sc_lib, "shaderc_compile_into_spv");
        p_status = (PFN_shaderc_result_get_compilation_status)os_dlsym(sc_lib, "shaderc_result_get_compilation_status");
        p_len = (PFN_shaderc_result_get_length)os_dlsym(sc_lib, "shaderc_result_get_length");
        p_bytes = (PFN_shaderc_result_get_bytes)os_dlsym(sc_lib, "shaderc_result_get_bytes");
        p_res_rel = (PFN_shaderc_result_release)os_dlsym(sc_lib, "shaderc_result_release");
        if (!p_init || !p_compile || !p_status || !p_len || !p_bytes || !p_res_rel) return false;
        sc_comp = p_init();
        return sc_comp != NULL;
}
uint32_t *vk_compile_glsl_to_spv(const char *glsl, bool is_fragment, size_t *out_bytes)
{
        *out_bytes = 0;
        if (!glsl || !vk_init_shaderc()) return NULL;
        shaderc_compile_options_t opt = p_opt_init ? p_opt_init() : NULL;
        if (opt && p_opt_level) p_opt_level(opt, 2);
        shaderc_compilation_result_t res = p_compile(sc_comp, glsl, strlen(glsl), is_fragment ? 1 : 0, "encodetron.glsl", "main", opt);
        if (opt && p_opt_rel) p_opt_rel(opt);
        if (!res) return NULL;
        if (p_status(res) != 0) { p_res_rel(res); return NULL; }
        size_t len = p_len(res);
        uint32_t *spv = NULL;
        if (len > 0) { spv = bmalloc(len); memcpy(spv, p_bytes(res), len); *out_bytes = len; }
        p_res_rel(res);
        return spv;
}
