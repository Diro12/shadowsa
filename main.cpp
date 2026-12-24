#include <jni.h>
#include <android/log.h>
#include <cstdint>
#include <cstdio>
#include <cstdlib>
#include <cstring>
#include <string>
#include <algorithm>
#include <sys/stat.h>

#define LOG_TAG "libshadowsa"
#define LOGI(...) __android_log_print(ANDROID_LOG_INFO, LOG_TAG, __VA_ARGS__)
#define LOGW(...) __android_log_print(ANDROID_LOG_WARN, LOG_TAG, __VA_ARGS__)

extern "C" {
    __attribute__((visibility("default")))
    const char* GetAMLModName() {
        return "DynamicShadowSA";
    }

    __attribute__((visibility("default")))
    const char* GetAMLModVersion() {
        return "0.2.1-alpha";
    }

    __attribute__((visibility("default")))
    const char* GetAMLModAuthor() {
        return "Dio";
    }
}

namespace {

struct ShadowConfig {
    bool enabled = true;
    int shadowMapSize = 1024;      // 512 / 768 / 1024 / 2048
    float maxDistance = 45.0f;     // Jarak render shadow (meter)
    float bias = 0.0015f;          // Anti shadow-acne
    float intensity = 0.65f;       // Kepekatan bayangan (0.0 - 1.0)
    int maxEntities = 32;          // Batas entity/ped agar FPS stabil
    bool enableCascade = false;    // Matikan dulu demi performa
};

ShadowConfig g_cfg;

// Prioritas path: Android_unprotected -> Android/data standar -> /sdcard
const char* kConfigPaths[] = {
    "/storage/emulated/0/Android_unprotected/data/com.rockstargames.gtasa/configs/shadowsa.ini",
    "/storage/emulated/0/Android_unprotected/data/com.rockstargames.gtasa/files/shadowsa.ini",
    "/storage/emulated/0/Android/data/com.rockstargames.gtasa/configs/shadowsa.ini",
    "/storage/emulated/0/Android/data/com.rockstargames.gtasa/files/shadowsa.ini",
    "/sdcard/shadowsa.ini"
};

std::string Trim(const std::string& s) {
    size_t start = s.find_first_not_of(" \t\r\n");
    if (start == std::string::npos) return "";
    size_t end = s.find_last_not_of(" \t\r\n");
    return s.substr(start, end - start + 1);
}

void EnsureParentDir(const char* filepath) {
    std::string p(filepath);
    size_t slash = p.find_last_of('/');
    if (slash == std::string::npos) return;
    std::string dir = p.substr(0, slash);
    mkdir(dir.c_str(), 0775);
}

void WriteDefaultConfig(const char* path) {
    EnsureParentDir(path);
    FILE* fp = std::fopen(path, "w");
    if (!fp) {
        LOGW("Failed to create config at: %s", path);
        return;
    }

    std::fprintf(fp,
        "[DynamicShadowSA]\n"
        "# Aktifkan plugin (1 = ON, 0 = OFF)\n"
        "Enabled=1\n\n"
        "# Resolusi shadow map: 512 (ringan), 768, 1024 (standar), 2048 (berat)\n"
        "ShadowMapSize=1024\n\n"
        "# Jarak maksimal render dynamic shadow\n"
        "MaxDistance=45.0\n\n"
        "# Offset bias untuk mencegah garis-garis/acne pada bayangan\n"
        "Bias=0.0015\n\n"
        "# Kepekatan bayangan (0.1 sampai 1.0)\n"
        "Intensity=0.65\n\n"
        "# Batas jumlah entity/ped yang dihitung bayangannya per frame\n"
        "MaxEntities=32\n\n"
        "# Cascade shadow (0 = stabil/ringan, 1 = lebih tajam tapi berat)\n"
        "EnableCascade=0\n"
    );

    std::fclose(fp);
    LOGI("Default config created at: %s", path);
}

void ParseConfigFile(FILE* fp) {
    char line[256];
    while (std::fgets(line, sizeof(line), fp)) {
        std::string str = Trim(line);
        if (str.empty() || str[0] == '#' || str[0] == ';' || str[0] == '[') {
            continue;
        }

        size_t eq = str.find('=');
        if (eq == std::string::npos) continue;

        std::string key = Trim(str.substr(0, eq));
        std::string val = Trim(str.substr(eq + 1));

        if (key == "Enabled") {
            g_cfg.enabled = (std::atoi(val.c_str()) != 0);
        } else if (key == "ShadowMapSize") {
            int size = std::atoi(val.c_str());
            g_cfg.shadowMapSize = std::clamp(size, 256, 2048);
        } else if (key == "MaxDistance") {
            g_cfg.maxDistance = std::clamp(std::strtof(val.c_str(), nullptr), 10.0f, 150.0f);
        } else if (key == "Bias") {
            g_cfg.bias = std::clamp(std::strtof(val.c_str(), nullptr), 0.0001f, 0.05f);
        } else if (key == "Intensity") {
            g_cfg.intensity = std::clamp(std::strtof(val.c_str(), nullptr), 0.0f, 1.0f);
        } else if (key == "MaxEntities") {
            g_cfg.maxEntities = std::clamp(std::atoi(val.c_str()), 4, 128);
        } else if (key == "EnableCascade") {
            g_cfg.enableCascade = (std::atoi(val.c_str()) != 0);
        }
    }
}

void LoadOrCreateConfig() {
    for (const char* path : kConfigPaths) {
        FILE* fp = std::fopen(path, "r");
        if (fp) {
            ParseConfigFile(fp);
            std::fclose(fp);
            LOGI("Loaded config from: %s (size=%d, dist=%.1f, maxEnt=%d, intensity=%.2f)",
                 path, g_cfg.shadowMapSize, g_cfg.maxDistance, g_cfg.maxEntities, g_cfg.intensity);
            return;
        }
    }

    // Jika belum ada, buat file config default di lokasi pertama yang bisa ditulis
    for (const char* path : kConfigPaths) {
        EnsureParentDir(path);
        FILE* test = std::fopen(path, "w");
        if (test) {
            std::fclose(test);
            WriteDefaultConfig(path);
            return;
        }
    }

    LOGW("No writable path found for shadowsa.ini; using in-memory defaults.");
}

void ApplyBudgetClamp(int activeEntities) {
    if (!g_cfg.enabled) return;

    if (activeEntities > g_cfg.maxEntities) {
        g_cfg.shadowMapSize = std::min(g_cfg.shadowMapSize, 512);
        g_cfg.maxDistance = std::min(g_cfg.maxDistance, 30.0f);
    }
}

} // namespace

__attribute__((constructor))
void OnShadowLibLoaded() {
    LoadOrCreateConfig();
    LOGI("libshadowsa.so loaded (arm64-v8a). Enabled=%d", g_cfg.enabled ? 1 : 0);
}

extern "C" JNIEXPORT void JNICALL
Java_com_shadowsa_Bridge_updateBudget(JNIEnv*, jclass, jint activeEntities) {
    ApplyBudgetClamp(activeEntities);
}

extern "C" JNIEXPORT void JNICALL
Java_com_shadowsa_Bridge_reloadConfig(JNIEnv*, jclass) {
    LoadOrCreateConfig();
}
