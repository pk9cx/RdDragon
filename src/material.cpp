#include "rddragon.hpp"
#include <cerrno>
#include <cstring>
#include <fcntl.h>
#include <unistd.h>
#include <zlib.h>

namespace rddragon {
namespace {
constexpr char magic[8] = {0x1a, char(0xda), 0x11, 0x0a, 0, 0, 0, 0};
constexpr char signature[] = "RenderDragon.CompiledMaterialDefinition";
template <class T> T load(const char *p) {
    T v;
    memcpy(&v, p, sizeof(v));
    return v;
}
bool readAt(int fd, char *buf, size_t size, off_t offset) {
    // This descriptor belongs to the current check. The client aborts on
    // __pread_chk, so use the supported seek and read APIs.
    if (lseek(fd, offset, SEEK_SET) != offset)
        return false;
    while (size) {
        ssize_t n = read(fd, buf, size);
        if (n < 0 && errno == EINTR)
            continue;
        if (n <= 0)
            return false;
        buf += n;
        size -= n;
    }
    return true;
}
int format(const char *p) {
    if (memcmp(p, magic, 8) || load<uint32_t>(p + 8) != sizeof(signature) - 1 ||
        memcmp(p + 12, signature, sizeof(signature) - 1))
        return 0;
    auto v = load<uint64_t>(p + 51);
    return v > 0 && v <= 65535 ? int(v) : 0;
}
struct Reference {
    int fd = -1;
    ~Reference() {
        if (fd >= 0)
            close(fd);
    }
};
int gameFormat(const string &key, Reference &ref) {
    // The launcher resolves relative paths from the active game's assets directory.
    const string path = "renderer/materials/" + key;
    int fd = open(("assets/" + path).c_str(), O_RDONLY | O_CLOEXEC);
    if (fd < 0)
        fd = open(path.c_str(), O_RDONLY | O_CLOEXEC);
    if (fd < 0)
        return 0;
    char header[59];
    int result = readAt(fd, header, sizeof(header), 0) ? format(header) : 0;
    ref.fd = fd;
    return result;
}
bool hasEssl(int fd, size_t size) {
    char buf[32768 + 7];
    size_t carry = 0;
    for (size_t off = 0; off < size;) {
        const size_t n = std::min<size_t>(32768, size - off);
        if (!readAt(fd, buf + carry, n, off))
            return false;
        const size_t len = n + carry;
        if (memmem(buf, len, "ESSL_", 5))
            return true;
        carry = std::min<size_t>(7, len);
        memmove(buf, buf + len - carry, carry);
        off += n;
    }
    return false;
}

// Identify the ESSL pair in the BGFX stream. A variant may reverse
// the stages or include a different author credit.
// Keep the original file and block lengths unchanged.
struct Stage {
    size_t body = 0, length = 0;
    uint32_t link = 0;
    bool fragment = false;
};
Stage knownStage(string_view data, size_t pos, size_t bytes, bool stars) {
    constexpr string_view preamble = "#version 300 es\n";
    string_view code = data.substr(pos, bytes);
    if (code.substr(0, preamble.size()) != preamble || bytes > 2048)
        return {};
    code.remove_prefix(preamble.size());
    if (code.substr(0, 4) == "\n// ") {
        const auto nl = code.find('\n', 4);
        if (nl == string_view::npos || code.substr(nl, 2) != "\n\n")
            return {};
        code.remove_prefix(nl + 2);
    }
    // Only handle the two known pairs. The executable shader code must
    // match in length and CRC.
    const bool frag = code.size() == (stars ? 121u : 227u);
    if (!frag && code.size() != (stars ? 60u : 780u))
        return {};
    const auto expected = stars ? (frag ? 0x71a7766bu : 0xaa366d5du) : (frag ? 0xba2bcfecu : 0x96b08a55u);
    if (crc32(0, reinterpret_cast<const Bytef *>(code.data()), code.size()) != expected)
        return {};
    const size_t offset = (stars || frag) ? 14 : 87;
    if (pos < offset || data.substr(pos - offset, 4) != (frag ? "FSH\x05" : "VSH\x05"))
        return {};
    return {pos + bytes - code.size(), code.size(), load<uint32_t>(data.data() + pos - offset + 4), frag};
}
int adjust(string &data, bool stars) {
    const auto size = data.size();
    // Without v_fog, the auxiliary pass uses a zero fog factor.
    // The Stars pass with degenerate vertices produces no pixels.
    constexpr string_view neutral = "precision highp float;\nout mediump vec4 bgfx_FragColor;\n"
                                    "void main(){ bgfx_FragColor = vec4(1.0); }\n";
    static_assert(neutral.size() <= 121);
    std::vector<Stage> edits;
    Stage first;
    size_t pos = 0;
    bool second = false;
    while ((pos = data.find("#version ", pos)) != string::npos) {
        if (pos < 4)
            return 0;
        const size_t bytes = load<uint32_t>(data.data() + pos - 4);
        if (bytes < 9 || bytes >= size - pos || data[pos + bytes] != 0)
            return 0;
        auto stage = knownStage(data, pos, bytes, stars);
        if (!second) {
            first = stage;
        } else if (first.length && stage.length && first.fragment != stage.fragment &&
                   first.link == stage.link) {
            edits.push_back(first.fragment ? first : stage);
        }
        second = !second;
        pos += bytes + 1;
    }
    if (second)
        return 0;
    for (const auto &frag : edits) {
        memset(data.data() + frag.body, ' ', frag.length);
        memcpy(data.data() + frag.body, neutral.data(), neutral.size());
    }
    return static_cast<int>(edits.size());
}

bool temporary(Material &m, const string &data) {
    size_t size = data.size();
    File tmp(tmpfile(), fclose);
    if (!tmp || fwrite(data.data(), 1, size, tmp.get()) != size || fflush(tmp.get()) ||
        fseek(tmp.get(), 0, SEEK_SET))
        return false;
    m.adjusted = std::move(tmp);
    m.bytes = size;
    return true;
}
} // namespace

bool looksAndroid(const string &path) {
    Reference ref{open(path.c_str(), O_RDONLY | O_NOFOLLOW | O_CLOEXEC)};
    struct stat st{};
    char head[67], tail[8], name[256];
    if (ref.fd < 0 || fstat(ref.fd, &st) || !S_ISREG(st.st_mode) || st.st_size < 80 ||
        st.st_size > maxMaterial || !readAt(ref.fd, head, sizeof head, 0) || !format(head) ||
        memcmp(head + 59, "ENON", 4) || !readAt(ref.fd, tail, 8, st.st_size - 8) || memcmp(tail, magic, 8))
        return false;
    unsigned len = load<uint32_t>(head + 63);
    return len && len < sizeof name && readAt(ref.fd, name, len, 67) &&
           lower(string(name, len) + suffix) == lower(path.substr(path.rfind('/') + 1)) &&
           hasEssl(ref.fd, st.st_size);
}

bool validate(Material &m, int fd, const struct stat &st, const string &key, string &err) {
    if (!S_ISREG(st.st_mode) || st.st_size < 80 || st.st_size > maxMaterial) {
        err = "invalid size";
        return false;
    }
    char buf[67], tail[8];
    if (!readAt(fd, buf, sizeof(buf), 0) || !readAt(fd, tail, 8, st.st_size - 8) || !format(buf) ||
        memcmp(tail, magic, 8)) {
        err = "invalid header or trailer";
        return false;
    }
    if (memcmp(buf + 59, "ENON", 4)) {
        err = "protected material or unknown format";
        return false;
    }
    const auto n = load<uint32_t>(buf + 63);
    char id[256];
    if (!n || n >= sizeof(id) || 67 + n + 8 >= st.st_size || !readAt(fd, id, n, 67) ||
        lower(string(id, n) + suffix) != lower(key)) {
        err = "internal name mismatch";
        return false;
    }
    Reference reference;
    const int native = gameFormat(key, reference), pack = format(buf);
    const bool candidate = (native == 26 && (pack == 25 || pack == 26));
    if (native && pack != native && !candidate) {
        err = "format " + std::to_string(pack) + " differs from the game (" + std::to_string(native) + ")";
        return false;
    }
    if (!hasEssl(fd, st.st_size)) {
        err = "missing Android ESSL";
        return false;
    }
    string data;
    if (candidate && !prepareAndroid(fd, st.st_size, pack, reference.fd, data, err))
        return false;
    const bool adapted = !data.empty();
    m.bytes = st.st_size;
    if (pack == 26 || adapted) {
        auto name = lower(key);
        bool stars = name == "stars.material.bin";
        if (stars || name == "actor.material.bin" || name == "actorglint.material.bin" ||
            name == "actormultitexture.material.bin") {
            if (!adapted) {
                data.resize(st.st_size);
                if (!readAt(fd, data.data(), data.size(), 0)) {
                    err = "could not read GLES data";
                    return false;
                }
            }
            m.fixes = adjust(data, stars);
        }
    }
    if ((m.fixes || adapted) && !temporary(m, data)) {
        err = "could not prepare the temporary material";
        return false;
    }
    return true;
}
} // namespace rddragon
