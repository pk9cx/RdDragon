#include "supervisor.hpp"
#include <algorithm>
#include <cerrno>
#include <cstring>
#include <unistd.h>
#include <yyjson.h>

namespace rddragon::supervisor {
namespace {
// The Linux supervisor opens the file picker, imports packs and applies changes
// after exit. The mod reads its catalog and sends one action at a time.
const string folder = string(root) + "/lume-rd/lunar/";
const string stateFile = folder + "estado.json", requestFile = folder + "pedido.json";
bool hex(char c) {
    return (c >= '0' && c <= '9') || (c >= 'a' && c <= 'f') || (c >= 'A' && c <= 'F');
}
string text(yyjson_val *v, size_t max = 1024) {
    const auto *s = yyjson_get_str(v);
    return s && yyjson_get_len(v) <= max && strlen(s) == yyjson_get_len(v) ? s : "";
}
string field(yyjson_val *obj, const char *key) {
    return text(yyjson_obj_get(obj, key));
}
bool variantName(const string &s) {
    return !s.empty() && s.front() != '.' && s.find_first_of("/\\:") == string::npos &&
           std::none_of(s.begin(), s.end(), [](unsigned char c) { return c < 32 || c == 127; });
}
#include "legacy_messages.inc"
} // namespace
Stamp catalogStamp() {
    return stamp(stateFile);
}

bool readCatalog(const Stamp &file, Catalog &out) {
    if (file.size <= 0 || file.size > 512 * 1024)
        return false;
    File input(fopen(stateFile.c_str(), "rb"), fclose);
    string data(file.size, '\0');
    if (!input || fread(data.data(), 1, data.size(), input.get()) != data.size() ||
        !(stamp(stateFile) == file))
        return false;
    std::unique_ptr<yyjson_doc, decltype(&yyjson_doc_free)> doc(yyjson_read(data.data(), data.size(), 0),
                                                                yyjson_doc_free);
    if (!doc)
        return false;
    auto *obj = yyjson_doc_get_root(doc.get());
    auto *packs = yyjson_obj_get(obj, "packs");
    out.session = field(obj, "session");
    if (out.session.empty() || out.session.size() > 128 ||
        !std::all_of(out.session.begin(), out.session.end(), hex) || !yyjson_is_arr(packs) ||
        yyjson_arr_size(packs) > 1024 || !yyjson_is_bool(yyjson_obj_get(obj, "busy")))
        return false;
    out.busy = yyjson_get_bool(yyjson_obj_get(obj, "busy"));
    out.undo = yyjson_get_bool(yyjson_obj_get(obj, "undo"));
    out.restart = yyjson_is_true(yyjson_obj_get(obj, "restart"));
    out.restartAfterMs = yyjson_get_sint(yyjson_obj_get(obj, "restart_after_ms"));
    out.message = supervisorMessage(field(obj, "message"));
    out.focus = field(obj, "focus");
    auto *active = yyjson_obj_get(obj, "active");
    auto *pending = yyjson_obj_get(obj, "pending");
    out.active = {field(active, "id"), field(active, "variant")};
    out.pending = {field(pending, "id"), field(pending, "variant")};
    out.pendingOp = field(pending, "op");
    if ((!out.active.id.empty() && !validId(out.active.id)) ||
        (out.pendingOp == "activate" && !validId(out.pending.id)) ||
        (!out.pendingOp.empty() && out.pendingOp != "activate" && out.pendingOp != "disable" &&
         out.pendingOp != "undo"))
        return false;
    size_t i, count;
    yyjson_val *item;
    yyjson_arr_foreach(packs, i, count, item) {
        Item p{field(item, "id"), field(item, "name"), {}};
        auto *variants = yyjson_obj_get(item, "variants");
        if (!validId(p.id) || p.name.empty() || !yyjson_is_arr(variants) || yyjson_arr_size(variants) > 256)
            continue;
        size_t j, len;
        yyjson_val *value;
        yyjson_arr_foreach(variants, j, len, value) {
            auto s = text(value, 255);
            if (variantName(s))
                p.variants.push_back(std::move(s));
        }
        if (p.variants.size() == yyjson_arr_size(variants))
            out.packs.push_back(std::move(p));
    }
    return true;
}
bool available() {
    struct stat st{};
    return lstat(requestFile.c_str(), &st) != 0 && errno == ENOENT;
}
bool send(const string &session, const char *op, const Choice &choice) {
    if (!available())
        return false;
    // The session and ID have already passed hex and UUID checks. Quotes are
    // the only JSON characters requiring escaping in allowed variant names.
    string data = "{\"session\":\"" + session + "\",\"op\":\"" + op + "\"";
    if (strcmp(op, "activate") == 0 || strcmp(op, "activate_restart") == 0) {
        data += ",\"id\":\"" + choice.id + "\",\"variant\":\"";
        for (char c : choice.variant) {
            if (c == '"')
                data += '\\';
            data += c;
        }
        data += '"';
    }
    data += "}\n";
    const auto tmp = requestFile + "." + session + ".tmp";
    File f(fopen(tmp.c_str(), "wx"), fclose);
    if (!f)
        return false;
    bool ok = fwrite(data.data(), 1, data.size(), f.get()) == data.size() && fflush(f.get()) == 0;
    if (fclose(f.release()) == 0 && ok && available() && rename(tmp.c_str(), requestFile.c_str()) == 0)
        return true;
    unlink(tmp.c_str());
    return false;
}

} // namespace rddragon::supervisor
