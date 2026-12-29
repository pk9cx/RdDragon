#include "panel.hpp"
#include "library.hpp"
#include "icon.hpp"
#include "imgui.h"
#include <algorithm>
#include <array>
#include <cmath>
#include <fstream>
#include <string_view>
#include <zlib.h>

namespace rddragon {
namespace {
ImFont *regular, *bold;
float unit = 1.f;
using namespace ImGui;
void fonts(float scale) {
    unit = std::clamp(scale, 0.75f, 3.f);
    auto load = [](std::initializer_list<const char *> paths, ImFont *fallback) {
        for (auto path : paths) {
            if (!std::ifstream(path, std::ios::binary))
                continue;
            if (auto *f = GetIO().Fonts->AddFontFromFileTTF(path, std::round(17 * unit)))
                return f;
        }
        return fallback;
    };
    regular =
        load({"/usr/share/fonts/noto/NotoSans-Regular.ttf",
              "/usr/share/fonts/truetype/noto/NotoSans-Regular.ttf", "/usr/share/fonts/TTF/DejaVuSans.ttf",
              "/usr/share/fonts/truetype/dejavu/DejaVuSans.ttf"},
             GetIO().FontDefault);
    bold =
        load({"/usr/share/fonts/noto/NotoSans-Bold.ttf", "/usr/share/fonts/truetype/noto/NotoSans-Bold.ttf",
              "/usr/share/fonts/TTF/DejaVuSans-Bold.ttf",
              "/usr/share/fonts/truetype/dejavu/DejaVuSans-Bold.ttf"},
             regular);
}
constexpr auto paper = IM_COL32(251, 243, 239, 255), muted = IM_COL32(185, 171, 169, 255);
constexpr auto ember = IM_COL32(255, 97, 63, 255), amber = IM_COL32(255, 192, 109, 255);
constexpr auto coral = IM_COL32(255, 142, 124, 255), rule = IM_COL32(70, 54, 55, 255);
constexpr auto bg = IM_COL32(23, 20, 23, 253), row = IM_COL32(40, 36, 40, 255);
constexpr auto hover = IM_COL32(61, 45, 45, 255), ink = IM_COL32(40, 13, 9, 255);
constexpr auto activeRow = IM_COL32(64, 37, 29, 255), activeEdge = IM_COL32(174, 86, 45, 255);
float px(float n) {
    return std::round(n * unit);
}
void font(ImFont *face, int size) {
    PushFont(face, px(size));
}
void space(float n) {
    SetCursorPosY(GetCursorPosY() + px(n));
}
void line() {
    auto p = GetCursorScreenPos();
    GetWindowDrawList()->AddLine(p, {p.x + GetContentRegionAvail().x, p.y}, rule);
}
void text(const std::string &s, ImU32 color, int size, bool heavy = false) {
    font(heavy ? bold : regular, size);
    PushStyleColor(ImGuiCol_Text, color);
    PushTextWrapPos(0);
    TextUnformatted(s.c_str());
    PopTextWrapPos();
    PopStyleColor();
    PopFont();
}
std::string friendly(std::string s) {
    static constexpr std::pair<std::string_view, std::string_view> names[] = {
        {"default", "Default"},
        {"lite", "Lite"},
        {"no_fog", "No fog"},
        {"no_wave", "No waves"},
        {"no_wave_no_fog", "No waves or fog"},
        {"volumetric_clouds", "Volumetric clouds"},
        {"rounded_clouds", "Rounded clouds"},
        {"soft_clouds", "Soft clouds"},
        {"realistic_clouds", "Realistic clouds"},
        {"box_clouds", "Blocky clouds"},
        {"chunk_anim", "Chunk animation"},
        {"default_always_reflection", "Default with always-on reflections"}};
    for (auto [key, label] : names)
        if (s == key)
            return std::string(label);
    std::replace(s.begin(), s.end(), '_', ' ');
    if (!s.empty() && s[0] >= 'a' && s[0] <= 'z')
        s[0] -= 'a' - 'A';
    return s;
}
std::string selection(const std::string &s) {
    auto pos = s.rfind(" / ");
    if (pos == std::string::npos)
        return s;
    return s.substr(0, pos) + "  ·  " + friendly(s.substr(pos + 3));
}
ImFontAtlasRectId logo = ImFontAtlasRectId_Invalid;

// Keep the icon in ImGui's own atlas, with no extra GL objects or file I/O.
// The first two bytes encode width and height, followed by DEFLATE alpha.
void uploadLogo() {
    constexpr int w = dragonMask[0], h = dragonMask[1];
    std::array<unsigned char, w * h> alpha;
    // Use the same zlib entry points as the importer. The launcher exposes a
    // subset of Android's libz to mods.
    z_stream stream{};
    stream.next_in = const_cast<Bytef *>(dragonMask + 2);
    stream.avail_in = sizeof(dragonMask) - 2;
    stream.next_out = alpha.data();
    stream.avail_out = alpha.size();
    if (inflateInit2(&stream, MAX_WBITS) != Z_OK)
        return;
    const auto status = inflate(&stream, Z_FINISH);
    inflateEnd(&stream);
    if (status != Z_STREAM_END || stream.total_out != alpha.size())
        return;
    auto &atlas = *GetIO().Fonts;
    const int width = int(px(52)), height = int(px(38));
    ImFontAtlasRect rect;
    logo = atlas.AddCustomRect(width, height, &rect);
    if (logo == ImFontAtlasRectId_Invalid)
        return;
    for (int y = 0; y < height; ++y) {
        auto *pixels = static_cast<ImU32 *>(atlas.TexData->GetPixelsAt(rect.x, rect.y + y));
        for (int x = 0; x < width; ++x) {
            int opacity = 0;
            for (int j = y * h / height; j < (y + 1) * h / height; ++j)
                for (int i = x * w / width; i < (x + 1) * w / width; ++i)
                    opacity += alpha[j * w + i];
            const int samples =
                ((x + 1) * w / width - x * w / width) * ((y + 1) * h / height - y * h / height);
            pixels[x] = IM_COL32(255, 162 - 107 * y / height, 71 - 17 * y / height, opacity / samples);
        }
    }
}
// A fraction of the available travel keeps the panel on screen when the
// window changes size or the shader list is replaced by a taller page.
struct PanelPosition {
    ImVec2 anchor{.5f, .5f};
    ImVec2 grab{}, size{};
    bool grabbed = false, moved = false;

