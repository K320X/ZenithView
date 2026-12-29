#include "dynload.h"

#include <cstdlib>
#include <dlfcn.h>
#include <filesystem>
#include <mutex>

// libva (hardware decoding on Intel and AMD) has to understand the graphics driver that is installed, so the copy to
// use is the distribution's. The one in lib/va is only for systems without it. Once loaded, libmpv and FFmpeg use it.
static void LoadVa() {
    static std::once_flag once;
    std::call_once(once, [] {
        std::error_code ec;
        const std::string own = std::filesystem::read_symlink("/proc/self/exe", ec).parent_path().string() + "/lib/va/";
        for (const char* so : { "libva.so.2", "libva-drm.so.2" }) {
            if (dlopen(so, RTLD_NOW | RTLD_LOCAL)) continue;
            // It was built on Ubuntu: tell it where the other distributions keep the drivers
            setenv("LIBVA_DRIVERS_PATH", "/usr/lib/x86_64-linux-gnu/dri:/usr/lib64/dri-nonfree:/usr/lib64/dri-freeworld:"
                                         "/usr/lib64/dri:/usr/lib/dri:/usr/local/lib/dri:/run/opengl-driver/lib/dri", 0);
            dlopen((own + so).c_str(), RTLD_NOW | RTLD_LOCAL);
        }
    });
}

// ------------------------------------------------------------------------------------------------ libmpv
namespace mpvf {
#define X(fn) decltype(&::fn) fn = nullptr;
PACHIRI_MPV_FUNCS(X)
#undef X

bool Load(std::string& error) {
    static std::once_flag once;
    static bool ok = false;
    static std::string err;
    std::call_once(once, [] {
        LoadVa();
        // libmpv.so.2 for the client API 2.x the program was built with
        std::string name = "libmpv.so." + std::to_string(MPV_CLIENT_API_VERSION >> 16);
        void* h = dlopen(name.c_str(), RTLD_NOW | RTLD_LOCAL);
        if (!h) {
            err = "Para ver vídeos hace falta libmpv (el paquete «mpv» o «libmpv» de tu distribución)";
            return;
        }
#define X(fn) fn = reinterpret_cast<decltype(fn)>(dlsym(h, #fn)); if (!fn) { err = "Esta versión de libmpv es demasiado antigua"; return; }
        PACHIRI_MPV_FUNCS(X)
#undef X
        ok = true;
    });
    if (!ok) error = err;
    return ok;
}
} // namespace mpvf

// ------------------------------------------------------------------------------------------------ FFmpeg
namespace ff {
#define X(lib, fn) decltype(&::fn) fn = nullptr;
PACHIRI_FF_FUNCS(X)
#undef X

bool Load() {
    static std::once_flag once;
    static bool ok = false;
    std::call_once(once, [] {
        auto open = [](const char* base, int major) {
            std::string name = std::string(base) + ".so." + std::to_string(major);
            return dlopen(name.c_str(), RTLD_NOW | RTLD_LOCAL);
        };
        LoadVa();
        void* avutil = open("libavutil", LIBAVUTIL_VERSION_MAJOR);
        void* swscale = open("libswscale", LIBSWSCALE_VERSION_MAJOR);
        void* avcodec = open("libavcodec", LIBAVCODEC_VERSION_MAJOR);
        void* avformat = open("libavformat", LIBAVFORMAT_VERSION_MAJOR);
        if (!avutil || !swscale || !avcodec || !avformat) return;
#define X(lib, fn) fn = reinterpret_cast<decltype(fn)>(dlsym(lib, #fn)); if (!fn) return;
        PACHIRI_FF_FUNCS(X)
#undef X
        av_log_set_level(AV_LOG_ERROR); // keep the terminal quiet ("[h264] ..." messages)
        ok = true;
    });
    return ok;
}
} // namespace ff
