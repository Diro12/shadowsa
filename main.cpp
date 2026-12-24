#include <android/log.h>
#include <dlfcn.h>
#include <link.h>
#include <cstdint>
#include <cstring>

#define LOG_TAG "DYNSHADOW_64"
#define LOGI(...) __android_log_print(ANDROID_LOG_INFO, LOG_TAG, __VA_ARGS__)
#define LOGW(...) __android_log_print(ANDROID_LOG_WARN, LOG_TAG, __VA_ARGS__)

struct GtasaModuleInfo {
    uintptr_t base = 0;
    bool found = false;
};

static int find_gtasa_cb(struct dl_phdr_info* info, size_t, void* data) {
    if (!info || !info->dlpi_name) return 0;
    if (std::strstr(info->dlpi_name, "libGTASA.so") != nullptr) {
        auto* out = static_cast<GtasaModuleInfo*>(data);
        out->base = static_cast<uintptr_t>(info->dlpi_addr);
        out->found = true;
        return 1;
    }
    return 0;
}

template <typename T>
static T resolve_gtasa_sym(void* handle, const char* name) {
    if (!handle) return nullptr;
    dlerror();
    void* sym = dlsym(handle, name);
    const char* err = dlerror();
    if (err != nullptr || sym == nullptr) {
        LOGW("Missing symbol: %s (%s)", name, err ? err : "null");
        return nullptr;
    }
    return reinterpret_cast<T>(sym);
}

extern "C" __attribute__((constructor))
void dynshadow64_init() {
    GtasaModuleInfo mod{};
    dl_iterate_phdr(find_gtasa_cb, &mod);

    void* handle = dlopen("libGTASA.so", RTLD_LAZY | RTLD_NOLOAD);
    if (!handle) {
        handle = dlopen("libGTASA.so", RTLD_LAZY);
    }

    if (!mod.found && !handle) {
        LOGW("libGTASA.so belum ada saat constructor jalan");
        return;
    }

    // Cek beberapa simbol inti RenderWare/raster yang umum dipakai sistem shadow
    auto rw_engine     = resolve_gtasa_sym<void**>(handle, "RwEngineInstance");
    auto raster_lock   = resolve_gtasa_sym<void*>(handle, "_Z12RwRasterLockP8RwRasterhi");
    auto raster_unlock = resolve_gtasa_sym<void*>(handle, "_Z14RwRasterUnlockP8RwRaster");
    auto shadow_store  = resolve_gtasa_sym<void*>(handle, "_ZN13CShadowsStore16AddPermanentShadowEhP9CPhysicalffffssss");

    LOGI("base=0x%zx handle=%p engine=%p lock=%p unlock=%p shadow=%p",
         static_cast<size_t>(mod.base),
         handle,
         rw_engine,
         raster_lock,
         raster_unlock,
         shadow_store);
}

extern "C" __attribute__((visibility("default")))
int dynshadow64_abi_version() {
    return 64;
}
