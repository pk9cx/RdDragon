// Bounded ZIP reader for stored and deflated entries. Never execute pack contents.
// Publish a new directory only after checking CRCs and Android materials.
#include "library.hpp"
#include <algorithm>
#include <cerrno>
#include <cstring>
#include <dirent.h>
#include <fcntl.h>
#include <unordered_set>
#include <unistd.h>
#include <zlib.h>
namespace rddragon {
namespace {
struct Entry {
    string name;
    uint32_t crc, packed, size, where;
    uint16_t method;
};
uint16_t word(const char *s) {
    uint16_t v;
    memcpy(&v, s, 2);
    return v;
}
uint32_t number(const char *s) {
    uint32_t v;
    memcpy(&v, s, 4);
    return v;
}
bool readBlock(FILE *f, uint64_t offset, char *out, size_t size) {
    return offset < (1ull << 31) && !fseek(f, long(offset), SEEK_SET) && fread(out, 1, size, f) == size;
}
bool safe(string &name) {
    std::replace(name.begin(), name.end(), '\\', '/');
    while (name.rfind("./", 0) == 0)
        name.erase(0, 2);
    if (name.empty() || name.size() > 1536 || name.find(':') != string::npos)
        return false;
    unsigned depth = 0;
    for (size_t i = 0; i < name.size();) {
        auto j = name.find('/', i);
        if (j == string::npos)
            j = name.size();
        auto part = name.substr(i, j - i);
        if (part.empty() || part.size() > 255 || part == "." || part == ".." || ++depth > 48)
            return false;
        for (unsigned char c : part)
            if (c < 32 || c == 127)
                return false;
        i = j + 1;
    }
    const auto lc = lower(name);
    for (auto s : {".so", ".dll", ".exe", ".sh", ".bash", ".desktop", ".bat", ".cmd", ".apk", ".dylib",
                   ".py", ".appimage"})
        if (ends(lc, s))
            return false;
    return true;
}
struct Zip {
    FILE *file;
    uint64_t end = 0;
    std::vector<Entry> items;
    string prefix;
    bool catalog(size_t size) {
        if (size < 22 || size > (1u << 30))
            return false;
        string tail(std::min(size, size_t(65557)), 0);
        if (!readBlock(file, size - tail.size(), tail.data(), tail.size()))
            return false;
        auto pos = tail.rfind("PK\005\006", tail.size() - 22);
        if (pos == string::npos)
            return false;
        auto e = tail.data() + pos;
        uint16_t total = word(e + 10);
        end = number(e + 16);
        if (number(e + 4) || word(e + 8) != total || total == 0 || total > 50000 ||
            end + number(e + 12) != size - tail.size() + pos || pos + 22 + word(e + 20) != tail.size())
            return false;
        uint64_t at = end, bytes = 0;
        std::unordered_set<string> names;
        int shallow = 99, count = 0;
        for (unsigned i = 0; i < total; i++) {
            char h[46];
            if (!readBlock(file, at, h, 46) || number(h) != 0x02014b50 || word(h + 8) & 1 || word(h + 34))
                return false;
            unsigned len = word(h + 28);
            if (len == 0 || len > 1536)
                return false;
            string path(len, 0);
            if (!readBlock(file, at + 46, path.data(), len))
                return false;
            at += 46 + len + word(h + 30) + word(h + 32);
            auto attrs = word(h + 40) & S_IFMT;
            if (at > size || (attrs && attrs != S_IFREG && attrs != S_IFDIR))
                return false;
            if (path == "./")
                continue;
            if (!safe(path))
                return false;
            if (path.back() == '/' || path.rfind("__MACOSX/", 0) == 0 || ends(path, ".DS_Store"))
                continue;
            Entry a{path, number(h + 16), number(h + 20), number(h + 24), number(h + 42), word(h + 10)};
            bytes += a.size;
            if (!names.insert(lower(path)).second || (a.method != 0 && a.method != 8) || a.where >= end ||
                a.size > (256u << 20) || bytes > (1ull << 30))
                return false;
            if (path == "manifest.json" || ends(path, "/manifest.json")) {
                if (a.size > (2u << 20))
                    return false;
                int level = std::count(path.begin(), path.end(), '/');
                if (level < shallow) {
                    prefix = path.substr(0, path.size() - strlen("manifest.json"));
                    shallow = level;
                    count = 1;
                } else if (level == shallow)
                    ++count;
            }
            items.push_back(std::move(a));
        }
        return at == size - tail.size() + pos && count == 1;
    }
    bool unpack(const Entry &a, FILE *out) {
        char h[30];
        if (!readBlock(file, a.where, h, 30) || number(h) != 0x04034b50 || word(h + 6) & 1 ||
            word(h + 8) != a.method)
            return false;
        uint64_t start = uint64_t(a.where) + 30 + word(h + 26) + word(h + 28);
        if (start + a.packed > end || fseek(file, long(start), SEEK_SET))
            return false;
        std::vector<unsigned char> in(65536), buf(65536);
        uint32_t left = a.packed, crc = 0, done = 0;
        auto write = [&](unsigned char *p, size_t n) {
            if (n > a.size - done || fwrite(p, 1, n, out) != n)
                return false;
            done += n;
            crc = crc32(crc, p, n);
            return true;
        };
        z_stream z{};
        if (a.method == 8 && inflateInit2(&z, -MAX_WBITS) != Z_OK)
            return false;
        bool ok = true;
        int status = Z_OK;
        for (;;) {
            if (!z.avail_in && left) {
                auto n = std::min<size_t>(in.size(), left);
                if (fread(in.data(), 1, n, file) != n) {
                    ok = false;
                    break;
                }
                left -= n;
                z.next_in = in.data();
                z.avail_in = n;
            }
            if (!a.method) {
                if (!z.avail_in)
                    break;
                if (!write(in.data(), z.avail_in)) {
                    ok = false;
                    break;
                }
                z.avail_in = 0;
                continue;
            }
            z.next_out = buf.data();
            z.avail_out = buf.size();
            status = inflate(&z, Z_NO_FLUSH);
            if ((status != Z_OK && status != Z_STREAM_END) ||
                !write(buf.data(), buf.size() - z.avail_out)) {
                ok = false;
                break;
            }
            if (status == Z_STREAM_END)
                break;
        }
        if (a.method)
            inflateEnd(&z);
        return ok && !left && !z.avail_in && done == a.size && crc == a.crc;
    }
};
struct Stage {
    string path;
    std::vector<string> files, dirs;
    ~Stage() {
        for (auto &p : files)
            unlink(p.c_str());
        for (auto it = dirs.rbegin(); it != dirs.rend(); ++it)
            rmdir(it->c_str());
    }
    bool create(const string &name) {
        for (auto p = name.find('/', path.size() + 1); p != string::npos; p = name.find('/', p + 1)) {
            auto dir = name.substr(0, p);
            struct stat st{};
            if (!mkdir(dir.c_str(), 0700))
                dirs.push_back(dir);
            else if (errno != EEXIST || lstat(dir.c_str(), &st) || !S_ISDIR(st.st_mode))
                return false;
        }
        return true;
    }
};
} // namespace
string importPack(const string &path, string &id) {
    const auto info = stamp(path);
    if (!info.inode || info.size <= 0)
        return "File unavailable.";
    File f(fopen(path.c_str(), "rb"), fclose);
    if (!f)
        return "Could not open the pack.";
    Zip zip{f.get(), 0, {}, {}};
    if (!zip.catalog(info.size))
        return "Invalid or unsafe ZIP. The archive must contain exactly one manifest.";
    const auto &parent = storage().directory;
    Stage stage{parent + "/import-" + std::to_string(getpid()), {}, {}};
    if (!makeDir(parent) || mkdir(stage.path.c_str(), 0700))
        return "Could not create the import folder.";
    stage.dirs.push_back(stage.path);
    for (auto &a : zip.items) {
        if (a.name.rfind(zip.prefix, 0) != 0)
            continue;
        auto name = stage.path + "/" + a.name.substr(zip.prefix.size());
        if (!stage.create(name))
            return "Invalid folder structure.";
        File dest(fopen(name.c_str(), "wx"), fclose);
        if (!dest)
            return "Could not extract the pack.";
        stage.files.push_back(name);
        if (!zip.unpack(a, dest.get()) || fclose(dest.release()))
            return "The pack is damaged or could not be fully written.";
    }
    if (!(stamp(path) == info))
        return "The pack changed while RdDragon was reading it.";
    auto result = publishPack(stage.path, id);
    if (result.empty()) {
        stage.files.clear();
        stage.dirs.clear();
    }
    return result;
}
} // namespace rddragon
