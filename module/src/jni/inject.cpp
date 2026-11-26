#include "inject.h"

#include <dlfcn.h>
#include <fcntl.h>
#include <sys/stat.h>
#include <sys/xattr.h>
#include <unistd.h>

#include <cerrno>
#include <chrono>
#include <cinttypes>
#include <cstddef>
#include <cstring>
#include <fstream>
#include <optional>
#include <sstream>
#include <string>
#include <thread>
#include <vector>

#include "config.h"
#include "log.h"
#include "child_gating.h"
#include "xdl.h"
#include "remapper.h"

static std::string get_process_name() {
    std::ifstream file("/proc/self/cmdline");
    std::stringstream buffer;
    buffer << file.rdbuf();
    return buffer.str();
}

static void wait_for_init(std::string const &app_name) {
    LOGI("Wait for process to complete init");

    while (get_process_name().find(app_name) == std::string::npos) {
        std::this_thread::sleep_for(std::chrono::milliseconds(10));
    }

    // Additional tolerance for the init to complete after process rename.
    std::this_thread::sleep_for(std::chrono::milliseconds(100));

    LOGI("Process init completed");
}

static void delay_start_up(uint64_t start_up_delay_ms) {
    if (start_up_delay_ms <= 0) {
        return;
    }

    LOGI("Waiting for configured start up delay %" PRIu64 "ms", start_up_delay_ms);

    int countdown = 0;
    uint64_t delay = start_up_delay_ms;

    for (int i = 0; i < 10 && delay > 1000; i++) {
        delay -= 1000;
        countdown++;
    }

    std::this_thread::sleep_for(std::chrono::milliseconds(delay));

    for (int i = countdown; i > 0; i--) {
        LOGI("Injecting libs in %d seconds", i);
        std::this_thread::sleep_for(std::chrono::seconds(1));
    }
}

static bool copy_file(const char *src, const char *dst) {
    int in_fd = open(src, O_RDONLY | O_CLOEXEC);
    if (in_fd < 0) {
        LOGE("stage: open src failed: %s", src);
        return false;
    }

    int out_fd = open(dst, O_WRONLY | O_CREAT | O_TRUNC | O_CLOEXEC, 0700);
    if (out_fd < 0) {
        LOGE("stage: open dst failed: %s", dst);
        close(in_fd);
        return false;
    }

    char buf[65536];
    ssize_t n;
    while ((n = read(in_fd, buf, sizeof(buf))) > 0) {
        if (write(out_fd, buf, static_cast<size_t>(n)) != n) {
            LOGE("stage: write failed for %s", dst);
            close(in_fd);
            close(out_fd);
            return false;
        }
    }

    close(in_fd);
    close(out_fd);
    return true;
}

static std::optional<target_config> pending_cfg;

static std::string basename_of(const std::string &path) {
    auto slash = path.rfind('/');
    return slash == std::string::npos ? path : path.substr(slash + 1);
}

static std::string config_beside(const std::string &lib_path) {
    std::string cfg = lib_path;
    auto dot = cfg.rfind(".so");
    if (dot != std::string::npos) {
        cfg.insert(dot, ".config");
    } else {
        cfg += ".config.so";
    }
    return cfg;
}

static std::string module_runtime_dir() {
    Dl_info info{};
    if (dladdr(reinterpret_cast<void *>(module_runtime_dir), &info) == 0 || info.dli_fname == nullptr) {
        return "";
    }

    // Loaded from <module>/zygisk/<abi>.so.
    std::string path(info.dli_fname);
    for (int i = 0; i < 2; i++) {
        auto slash = path.rfind('/');
        if (slash == std::string::npos || slash == 0) {
            return "";
        }
        path.erase(slash);
    }
    return path + "/runtime";
}

static void label_app_file(const char *path) {
    // The file is created before the app uid is applied. Give it the app data label
    // so the specialized process can read and execute it.
    static const char ctx[] = "u:object_r:app_data_file:s0";
    if (setxattr(path, "security.selinux", ctx, sizeof(ctx), 0) != 0) {
        LOGW("setxattr %s failed: %s", path, strerror(errno));
    }
}

static bool stage_file(const std::string &src, const std::string &dst, uid_t uid, gid_t gid) {
    if (!copy_file(src.c_str(), dst.c_str())) {
        return false;
    }
    if (chown(dst.c_str(), uid, gid) != 0) {
        LOGW("chown %s failed: %s", dst.c_str(), strerror(errno));
    }
    chmod(dst.c_str(), 0644);
    label_app_file(dst.c_str());
    return true;
}

static std::string stage_library(const std::string &src, const std::string &cache, const std::string &dest_name, uid_t uid, gid_t gid) {
    std::string dst = cache + "/" + dest_name;
    LOGI("Staging %s -> %s", src.c_str(), dst.c_str());
    if (!stage_file(src, dst, uid, gid)) {
        return src;
    }

    std::string src_cfg = config_beside(src);
    if (access(src_cfg.c_str(), R_OK) == 0) {
        stage_file(src_cfg, config_beside(dst), uid, gid);
    }
    return dst;
}

