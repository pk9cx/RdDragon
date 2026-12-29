#pragma once
#include <android/log.h>
#include <array>
#include <cstdint>
#include <cstdio>
#include <memory>
#include <string>
#include <string_view>
#include <sys/stat.h>
#include <unordered_map>
#include <vector>
#define INFO(...) __android_log_print(ANDROID_LOG_INFO, "RdDragon", __VA_ARGS__)
#define WARN(...) __android_log_print(ANDROID_LOG_WARN, "RdDragon", __VA_ARGS__)

namespace rddragon {
using std::string;
using std::string_view;
using Version = std::array<int, 3>;
constexpr char root[] = "/data/data/com.mojang.minecraftpe";
constexpr char suffix[] = ".material.bin";
constexpr int64_t maxMaterial = 128LL << 20;
using File = std::unique_ptr<FILE, decltype(&fclose)>;
struct Stamp {
    uint64_t dev = 0, inode = 0;
    int64_t size = 0, sec = 0, nano = 0;
    bool operator==(const Stamp &b) const {
        return dev == b.dev && inode == b.inode && size == b.size && sec == b.sec && nano == b.nano;
    }
};
Stamp stamp(const struct stat &st);
Stamp stamp(const string &path);
struct Material {
    string path;
    Stamp seen;
    enum State { fresh, ready, rejected } state = fresh;
    File adjusted{nullptr, fclose};
    bool logged = false;
    int fixes = 0;
    size_t bytes = 0;
    explicit Material(string p) : path(std::move(p)) {}
};
struct Index {
    std::unordered_map<string, std::vector<Material>> entries;
    string global;
    Stamp observed, selectionStamp;
    size_t hidden = 0;
};
struct State {
    Version game{};
    Index index;
    string viaFd;
    int64_t checkAfter = 0;
};
string lower(string value);
bool ends(string_view text, string_view tail);
Index scan(Version game);
bool changed(const Index &);
bool prepareAndroid(int fd, size_t size, int pack, int gameFd, string &out, string &err);
bool validate(Material &, int fd, const struct stat &, const string &key, string &error);
void beginStartupDelay();
void setupMenu();
} // namespace rddragon