    string path() const { return storage().directory + "/panel-position.txt"; }
    void load() {
        int x, y;
        if (std::ifstream(path()) >> x >> y && x >= 0 && x <= 100000 && y >= 0 && y <= 100000)
            anchor = {x / 100000.f, y / 100000.f};
    }
    void save() const {
        auto data = std::to_string(std::lround(anchor.x * 100000)) + " " +
                    std::to_string(std::lround(anchor.y * 100000)) + "\n";
        if (!makeDir(storage().directory) || !saveAtomic(path(), data))
            WARN("Could not save the panel position.");
    }
    void place(float top) {
        auto screen = GetIO().DisplaySize;
        const ImVec2 pad{8, std::max(8.f, top)};
        const ImVec2 area{screen.x - 2 * pad.x, screen.y - 2 * pad.y};
        if (grabbed) {
            if (IsMousePosValid() && (IsMouseDown(0) || IsMouseReleased(0)) &&
                (moved || GetIO().MouseDragMaxDistanceSqr[0] >= 9.f)) {
                auto mouse = GetMousePos();
                if (area.x > size.x)
                    anchor.x = std::clamp((mouse.x - grab.x - pad.x) / (area.x - size.x), 0.f, 1.f);
                if (area.y > size.y)
                    anchor.y = std::clamp((mouse.y - grab.y - pad.y) / (area.y - size.y), 0.f, 1.f);
                moved = true;
            }
            if (!IsMouseDown(0)) {
                grabbed = false;
                if (moved)
                    save();
            }
        }
        // ImGui truncates positions after applying the pivot. Round to the same
        // pixel after loading a saved fraction, even at a different resolution.
        SetNextWindowPos({pad.x + area.x * anchor.x + .5f, pad.y + area.y * anchor.y + .5f},
                         ImGuiCond_Always, anchor);
    }
    void handle(float width) {
        InvisibleButton("##drag", {std::max(1.f, width - px(34)), px(42)});
        if (!IsItemActivated())
            return;
        if (IsMouseDoubleClicked(0)) {
            anchor = {.5f, .5f};
            save();
            return;
        }
        auto pos = GetWindowPos(), mouse = GetMousePos();
        grab = {mouse.x - pos.x, mouse.y - pos.y};
        size = GetWindowSize();
        grabbed = true;
        moved = false;
    }
} position;

void header(Panel &window) {
    const auto p = GetCursorScreenPos();
    const float width = GetContentRegionAvail().x, mid = p.y + px(21);
    auto *d = GetWindowDrawList();
    ImFontAtlasRect r;
    float left = p.x;
    auto &atlas = *GetIO().Fonts;
    if (logo != ImFontAtlasRectId_Invalid && atlas.GetCustomRect(logo, &r)) {
        d->AddImage(atlas.TexRef, {p.x, p.y + px(2)}, {p.x + r.w, p.y + px(2) + r.h}, r.uv0, r.uv1);
        left += px(62);
    }
    font(bold, 24);
    d->AddText({left, p.y - px(1)}, paper, "RdDragon");
    const float versionX = left + CalcTextSize("RdDragon").x + px(9);
    PopFont();
    font(regular, 15);
    d->AddText({left, p.y + px(25)}, muted, "Shader Loader");
    PopFont();
    font(bold, 14);
    if (versionX + px(35) < p.x + width - px(28))
        d->AddText({versionX, p.y + px(6)}, ember, "v" RDDRAGON_VERSION);
    PopFont();
    position.handle(width);
    SetCursorScreenPos({p.x + width - px(28), mid - px(14)});
    if (Button("##close", {px(28), px(28)}))
        window.open = false;
    const float x = p.x + width - px(14);
    const bool hot = IsItemHovered();
    if (hot) {
        d->AddCircleFilled({x, mid}, px(13), hover);
        SetTooltip("Close");
    }
    for (int k : {-1, 1})
        d->AddLine({x - px(5), mid + k * px(5)}, {x + px(5), mid - k * px(5)}, hot ? paper : muted,
                   1.7f * unit);
    SetCursorScreenPos({p.x, p.y + px(55)});
}
bool action(const Row &item, int index) {
    const auto kind = item.command.action;
    const bool selected = item.selected;
    const bool primary =
        kind == Action::Import || kind == Action::AskRestart || kind == Action::ConfirmRestart;
    const bool auxiliary =
        kind == Action::Disable || kind == Action::Undo || kind == Action::Back || kind == Action::List;
    const bool centered = !auxiliary && kind != Action::Choose && kind != Action::Variant;
    const auto variant = kind == Action::Variant ? friendly(item.caption) : std::string{};
    const auto &label = kind == Action::Variant ? variant : item.caption;
    auto *d = GetWindowDrawList();
    const auto p = GetCursorScreenPos();
    const float width = GetContentRegionAvail().x, h = px(primary                   ? 39
                                                          : auxiliary               ? 31
                                                          : kind == Action::Variant ? 29
                                                                                    : 36);
    const auto end = ImVec2(p.x + width, p.y + h);
    PushID(index);
    bool pressed = Button("##action", {width, h});
    bool hot = IsItemHovered() || (GetIO().NavVisible && IsItemFocused());
    bool down = IsItemActive();
    PopID();
    auto fill = primary    ? (down  ? IM_COL32(235, 93, 58, 255)
                              : hot ? IM_COL32(255, 138, 90, 255)
                                    : ember)
                : selected ? (hot ? IM_COL32(83, 47, 28, 255) : activeRow)
                : hot      ? hover
                           : (auxiliary ? IM_COL32(0, 0, 0, 0) : row);
    auto fg = primary                   ? ink
              : selected                ? amber
              : kind == Action::Disable ? coral
              : kind == Action::Undo    ? IM_COL32(223, 208, 201, 255)
                                        : paper;
    d->AddRectFilled(p, end, fill, px(7));
    if (selected || hot)
        d->AddRect(p, end, selected ? activeEdge : ember, px(7));
    float x = p.x + px(19), y = p.y + std::round(h / 2);
    auto point = [&](float a, float b0) { return ImVec2(x + px(a), y + px(b0)); };
    auto stroke = [&](float a, float b0, float c, float e, ImU32 color) {
        d->AddLine(point(a, b0), point(c, e), color, 1.7f * unit);
    };
    float start = px(37), right = px(12);
    switch (kind) {
    case Action::Choose: {
        constexpr ImU32 tones[] = {ember, IM_COL32(255, 159, 100, 255), IM_COL32(246, 113, 112, 255),
                                   amber};
        auto tone = selected ? amber : tones[item.command.index % std::size(tones)];
        d->AddCircleFilled(point(4, -5), 2.2f * unit, tone);
        d->AddTriangleFilled(point(-9, 5), point(-3, -5), point(3, 5), tone);
        d->AddTriangleFilled(point(0, 5), point(5, -2), point(10, 5), tone);
        if (!selected) {
            x = end.x - px(17);
            stroke(-2, -4, 2, 0, hot ? paper : muted);
            stroke(2, 0, -2, 4, hot ? paper : muted);
            right = px(32);
        } else {
            x = end.x - px(52);
            stroke(-5, 0, -2, 3, amber);
            stroke(-2, 3, 5, -4, amber);
            font(bold, 14);
            d->AddText(point(10, -7), amber, "Active");
            PopFont();
            right = px(70);
        }
        break;
    }
    case Action::Variant:
        d->AddCircle(point(0, 0), px(7), selected ? amber : muted, 0, 1.5f * unit);
        if (selected)
            d->AddCircleFilled(point(0, 0), px(3), amber);
        break;
    case Action::Disable:
        d->PathArcTo(point(0, 0), px(7), -0.93f, 4.07f, 20);
        d->PathStroke(fg, 0, 1.65f * unit);
        stroke(0, -8, 0, -1, fg);
        break;
    case Action::Undo:
        stroke(-7, -3, -3, -7, fg);
        stroke(-7, -3, -3, 1, fg);
        stroke(-7, -3, 3, -3, fg);
        stroke(-3, 6, 3, 6, fg);
        d->PathArcTo(point(3, 1.5), 4.5f * unit, -1.57f, 1.57f, 16);
        d->PathStroke(fg, 0, 1.7f * unit);
        break;
    case Action::List:
    case Action::Back:
        stroke(-6, 0, 6, 0, fg);
        stroke(-6, 0, -1, -5, fg);
        stroke(-6, 0, -1, 5, fg);
        break;
    default:
        break;
    }
    font(primary || selected ? bold : regular, auxiliary ? 16 : 17);
    const auto size = CalcTextSize(label.c_str());
    if (centered)
        start = std::max(px(12), (width - size.x) / 2);
    if (kind == Action::Import) {
        start += px(10);
        x = p.x + start - px(17);
        stroke(0, -6, 0, 6, ink);
        stroke(-6, 0, 6, 0, ink);
    }
    const auto left = p.x + std::round(start);
    const auto available = end.x - right - left;
    bool clipped = size.x > available;
    const float top = std::round(y - size.y / 2);
    if (clipped) {
        const float limit = std::max(0.f, available - CalcTextSize("...").x);
        const char *endText = nullptr;
        const auto prefix =
            GetFont()->CalcTextSizeA(GetFontSize(), limit, 0, label.c_str(), nullptr, &endText);
        d->AddText({left, top}, fg, label.c_str(), endText);
        d->AddText({left + prefix.x, top}, fg, "...");
    } else {
        d->AddText({left, top}, fg, label.c_str());
    }
    if (clipped && IsItemHovered())
        SetTooltip("%s", item.caption.c_str());
    PopFont();
    return pressed;
}
void message(const Row &item) {
    const auto &s = item.caption;
    switch (item.role) {
    case TextRole::Active:
    case TextRole::Inactive: {
        const bool active = item.role == TextRole::Active;
        const auto p = GetCursorScreenPos();
        auto color = active ? amber : muted;
        GetWindowDrawList()->AddCircleFilled({p.x + px(5), p.y + px(8)}, px(3.5), color);
        Indent(px(16));
        text(active ? selection(s) : s, color, 15);
        Unindent(px(16));
        space(6);
        line();
        space(8);
        break;
    }
    case TextRole::Section:
        text("INSTALLED SHADERS", muted, 14, true);
        space(2);
        break;
    case TextRole::Heading:
        text(s, paper, 18, true);
        break;
    case TextRole::Pending:
        text(selection(s), amber, 16);
        break;
    case TextRole::Body:
        text(selection(s), muted, 16);
        break;
    }
}
} // namespace

void setupView(float scale) {
    fonts(scale);
    uploadLogo();
    position.load();
}
void drawView(Panel &w, float menuHeight) {
    const auto screen = GetIO().DisplaySize;
    const float width = std::min(px(432), std::max(190.f, screen.x - 16));
    position.place(menuHeight);
    SetNextWindowSizeConstraints({width, px(90)},
                                 {width, std::max(px(100), screen.y - std::max(px(64), 2 * menuHeight))});
    PushStyleVar(ImGuiStyleVar_WindowRounding, px(13));
    PushStyleVar(ImGuiStyleVar_WindowPadding, {px(17), px(14)});
    PushStyleVar(ImGuiStyleVar_ItemSpacing, {px(6), px(5)});
    PushStyleVar(ImGuiStyleVar_WindowBorderSize, 1.f);
    PushStyleVar(ImGuiStyleVar_ScrollbarSize, px(8));
    PushStyleColor(ImGuiCol_WindowBg, bg);
    PushStyleColor(ImGuiCol_Border, rule);
    PushStyleColor(ImGuiCol_Button, 0u);
    PushStyleColor(ImGuiCol_ButtonHovered, 0u);
    PushStyleColor(ImGuiCol_ButtonActive, 0u);
    PushStyleColor(ImGuiCol_ScrollbarBg, bg);
    PushStyleColor(ImGuiCol_ScrollbarGrab, rule);
    PushStyleColor(ImGuiCol_ScrollbarGrabHovered, activeEdge);
    PushStyleColor(ImGuiCol_ScrollbarGrabActive, ember);
    PushStyleColor(ImGuiCol_NavCursor, ember);
    font(regular, 16);
    if (Begin("Shader Loader###rddragon-library", nullptr,
              ImGuiWindowFlags_NoTitleBar | ImGuiWindowFlags_NoMove | ImGuiWindowFlags_AlwaysAutoResize |
                  ImGuiWindowFlags_NoSavedSettings | ImGuiWindowFlags_NoCollapse)) {
        header(w);
        bool divider = false;
        int index = 0;
        for (const auto &item : w.rows) {
            const auto op = item.command.action;
            if (op == Action::None) {
                message(item);
                continue;
            }
            if (!divider && (op == Action::Import || op == Action::AskRestart || op == Action::Activate)) {
                space(6);
                line();
                space(11);
                divider = true;
            }
            if (action(item, index++) && w.queued.action == Action::None)
                w.queued = item.command;
        }
    }
    End();
    PopFont();
    PopStyleColor(10);
    PopStyleVar(5);
}
} // namespace rddragon
