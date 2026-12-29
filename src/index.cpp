#include <cctype>
#include "library.hpp"
#include <cerrno>
#include "rddragon.hpp"
#include <algorithm>
#include <cstring>
#include <dirent.h>
#include <fcntl.h>
#include <unistd.h>
#include <yyjson.h>

namespace rddragon {
string lower(string s) {
    for (char &ch : s)
        if (ch >= 'A' && ch <= 'Z')
            ch += 'a' - 'A';
    return s;
}
bool ends(string_view s, string_view tail) {
    return s.size() >= tail.size() && s.substr(s.size() - tail.size()) == tail;
}
Stamp stamp(const struct stat &st) {
    return {st.st_dev, st.st_ino, st.st_size, st.st_mtim.tv_sec, st.st_mtim.tv_nsec};
}
Stamp stamp(const string &path) {
    struct stat st{};
    if (!path.empty() && !lstat(path.c_str(), &st) && S_ISREG(st.st_mode))
        return stamp(st);
    return {};
}
namespace {
constexpr size_t maxFiles = 4096, maxPacks = 1024;
using Json = yyjson_val;
struct Document {
    yyjson_doc *doc = nullptr;
    explicit Document(const string &path) {
        const auto s = stamp(path);
        if (s.size <= 0 || s.size > (2 << 20))
            return;
        File f(fopen(path.c_str(), "rb"), fclose);
        if (!f)
            return;
        string buf(s.size, '\0');
        if (fread(buf.data(), 1, buf.size(), f.get()) != buf.size())
            return;
        size_t skip = (buf.compare(0, 3, "\xef\xbb\xbf") == 0) ? 3 : 0;
        doc = yyjson_read(buf.data() + skip, buf.size() - skip,
                          YYJSON_READ_ALLOW_COMMENTS | YYJSON_READ_ALLOW_TRAILING_COMMAS);
    }
    Document(const Document &) = delete;
    Json *get() const { return yyjson_doc_get_root(doc); }
    ~Document() { yyjson_doc_free(doc); }
};
Json *field(Json *obj, const char *name) {
    return yyjson_obj_get(obj, name);
}
string str(Json *v) {
    auto s = yyjson_get_str(v);
    if (!s || yyjson_get_len(v) > 1024 || strlen(s) != yyjson_get_len(v))
        return {};
    return s;
}
Version version(Json *v) {
    Version result{};
    if (yyjson_is_arr(v)) {
        for (unsigned i = 0; i < 3; i++) {
            auto n = yyjson_get_int(yyjson_arr_get(v, i));
            if (n < 0 || n > 1000000)
                return {};
            result[i] = n;
        }
    } else {
        auto text = str(v);
        int i = 0;
        for (auto c : text) {
            if (c == '.' && i < 2) {
                ++i;
                continue;
            }
            if (c < '0' || c > '9' || result[i] > 100000)
                break;
            result[i] = result[i] * 10 + (c - '0');
        }
    }
    return result;
}
bool safeName(const string &s) {
    return !s.empty() && s.size() <= 255 && s[0] != '.' && s.find_first_of("/\\") == string::npos;
}
bool isDir(const string &path) {
    struct stat st{};
    return !lstat(path.c_str(), &st) && S_ISDIR(st.st_mode);
}
std::vector<string> children(const string &parent, bool folders) {
    std::vector<string> result;
    if (!isDir(parent))
        return result;
    DIR *dir = opendir(parent.c_str());
    if (!dir)
        return result;
    while (auto ent = readdir(dir)) {
        if (result.size() >= maxFiles)
            break;
        string s = ent->d_name;
        if (!safeName(s))
            continue;
        if (folders) {
            if (ent->d_type != DT_DIR && ent->d_type != DT_UNKNOWN)
                continue;
            if (isDir(parent + "/" + s))
                result.push_back(s);
        } else if (ends(lower(s), suffix) && stamp(parent + "/" + s).size > 0) {
            result.push_back(s);
        }
    }
    closedir(dir);
    std::sort(result.begin(), result.end());
    return result;
}
string directory(const string &base, const string &name) {
    if (base.empty() || !safeName(name))
        return {};
    string normal = base + "/" + name;
    if (isDir(normal))
        return normal;
    for (auto &child : children(base, true))
        if (lower(child) == lower(name))
            return base + "/" + child;
    return {};
}
struct Pack {
    string path, uuid, name;
    Version version{}, minimum{};
    std::vector<std::pair<string, string>> variants;
    bool pbr = false;
};
struct Active {
    string id, variant;
    Version version{};
    int variantIndex = -1;
};
bool loadManifest(const string &path, Pack &pack) {
    Document d(path + "/manifest.json");
    auto h = field(d.get(), "header");
    pack.uuid = lower(str(field(h, "uuid")));
    if (pack.uuid.empty())
        return false;
    pack.path = path;
    pack.name = str(field(h, "name"));
    // Launcher labels use plain text without in-game color codes.
    size_t pos = 0;
    while ((pos = pack.name.find("§", pos)) != string::npos) {
        if (pos + 2 < pack.name.size() && static_cast<unsigned char>(pack.name[pos + 2]) < 128)
            pack.name.erase(pos, 3);
        else
            pos += 2;
    }
    pack.version = version(field(h, "version"));
    pack.minimum = version(field(h, "min_engine_version"));
    size_t i, n;
    Json *elem;
    yyjson_arr_foreach(field(d.get(), "subpacks"), i, n, elem) {
        if (i >= 256)
            break;
        auto folder = str(field(elem, "folder_name"));
        if (safeName(folder))
            pack.variants.emplace_back(folder, str(field(elem, "name")));
    }
    yyjson_arr_foreach(field(d.get(), "capabilities"), i, n, elem) if (lower(str(elem)) == "pbr") pack.pbr =
        true;
    return true;
}
std::vector<Active> readActive(Index &idx) {
    std::vector<Active> list;
    if (!idx.observed.inode)
        return list;
    Document d(idx.global);
    auto arr = d.get();
    if (!yyjson_is_arr(arr)) {
        WARN("Invalid global_resource_packs.json");
        return list;
    }
    size_t i, n;
    Json *entry;
    yyjson_arr_foreach(arr, i, n, entry) {
        if (list.size() >= maxPacks)
            break;
        Active a;
        a.id = lower(str(field(entry, "pack_id")));
        if (a.id.empty())
            a.id = lower(str(field(entry, "uuid")));
        if (a.id.empty())
            continue;
        a.version = version(field(entry, "version"));
        auto sub = field(entry, "subpack");
        if (!sub)
            sub = field(entry, "subpack_name");
        a.variant = str(sub);
        if (yyjson_is_int(sub))
            a.variantIndex = yyjson_get_int(sub);
        else if (yyjson_is_obj(sub))
            a.variant = str(field(sub, "folder_name"));
        list.push_back(std::move(a));
    }
    return list;
}
std::vector<Pack> installed(const string &mojang) {
    std::vector<Pack> out;
    auto add = [&](const string &dir) {
        Pack p;
        if (!loadManifest(dir, p))
            return false;
        out.push_back(std::move(p));
        return true;
    };
    for (auto dir : {"/development_resource_packs", "/resource_packs"}) {
        string path = mojang + dir;
        for (auto &name : children(path, true)) {
            if (out.size() >= maxPacks)
                break;
            auto base = path + "/" + name;
            if (add(base))
                continue;
            for (auto &sub : children(base, true)) {
                if (out.size() >= maxPacks)
                    break;
                add(base + "/" + sub);
            }
        }
    }
    return out;
}
size_t addDir(Index &idx, const string &path) {
    size_t added = 0;
    if (path.empty())
        return 0;
    for (auto &name : children(path, false)) {
        if (idx.entries.size() >= maxFiles)
            break;
        auto &choices = idx.entries[lower(name)];
        if (!choices.empty())
            ++idx.hidden;
        if (choices.size() < 32) {
            choices.emplace_back(path + "/" + name);
            ++added;
        }
    }
    return added;
}
size_t addLayer(Index &idx, const string &base) {
    if (base.empty())
        return 0;
    size_t added = addDir(idx, directory(directory(base, "renderer"), "materials"));
    auto assets = directory(base, "assets");
    added += addDir(idx, directory(directory(assets, "renderer"), "materials"));
    added += addDir(idx, directory(base, "materials"));
    added += addDir(idx, base);
    return added;
}
string variantFolder(const Active &a, const Pack &pack) {
    if (a.variantIndex >= 0 && size_t(a.variantIndex) < pack.variants.size())
        return pack.variants[a.variantIndex].first;
    if (a.variant.empty())
        return "default";
    for (auto &pair : pack.variants)
        if (lower(pair.first) == lower(a.variant) || pair.second == a.variant)
            return pair.first;
    return safeName(a.variant) ? a.variant : string{};
}
// The game records one variant per pack.
// Lume combinations override only the specified materials.
const string selectionFile = string(root) + "/lume-rd/selecionado.json";
size_t addSelected(Index &idx, Json *selection, const Pack &pack, const string &variant) {
    Json *plan = field(selection, "materiais");
    if (str(field(plan, "pack_id")) != pack.uuid || version(field(plan, "version")) != pack.version ||
        str(field(plan, "subpack")) != variant)
        return 0;
    size_t i, n, added = 0;
    Json *item;
    yyjson_arr_foreach(field(plan, "itens"), i, n, item) {
        if (i >= 32)
            break;
        const auto target = str(field(item, "nome"));
        const auto sub = str(field(item, "variante"));
        if (!safeName(target) || !safeName(sub) || sub == variant ||
            std::none_of(pack.variants.begin(), pack.variants.end(),
                         [&](const auto &p) { return p.first == sub; }))
            continue;
        const auto folder = directory(directory(pack.path, "subpacks"), sub);
        const auto base = directory(directory(folder, "renderer"), "materials");
        const string file = target + suffix;
        if (base.empty() || stamp(base + "/" + file).size <= 0) {
            WARN("Missing fallback material: %.60s / %.60s", sub.c_str(), target.c_str());
            continue;
        }
        if (idx.entries.size() >= maxFiles)
            break;
        auto &choices = idx.entries[lower(file)];
        if (choices.size() >= 32)
            continue;
        if (!choices.empty())
            ++idx.hidden;
        choices.emplace_back(base + "/" + file);
        ++added;
        string detail = target.substr(0, 42) + " from " + sub.substr(0, 44);
        INFO("Combination: %s", detail.c_str());
    }
    return added;
}
string findGlobal() {
    const string primary = string(root) + "/games/com.mojang/minecraftpe/global_resource_packs.json";
    if (stamp(primary).inode)
        return primary;
    const string alt = string(root) + "/files/games/com.mojang/minecraftpe/global_resource_packs.json";
    return stamp(alt).inode ? alt : primary;
}
} // namespace
bool changed(const Index &idx) {
    string path = findGlobal();
    return path != idx.global || !(stamp(path) == idx.observed) ||
           !(stamp(selectionFile) == idx.selectionStamp);
}
Index scan(Version game) {
    Index idx;
    idx.global = findGlobal();
    idx.observed = stamp(idx.global);
    idx.selectionStamp = stamp(selectionFile);
    auto active = readActive(idx);
    if (!active.empty()) {
        Document selection(selectionFile);
        auto packs = installed(idx.global.substr(0, idx.global.rfind("/minecraftpe/")));
        for (auto &a : active) {
            const Pack *candidate = nullptr;
            for (auto &p : packs) {
                if (p.uuid != a.id)
                    continue;
                if (a.version != Version{} && a.version != p.version)
                    continue;
                if (!candidate || candidate->version < p.version)
                    candidate = &p;
            }
            if (!candidate)
                continue;
            auto &p = *candidate;
            if (game != Version{} && game < p.minimum) {
                WARN("Game version too old for %.72s", p.name.c_str());
                continue;
            }
            auto variant = variantFolder(a, p);
            auto sub = directory(directory(p.path, "subpacks"), variant);
            if (sub.empty() && !a.variant.empty() && lower(variant) != "default")
                WARN("Variant %.60s not found. Using the base pack.", a.variant.c_str());
            size_t n = addSelected(idx, selection.get(), p, variant);
            n += addLayer(idx, sub);
            n += addLayer(idx, p.path);
            string details = p.name.substr(0, 72);
            if (!sub.empty())
                details += " / " + variant.substr(0, 48);
            details += n ? " (RD)" : (p.pbr ? " (Vibrant Visuals)" : " (resources)");
            INFO("Global: %s", details.c_str());
        }
    }
    // Loose files fill gaps in global packs.
    addLayer(idx, directory(root, "shaders"));
    INFO("Index: %zu names, %zu fallbacks in priority order", idx.entries.size(), idx.hidden);
    return idx;
}
#include "library.inc"
} // namespace rddragon
