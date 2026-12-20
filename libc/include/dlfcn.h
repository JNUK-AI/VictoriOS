#ifndef _VICTORIOS_DLFCN_H
#define _VICTORIOS_DLFCN_H

#ifdef __cplusplus
extern "C" {
#endif

/// @brief `RTLD_LAZY` flag (accepted, relocations bind eagerly).
#define RTLD_LAZY 0x1
/// @brief `RTLD_NOW` flag (accepted, relocations bind eagerly).
#define RTLD_NOW 0x2
/// @brief `RTLD_GLOBAL` flag (accepted, objects enter the global scope).
#define RTLD_GLOBAL 0x100
/// @brief `RTLD_LOCAL` flag (default object scope).
#define RTLD_LOCAL 0x0
/// @brief `RTLD_DEFAULT` handle for a global symbol search.
#define RTLD_DEFAULT ((void*)0)
/// @brief `RTLD_NEXT` handle for a global symbol search.
#define RTLD_NEXT ((void*)-1)

/// @brief Open a shared object handle or the main program handle.
/// @param file Shared object path or soname, or `NULL` for the main program.
/// @param mode `RTLD_*` flags.
/// @return Opaque handle, or `NULL` with `dlerror` set.
void* dlopen(const char* file, int mode);

/// @brief Look up a symbol in a handle object and its dependencies.
/// @param handle Handle from `dlopen`, `RTLD_DEFAULT`, or `RTLD_NEXT`.
/// @param name Symbol name.
/// @return Symbol address, or `NULL` with `dlerror` set.
void* dlsym(void* handle, const char* name);

/// @brief Release a handle and unload the object when unreferenced.
/// @param handle Handle from `dlopen`.
/// @return Zero on success, or non-zero on error.
int dlclose(void* handle);

/// @brief Dynamic-linker symbol information filled by `dladdr`.
typedef struct {
    /// @brief Pathname of shared object that contains the address.
    const char* dli_fname;
    /// @brief Base load address of that shared object.
    void* dli_fbase;
    /// @brief Name of nearest symbol with address less than or equal to query.
    const char* dli_sname;
    /// @brief Exact address of the nearest symbol.
    void* dli_saddr;
} Dl_info;

/// @brief Translate `addr` to the enclosing shared object and nearest symbol.
/// @param addr Code or data address to look up.
/// @param info Output `Dl_info` record.
/// @return Non-zero on match, or `0` when unresolved.
int dladdr(const void* addr, Dl_info* info);

/// @brief Return and clear the last dynamic-linking error message.
/// @return Static error string, or `NULL` when no error is pending.
char* dlerror(void);

#ifdef __cplusplus
}
#endif

#endif