static void unlink_staged(const std::string &staged_lib_path) {
    unlink(staged_lib_path.c_str());

    std::string cfg = staged_lib_path;
    size_t dot = cfg.rfind(".so");
    if (dot != std::string::npos) cfg.insert(dot, ".config");
    unlink(cfg.c_str());

    size_t slash = staged_lib_path.rfind('/');
    if (slash != std::string::npos) {
        rmdir(staged_lib_path.substr(0, slash).c_str());
    }

    LOGI("Staged files removed");
}

static void remap_injector() {
    Dl_info info{};
    if (dladdr(reinterpret_cast<void *>(remap_injector), &info) == 0 || info.dli_fname == nullptr) {
        return;
    }
    LOGI("Remapping injector %s", info.dli_fname);
    remap_lib(info.dli_fname);
}

void inject_lib(std::string const &lib_path, std::string const &logContext, bool remap_now) {
    void *handle = xdl_open(lib_path.c_str(), XDL_TRY_FORCE_LOAD);
    if (handle) {
        LOGI("%sInjected %s with handle %p", logContext.c_str(), lib_path.c_str(), handle);
        if (remap_now) {
            remap_lib(lib_path);
        }
        return;
    }

    auto xdl_err = dlerror();
    handle = dlopen(lib_path.c_str(), RTLD_NOW);
    if (handle) {
        LOGI("%sInjected %s with handle %p (dlopen fallback)", logContext.c_str(), lib_path.c_str(), handle);
        if (remap_now) {
            remap_lib(lib_path);
        }
        return;
    }

    LOGE("%sFailed to inject %s (xdl_open): %s", logContext.c_str(), lib_path.c_str(), xdl_err);
    LOGE("%sFailed to inject %s (dlopen): %s",   logContext.c_str(), lib_path.c_str(), dlerror());
}

static void inject_libs(target_config const &cfg, pid_t pid) {
    wait_for_init(cfg.app_name);

    if (cfg.child_gating.enabled) {
        enable_child_gating(cfg.child_gating);
    }

    delay_start_up(cfg.start_up_delay_ms);

    std::vector<std::string> loaded;

    for (auto const &lib_path : cfg.injected_libraries) {
        LOGI("Injecting %s", lib_path.c_str());
        inject_lib(lib_path, "", false);
        loaded.push_back(lib_path);
    }

    // Let constructors (gadget listen thread, JS engine) finish before rewriting
    // file-backed mappings. Remapping .text while the gadget is still starting
    // has historically crashed Frida.
    std::this_thread::sleep_for(std::chrono::milliseconds(500));

    for (auto const &path : loaded) {
        remap_lib(path);
        if (path.find("/.cache/") != std::string::npos) {
            unlink_staged(path);
        }
    }

    if (cfg.remap_injector) {
        LOGI("Remap injector enabled for PID %d (userspace maps hide; no kernel driver)", pid);
        remap_injector();
    }
}

void prepare_injection(std::string const &app_name, std::string const &app_data_dir, int uid, int gid) {
    pending_cfg.reset();

    std::string runtime = module_runtime_dir();
    if (runtime.empty()) {
        LOGE("Cannot resolve module runtime directory");
        return;
    }

    auto cfg = load_config(runtime, app_name);
    if (!cfg.has_value()) {
        return;
    }
    if (!cfg->enabled) {
        LOGI("Injection disabled for %s", app_name.c_str());
        return;
    }

    std::string cache = app_data_dir + "/.cache";
    if (mkdir(cache.c_str(), 0700) != 0 && errno != EEXIST) {
        LOGW("mkdir %s failed: %s", cache.c_str(), strerror(errno));
    }
    chown(cache.c_str(), static_cast<uid_t>(uid), static_cast<gid_t>(gid));
    chmod(cache.c_str(), 0700);
    label_app_file(cache.c_str());

    auto owner = static_cast<uid_t>(uid);
    auto group = static_cast<gid_t>(gid);
    for (auto &lib : cfg->injected_libraries) {
        lib = stage_library(lib, cache, basename_of(lib), owner, group);
    }
    for (auto &lib : cfg->child_gating.injected_libraries) {
        std::string name = basename_of(lib);
        auto dot = name.rfind(".so");
        if (dot != std::string::npos) {
            name.insert(dot, ".child");
        } else {
            name += ".child";
        }
        lib = stage_library(lib, cache, name, owner, group);
    }

    pending_cfg = std::move(*cfg);
}

bool start_injection() {
    if (!pending_cfg.has_value()) {
        return false;
    }

    auto cfg = std::move(*pending_cfg);
    pending_cfg.reset();

    pid_t pid = getpid();
    LOGI("App detected: %s", cfg.app_name.c_str());
    LOGI("PID: %d", pid);

    std::thread inject_thread(inject_libs, cfg, pid);
    inject_thread.detach();
    return true;
}
