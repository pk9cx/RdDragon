#include "library.hpp"
#include "rddragon.hpp"
#include <android/asset_manager.h>
#include <cstring>
#include <ctime>
#include <dirent.h>
#include <dlfcn.h>
#include <fcntl.h>
#include <mutex>
#include <unistd.h>

namespace rddragon {
namespace {
std::mutex mutex;
State state;
bool conflict = false;
// FakeAssetManager accepts paths relative to assets. The client maps
// "." to the same directory. Always use a verified local descriptor
// as the destination, never a path supplied by a pack.
string descriptorRoute() {
    DIR *dir = opendir(".");
    if (!dir)
        return {};
    char route[64], actual[4096];
    snprintf(route, sizeof(route), "/proc/self/fd/%d", dirfd(dir));
    auto n = readlink(route, actual, sizeof(actual));
    closedir(dir);
    if (n <= 0 || n >= ssize_t(sizeof(actual)) || actual[0] != '/')
        return {};
    string out;
    for (ssize_t i = 0; i + 1 < n; ++i)
        if (actual[i] == '/' && actual[i + 1] != '/')
            out += "../";
    return out + "proc/self/fd/";
}
void rebuild() {
    state.index = scan(state.game);
    state.checkAfter = 0;
}
string_view trimKey(const char *name) {
    if (!name)
        return {};
    // The common texture, audio and UI path avoids allocations and locking.
    const char *p = name;
    while (p[0] == '.' && p[1] == '/')
        p += 2;
    if (p[0] == 'a' && !strncmp(p, "assets/", 7))
        p += 7;
    if (p[0] != 'r' || strncmp(p, "renderer/materials/", 19))
        return {};
    string_view file(p + 19);
    if (file.size() > 255 || file.size() <= sizeof(suffix) - 1 || !ends(file, suffix) || file[0] == '.' ||
        file.find_first_of("/\\") != string_view::npos)
        return {};
    return file;
}
struct Fd {
    int value = -1;
    ~Fd() {
        if (value >= 0)
            close(value);
    }
};
void reject(const string &key, Material &m, const string &why) {
    if (m.state != Material::rejected)
        WARN("%s / %s. Trying a fallback.", key.c_str(), why.c_str());
    m.state = Material::rejected;
}
int selectFd(const string &key, string &path, off_t &expected) {
    std::lock_guard<std::mutex> guard(mutex);
    if (state.viaFd.empty())
        return -1;
    timespec now{};
    clock_gettime(CLOCK_MONOTONIC, &now);
    if (now.tv_sec >= state.checkAfter) {
        if (changed(state.index))
            rebuild();
        state.checkAfter = now.tv_sec + 1;
    }
    auto &idx = state.index;
    auto pos = idx.entries.find(lower(key));
    if (pos == idx.entries.end())
        return -1;
    for (auto &m : pos->second) {
        auto current = stamp(m.path);
        if (!current.inode) {
            reject(key, m, "missing file");
            m.seen = {};
            continue;
        }
        if (!(current == m.seen)) {
            m.adjusted.reset();
            m.fixes = 0;
            m.logged = false;
            m.seen = current;
            m.state = Material::fresh;
        }
        if (m.state == Material::rejected)
            continue;
        Fd raw{open(m.path.c_str(), O_RDONLY | O_CLOEXEC | O_NONBLOCK)};
        struct stat st{};
        if (raw.value < 0 || fstat(raw.value, &st) || !(stamp(st) == m.seen) || !S_ISREG(st.st_mode)) {
            reject(key, m, "could not open file");
            continue;
        }
        if (m.state == Material::fresh) {
            string err;
            if (!validate(m, raw.value, st, key, err)) {
                reject(key, m, err);
                continue;
            }
            m.state = Material::ready;
            if (m.bytes != size_t(st.st_size)) {
                INFO("Android 26.2: %s, %zu -> %zu bytes", key.c_str(), size_t(st.st_size), m.bytes);
            }
            if (m.fixes) {
                INFO("GLES compatibility: %s, changes: %d", key.c_str(), m.fixes);
            }
        }
        int fd = m.adjusted ? dup(fileno(m.adjusted.get())) : raw.value;
        if (fd < 0)
            continue;
        if (!m.adjusted)
            raw.value = -1;
        expected = m.bytes;
        path = state.viaFd + std::to_string(fd);
        if (!m.logged)
            INFO("Material %s <- %s", key.c_str(), m.path.c_str());
        m.logged = true;
        return fd;
    }
    return -1;
}
AAsset *openAsset(AAssetManager *manager, const char *name, int mode) {
    auto file = trimKey(name);
    if (!file.empty() && manager) {
        string route;
        off_t expected = 0;
        Fd fd{selectFd(string(file), route, expected)};
        if (fd.value >= 0) {
            // The launcher owns the AAsset lifetime. Read media outside
            // the critical section so concurrent reads can proceed.
            AAsset *asset = AAssetManager_open(manager, route.c_str(), mode);
            if (asset && AAsset_getLength64(asset) == expected)
                return asset;
            if (asset)
                AAsset_close(asset);
            WARN("Could not open material. Using original: %s", name);
        }
    }
    return AAssetManager_open(manager, name, mode);
}
} // namespace

void start() {
    beginStartupDelay();
    if (stamp(string(root) + "/mods/libLumeRD.so").inode ||
        stamp(string(root) + "/mods/libLunar.so").inode) {
        conflict = true;
        WARN("Move libLumeRD.so and libLunar.so out of this profile before loading RdDragon.");
        return;
    }
    void *api = dlopen("libmcpelauncher_mod.so", RTLD_NOW);
    auto reg = api ? reinterpret_cast<RegisterHook>(dlsym(api, "mcpelauncher_preinithook")) : nullptr;
    if (!reg) {
        WARN("Missing mod API. Keeping original materials.");
        return;
    }
    auto part = [api](const char *key) {
        auto value = static_cast<const int *>(dlsym(api, key));
        return value ? *value : 0;
    };
    state.game = {part("mcpelauncher_package_version_major"), part("mcpelauncher_package_version_minor"),
                  part("mcpelauncher_package_version_patch")};
    INFO("RdDragon " RDDRAGON_VERSION " | Android x86_64 | game %d.%d.%d", state.game[0], state.game[1],
         state.game[2]);
    commitAtStart(state.game);
    state.viaFd = descriptorRoute();
    if (state.viaFd.empty()) {
        WARN("Assets directory unavailable. Keeping original materials.");
        return;
    }
    rebuild();
    reg("AAssetManager_open", reinterpret_cast<void *>(&openAsset), nullptr);
    if (state.game[0] == 1 && state.game[1] == 26)
        observeGameActivity(reg);
}
} // namespace rddragon

extern "C" __attribute__((visibility("default"))) void mod_preinit() {
    rddragon::start();
}
extern "C" __attribute__((visibility("default"))) void mod_init() {
    if (!rddragon::conflict)
        rddragon::setupMenu();
}
