// Share the manifest parser and priority rules with index.cpp.
const Storage &storage() {
    // Keep pending selections and undo history in place for existing profiles.
    static const Storage paths = [] {
        auto old = string(root) + "/lunar-2";
        if (isDir(old))
            return Storage{old, old + "/pendente.json", old + "/anterior.json"};
        auto dir = string(root) + "/rddragon";
        return Storage{dir, dir + "/pending.json", dir + "/previous.json"};
    }();
    return paths;
}
bool saveAtomic(const string &path, const string &data) {
    if (data.empty() || data.size() > (2 << 20))
        return false;
    const auto tmp = path + ".tmp-" + std::to_string(getpid());
    File f(fopen(tmp.c_str(), "wx"), fclose);
    if (!f)
        return false;
    bool ok = fwrite(data.data(), 1, data.size(), f.get()) == data.size() && !fflush(f.get()) &&
              !fsync(fileno(f.get()));
    if (fclose(f.release()) == 0 && ok && !rename(tmp.c_str(), path.c_str()))
        return true;
    unlink(tmp.c_str());
    return false;
}
namespace {
Version currentGame{};
string lastChange;
bool compatible(const Pack &p) {
    if (!validId(p.uuid) || p.version == Version{} || (currentGame != Version{} && currentGame < p.minimum))
        return false;
    Index index;
    auto test = [&](const string &layer) {
        if (!addLayer(index, layer))
            return false;
        for (auto &pair : index.entries)
            for (auto &m : pair.second)
                if (looksAndroid(m.path))
                    return true;
        index.entries.clear();
        return false;
    };
    if (test(p.path))
        return true;
    auto subs = directory(p.path, "subpacks");
    if (test(directory(subs, "default")))
        return true;
    for (auto &v : p.variants)
        if (v.first != "default" && test(directory(subs, v.first)))
            return true;
    return false;
}
string encode(Json *v) {
    if (!v)
        return {};
    char *bytes = yyjson_val_write(v, 0, nullptr);
    string out = bytes ? bytes : "";
    free(bytes);
    return out;
}
string quoted(const string &value) {
    auto *doc = yyjson_mut_doc_new(nullptr);
    yyjson_mut_doc_set_root(doc, yyjson_mut_str(doc, value.c_str()));
    char *data = yyjson_mut_write(doc, 0, nullptr);
    string s = data ? data : "";
    free(data);
    yyjson_mut_doc_free(doc);
    return s;
}
string entryId(Json *e) {
    auto id = str(field(e, "pack_id"));
    return lower(id.empty() ? str(field(e, "uuid")) : id);
}
string globals(Document &doc, const string &path) {
    struct stat st{};
    if (lstat(path.c_str(), &st))
        return errno == ENOENT ? "[]" : "";
    auto *a = doc.get();
    if (!yyjson_is_arr(a) || yyjson_arr_size(a) > maxPacks)
        return {};
    size_t i, n;
    Json *e;
    yyjson_arr_foreach(a, i, n, e) if (!yyjson_is_obj(e) || entryId(e).empty()) return {};
    return encode(a);
}
void collect(Catalog &c) {
    auto path = findGlobal();
    for (auto &p : installed(path.substr(0, path.rfind("/minecraftpe/")))) {
        if (!compatible(p))
            continue;
        Item item{p.uuid, p.name.empty() ? p.uuid : p.name, {}, p.version};
        for (auto &v : p.variants)
            item.variants.push_back(v.first);
        auto it = std::find_if(c.packs.begin(), c.packs.end(), [&](auto &q) { return q.id == p.uuid; });
        if (it == c.packs.end())
            c.packs.push_back(std::move(item));
        else if (it->version < p.version)
            *it = std::move(item);
    }
    std::sort(c.packs.begin(), c.packs.end(),
              [](auto &a, auto &b) { return lower(a.name) < lower(b.name); });
    Index idx;
    idx.global = path;
    idx.observed = stamp(path);
    for (auto &a : readActive(idx))
        if (auto p = c.find(a.id)) {
            c.active = {a.id, a.variant};
            if (a.variantIndex >= 0 && size_t(a.variantIndex) < p->variants.size())
                c.active.variant = p->variants[a.variantIndex];
            break;
        }
    for (auto &p : c.packs) {
        auto first = std::find(p.variants.begin(), p.variants.end(), "default");
        if (first != p.variants.end())
            std::rotate(p.variants.begin(), first, first + 1);
    }
}
string applySelection(Json *request) {
    auto path = findGlobal();
    string op = str(field(request, "op"));
    Document doc(path);
    auto before = globals(doc, path);
    if (before.empty() || before != encode(field(request, "before")))
        return "Global Resources changed. Select the shader again.";
    string after;
    if (op == "undo") {
        Document prev(storage().previous);
        if (encode(field(prev.get(), "after")) != before || !yyjson_is_arr(field(prev.get(), "before")))
            return "The previous selection is no longer available.";
        after = encode(field(prev.get(), "before"));
    } else if (op == "activate" || op == "disable") {
        Catalog c;
        collect(c);
        after = "[";
        if (op == "activate") {
            auto p = c.find(str(field(request, "id")));
            const auto sub = str(field(request, "variant"));
            if (!p || version(field(request, "version")) != p->version ||
                (p->variants.empty()
                     ? !sub.empty()
                     : std::find(p->variants.begin(), p->variants.end(), sub) == p->variants.end()))
                return "Shader or variant unavailable.";
            after += "{\"pack_id\":" + quoted(p->id) + ",\"version\":" + encode(field(request, "version"));
            if (!sub.empty())
                after += ",\"subpack\":" + quoted(sub);
            after += "}";
        }
        size_t i, n;
        Json *e;
        yyjson_arr_foreach(doc.get(), i, n, e) if (!c.find(entryId(e))) {
            if (after.size() > 1)
                after += ",";
            after += encode(e);
        }
        after += "]";
    } else
        return "Invalid request.";
    if (after.empty())
        return "Could not read the selection.";
    if (before == after)
        return "Selection unchanged.";
    if (!makeDir(path.substr(0, path.rfind('/'))) ||
        !saveAtomic(storage().previous, "{\"before\":" + before + ",\"after\":" + after + "}") ||
        !saveAtomic(path, after))
        return "Could not save changes. Global Resources are unchanged.";
    return op == "undo"      ? "Previous selection restored."
           : op == "disable" ? "Shaders disabled."
                             : "Shader applied.";
}
} // namespace
bool validId(const string &id) {
    if (id.size() != 36)
        return false;
    for (size_t i = 0; i < 36; ++i)
        if ((i == 8 || i == 13 || i == 18 || i == 23) ? id[i] != '-' : !isxdigit((unsigned char)id[i]))
            return false;
    return true;
}
bool makeDir(const string &path) {
    if (path == root)
        return true;
    if (path.rfind(string(root) + "/", 0) != 0 || !makeDir(path.substr(0, path.rfind('/'))))
        return false;
    return isDir(path) || mkdir(path.c_str(), 0700) == 0;
}
void loadLibrary(Catalog &c) {
    c = {};
    collect(c);
    c.message = lastChange;
    Document pending(storage().pending), prev(storage().previous), g(findGlobal());
    c.pendingOp = str(field(pending.get(), "op"));
    c.pending = {str(field(pending.get(), "id")), str(field(pending.get(), "variant"))};
    auto cur = globals(g, findGlobal());
    c.undo = !cur.empty() && cur == encode(field(prev.get(), "after")) &&
             yyjson_is_arr(field(prev.get(), "before"));
}
void commitAtStart(Version game) {
    currentGame = game;
    if (!isDir(storage().directory) || !stamp(storage().pending).inode)
        return;
    Document pending(storage().pending);
    lastChange = applySelection(pending.get());
    INFO("%s", lastChange.c_str());
    if (unlink(storage().pending.c_str()))
        WARN("Could not clear the completed request");
}
string queueSelection(const string &op, const Choice &choice) {
    if (op == "cancel") {
        if (unlink(storage().pending.c_str()) && errno != ENOENT)
            return "Could not cancel the change.";
        lastChange = "Change canceled.";
        return {};
    }
    auto path = findGlobal();
    Document doc(path);
    auto before = globals(doc, path);
    if (before.empty())
        return "Invalid Global Resources. No files were changed.";
    string data = "{\"before\":" + before + ",\"op\":" + quoted(op);
    if (op == "activate") {
        Catalog c;
        collect(c);
        auto p = c.find(choice.id);
        if (!p)
            return "Pack unavailable.";
        auto &v = p->version;
        data += ",\"id\":" + quoted(p->id) + ",\"variant\":" + quoted(choice.variant) + ",\"version\":[" +
                std::to_string(v[0]) + "," + std::to_string(v[1]) + "," + std::to_string(v[2]) + "]";
    } else if (op != "disable" && op != "undo")
        return "Action unavailable.";
    if (!makeDir(storage().directory) || !saveAtomic(storage().pending, data + "}"))
        return "Could not save the selection.";
    lastChange.clear();
    return {};
}
bool recodeManifest(const string &stage);
string publishPack(const string &stage, string &id) {
    if (!recodeManifest(stage))
        return "Could not read the manifest.";
    Pack p;
    Document manifest(stage + "/manifest.json");
    auto modules = field(manifest.get(), "modules");
    if (!loadManifest(stage, p) || !validId(p.uuid) || !yyjson_arr_size(modules))
        return "Invalid pack manifest.";
    size_t i, n;
    Json *module;
    yyjson_arr_foreach(modules, i, n, module) if (str(field(module, "type")) !=
                                                  "resources") return "Only resource packs are supported.";
    if (currentGame != Version{} && currentGame < p.minimum)
        return "This pack requires a newer version of Minecraft.";
    if (!compatible(p))
        return "No compatible RenderDragon materials for Android.";
    auto global = findGlobal();
    auto base = global.substr(0, global.rfind("/minecraftpe/"));
    for (auto &old : installed(base))
        if (p.uuid == old.uuid)
            return "This pack is already installed.";
    auto parent = base + "/resource_packs";
    auto dest = parent + "/RdDragon-" + p.uuid;
    struct stat st{};
    if (!makeDir(parent) || !lstat(dest.c_str(), &st) || errno != ENOENT ||
        rename(stage.c_str(), dest.c_str()))
        return "Could not install the pack. Check disk space and permissions.";
    id = p.uuid;
    return {};
}
// Some multiplatform packs ship a Windows-1252 manifest.
// Convert the working copy only if parsing the original UTF-8 JSON fails.
bool recodeManifest(const string &stage) {
    auto path = stage + "/manifest.json";
    Document original(path);
    if (original.get())
        return true;
    auto size = stamp(path).size;
    if (size <= 0 || size > 2 << 20)
        return false;
    File f(fopen(path.c_str(), "rb"), fclose);
    string raw(size, 0), out;
    if (!f || fread(raw.data(), 1, size, f.get()) != size_t(size))
        return false;
    constexpr unsigned map[32] = {0x20ac, 0,      0x201a, 0x192,  0x201e, 0x2026, 0x2020, 0x2021,
                                  0x2c6,  0x2030, 0x160,  0x2039, 0x152,  0,      0x17d,  0,
                                  0,      0x2018, 0x2019, 0x201c, 0x201d, 0x2022, 0x2013, 0x2014,
                                  0x2dc,  0x2122, 0x161,  0x203a, 0x153,  0,      0x17e,  0x178};
    for (unsigned char b : raw) {
        unsigned c = b >= 128 && b < 160 ? map[b - 128] : b;
        if (!c)
            return false;
        if (c < 128)
            out += char(c);
        else {
            if (c > 2047) {
                out += char(224 | (c >> 12));
                out += char(128 | ((c >> 6) & 63));
            } else
                out += char(192 | (c >> 6));
            out += char(128 | (c & 63));
        }
    }
    return saveAtomic(path, out);
}
