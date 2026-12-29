// Read unprotected RenderDragon 1.26 material metadata.
// Format reference https://veka0.github.io/lazurite/supported_versions/
// Keep each pack's ESSL code paired with its flags.
// The game supplies only the contract of passes, options and signatures.
#include "rddragon.hpp"
#include <algorithm>
#include <cstring>
#include <sys/mman.h>

namespace rddragon {
namespace {
using View = string_view;
using Flags = std::vector<std::pair<View, View>>;
struct Mapping {
    void *ptr = MAP_FAILED;
    size_t length = 0;
    Mapping(int fd, size_t n) : length(n) {
        if (fd >= 0 && n && n <= maxMaterial)
            ptr = mmap(nullptr, n, PROT_READ, MAP_PRIVATE, fd, 0);
    }
    Mapping(const Mapping &) = delete;
    ~Mapping() {
        if (ptr != MAP_FAILED)
            munmap(ptr, length);
    }
    View bytes() const { return ptr == MAP_FAILED ? View{} : View(static_cast<const char *>(ptr), length); }
};
struct Reader {
    View bytes;
    size_t pos = 0;
    bool ok = true;
    View take(size_t n) {
        if (!ok || n > bytes.size() - pos) {
            ok = false;
            return {};
        }
        auto s = bytes.substr(pos, n);
        pos += n;
        return s;
    }
    template <class T> T num() {
        T v = 0;
        View s = take(sizeof v);
        if (ok)
            memcpy(&v, s.data(), sizeof v);
        return v;
    }
    unsigned byte() { return num<uint8_t>(); }
    bool boolean() {
        auto n = byte();
        if (n > 1)
            ok = false;
        return n == 1;
    }
    unsigned count(unsigned limit = 4096) {
        auto n = num<uint16_t>();
        if (n > limit)
            ok = false;
        return ok ? n : 0;
    }
    View text() {
        auto n = num<uint32_t>();
        if (n > 65536)
            ok = false;
        return take(n);
    }
    View since(size_t start) const { return bytes.substr(start, pos - start); }
};
struct Variant {
    bool enabled = false;
    Flags flags;
    unsigned flagCount = 0;
    View flagBytes, vert, frag;
};
struct Pass {
    View name, blend, domain, signature;
    std::vector<Variant> variants;
};
struct Layout {
    string prefix;
    View name;
    std::vector<Pass> passes;
};
void put16(string &s, uint16_t n) {
    s.append(reinterpret_cast<const char *>(&n), 2);
}
void put32(string &s, uint32_t n) {
    s.append(reinterpret_cast<const char *>(&n), 4);
}
void putText(string &s, View value) {
    put32(s, value.size());
    s.append(value);
}
constexpr int current = 262, merged = 260, prior = 251;
bool header(Reader &r, int fmt, Layout &m) {
    if (r.bytes.size() < 80 || r.bytes.substr(59, 4) != "ENON")
        return false;
    r.pos = 51;
    if (r.num<uint64_t>() != (fmt == prior ? 25u : 26u))
        return false;
    r.take(4);
    m.name = r.text();
    if (m.name.empty())
        return false;
    if (r.boolean())
        r.text();
    unsigned buffers = r.byte();
    m.prefix = r.bytes.substr(0, r.pos);
    m.prefix[51] = 26;
    size_t mark = r.pos;
    for (unsigned i = 0; i < buffers && r.ok; i++) {
        r.text();
        r.take(6);
        r.text();
        r.take(5);
        if (fmt == current)
            r.take(4);
        else {
            m.prefix += r.since(mark);
            put32(m.prefix, 0);
            mark = r.pos;
        }
        if (r.boolean())
            r.take(1);
        if (r.boolean())
            r.text();
        if (r.boolean())
            r.text();
        if (r.boolean()) {
            r.text();
            r.take(4);
        }
    }
    for (auto n = r.count(); n && r.ok; --n) {
        r.text();
        unsigned kind = r.num<uint16_t>();
        if (kind == 5)
            continue;
        if (kind < 2 || kind > 4)
            return false;
        r.take(4);
        if (r.boolean())
            r.take(4 * kind * kind);
    }
    for (auto n = r.count(); n && r.ok; --n) {
        r.text();
        r.text();
    }
    if (!r.ok || r.pos > (4u << 20))
        return false;
    m.prefix += r.since(mark);
    return true;
}
bool readProgram(Reader &r, Variant &v) {
    const auto start = r.pos;
    auto stage = r.text(), platform = r.text();
    unsigned kind = r.byte(), platformID = r.byte();
    for (auto n = r.count(512); n && r.ok; --n) {
        r.text();
        r.take(4);
        if (r.boolean())
            r.take(1);
        if (r.boolean())
            r.take(1);
    }
    r.take(8);
    auto bytes = r.take(r.num<uint32_t>());
    if (!r.ok)
        return false;
    if (platform != "ESSL_310")
        return true;
    if (platformID != 8 || bytes.size() < 15)
        return false;
    if (stage == "Vertex" && kind == 0 && bytes.substr(0, 4) == "VSH\x05" && v.vert.empty())
        v.vert = r.since(start);
    else if (stage == "Fragment" && kind == 1 && bytes.substr(0, 4) == "FSH\x05" && v.frag.empty())
        v.frag = r.since(start);
    else
        return false;
    return true;
}
bool readLayout(View data, int fmt, Layout &out, bool probe = false) {
    Reader r{data};
    if (!header(r, fmt, out))
        return false;
    size_t totalVariants = 0;
    auto passes = r.count(128);
    if (!passes)
        return false;
    for (unsigned i = 0; i < passes && r.ok; ++i) {
        Pass pass;
        pass.name = r.text();
        auto bits = r.text();
        if (!r.ok || pass.name.empty() || bits.size() != (fmt == current ? 14 : 13) ||
            bits.find_first_not_of("01") != View::npos)
            return false;
        if (probe)
            return true;
        if (bits[8] != '1')
            return false;
        auto blend = r.pos;
        r.text();
        if (r.boolean())
            r.take(2);
        pass.blend = r.since(blend);
        auto domain = r.pos;
        for (auto n = r.count(256); n && r.ok; --n) {
            r.text();
            if (fmt == prior)
                r.text();
            else
                for (auto k = r.count(256); k && r.ok; --k)
                    r.text();
        }
        pass.domain = r.since(domain);
        pass.signature = r.take(4);
        unsigned variants = r.count(8192);
        totalVariants += variants;
        if (!r.ok || !variants || totalVariants > 16384)
            return false;
        for (unsigned j = 0; j < variants && r.ok; j++) {
            Variant v;
            v.enabled = r.boolean();
            auto flags = r.count(64);
            v.flagCount = flags;
            auto stages = r.count(64);
            size_t start = r.pos;
            for (unsigned k = 0; k < flags && r.ok; k++) {
                auto key = r.text();
                auto val = r.text();
                if (key.empty() || val.empty())
                    return false;
                if (key != "RenderAsBillboards" || val != "Off")
                    v.flags.emplace_back(key, val);
            }
            v.flagBytes = r.since(start);
            std::sort(v.flags.begin(), v.flags.end());
            for (unsigned k = 0; k < stages && r.ok; k++)
                if (!readProgram(r, v))
                    return false;
            if (!r.ok || (v.enabled && (v.frag.empty() || v.vert.empty())))
                return false;
            // One pair per variant. Compute shaders are outside this conversion.
            if (v.frag.empty() != v.vert.empty())
                return false;
            pass.variants.emplace_back(std::move(v));
        }
        out.passes.emplace_back(std::move(pass));
    }
    return r.ok && r.pos == data.size() - 8 && data.substr(0, 8) == data.substr(r.pos);
}
bool adapt(const Layout &source, const Layout &target, string &result) {
    if (source.name != target.name || source.passes.size() != target.passes.size())
        return false;
    result = source.prefix;
    put16(result, target.passes.size());
    for (auto &dst : target.passes) {
        const Pass *src = nullptr;
        for (auto &p : source.passes)
            if (p.name == dst.name || (p.name == "DepthOnly" && dst.name == "DepthOnlyAlphaTest")) {
                if (src)
                    return false;
                src = &p;
            }
        if (!src)
            return false;
        putText(result, dst.name);
        putText(result, "00000000100000");
        result += src->blend;
        result += dst.domain;
        result += dst.signature;
        put16(result, dst.variants.size());
        std::vector<const Variant *> sorted;
        for (auto &v : src->variants)
            sorted.push_back(&v);
        auto less = [](const Variant *a, const Variant *b) { return a->flags < b->flags; };
        std::sort(sorted.begin(), sorted.end(), less);
        for (auto &required : dst.variants) {
            auto match = std::equal_range(sorted.begin(), sorted.end(), &required, less);
            if (match.second - match.first != 1)
                return false;
            auto &v = **match.first;
            if (v.enabled != required.enabled || v.vert.empty() != required.vert.empty())
                return false;
            if (result.size() + v.vert.size() + v.frag.size() + required.flagBytes.size() + 5 > maxMaterial)
                return false;
            result.push_back(v.enabled);
            put16(result, required.flagCount);
            put16(result, v.vert.empty() ? 0 : 2);
            result += required.flagBytes;
            result += v.vert;
            result += v.frag;
        }
    }
    result += View(source.prefix).substr(0, 8);
    return true;
}
} // namespace

// Android 1.26 only. Inspect the installed layout and reject
// incomplete variants without forcing version numbers.
bool prepareAndroid(int fd, size_t size, int pack, int gameFd, string &result, string &err) {
    struct stat st{};
    if (gameFd < 0 || fstat(gameFd, &st) || st.st_size < 80 || st.st_size > maxMaterial) {
        err = "reference material unavailable";
        return false;
    }
    Mapping game(gameFd, st.st_size), raw(fd, size);
    auto g = game.bytes(), p = raw.bytes();
    if (g.empty() || p.empty()) {
        err = "could not read materials";
        return false;
    }
    Layout probe;
    if (!readLayout(g, current, probe, true)) {
        Layout earlierGame, earlierPack;
        if (pack == 26 && readLayout(g, merged, earlierGame, true) &&
            readLayout(p, merged, earlierPack, true))
            return true;
        err = "unsupported game structure (expected 26.2)";
        return false;
    }
    Layout check;
    bool modern = pack == 26 && readLayout(p, current, check, true);
    if (modern && size <= (16u << 20))
        return true;
    Layout src, dst;
    const int sourceFormat = modern ? current : (pack == 26 ? merged : prior);
    if (!readLayout(p, sourceFormat, src) || !readLayout(g, current, dst) || !adapt(src, dst, result)) {
        // The packing limit must allow native materials that use
        // other pass types, including compute passes.
        result.clear();
        if (modern)
            return true;
        err = "passes, variants or platforms do not match game 26.2";
        return false;
    }
    return true;
}
} // namespace rddragon
