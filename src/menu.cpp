#include <pthread.h>
#include "picker.hpp"
#include "library.hpp"
#include "panel.hpp"
#include "rddragon.hpp"
#include <algorithm>
#include <cstring>
#include <ctime>
#include <dlfcn.h>
#include "supervisor.hpp"

namespace rddragon {
namespace {
// x86_64 client ABI from imgui_ui.h. The largest union member occupies 40 bytes.
struct Entry {
    const char *name;
    void *ctx;
    bool (*isSelected)(void *);
    void (*click)(void *);
    size_t length;
    Entry *children;
};
struct Control {
    struct Button {
        const char *label;
        void *ctx;
        void (*click)(void *);
    };
    struct Text {
        const char *label;
        int size;
    };
    int type;
    union {
        Button button;
        Text text;
        void *reserved[5];
    };
};
static_assert(sizeof(Control) == 48 && sizeof(Entry) == 48);
using Show = void (*)(const char *, int, void *, void (*)(void *), int, Control *);
using Close = void (*)(const char *);
Show show = nullptr;
Close closeWindow = nullptr;
ExitGame exitGame = nullptr;
Control label(const char *value, int size = 0) {
    Control c{};
    c.type = 3;
    c.text = {value, size};
    return c;
}
constexpr char title[] = "RdDragon • Shader Loader";
bool nativePanel = false, supervised = false;
constexpr int64_t startupMs = 11000;
int64_t portableReadyAt = 0;
int64_t monotonicMs() {
    timespec ts{};
    clock_gettime(CLOCK_MONOTONIC, &ts);
    return int64_t(ts.tv_sec) * 1000 + ts.tv_nsec / 1000000;
}
// The launcher holds activeWindowsLock while calling onClick and onClose.
// These callbacks only record intent. Rebuild controls on the next swap,
// before the launcher renders ImGui again.
struct Loader {
    Catalog catalog;
    Stamp observed;
    Choice choice;
    string error, session;
    size_t page = 0;
    int64_t nextCheck = 0, replyDeadline = 0, prepareUntil = 0;
    bool visible = false, waiting = false, importing = false, valid = false;
    int secondsLeft = 0;
    bool queuedRestart = false;
    bool confirm = false, restartSent = false, watching = false;
};
Loader ui;
int secondsUntilRestart() {
    // A supervisor starts the game before the mod is loaded. Portable clients
    // count from preinit. Neither timer starts when the user clicks a button.
    auto deadline = ui.catalog.restartAfterMs;
    if (deadline <= 0 || deadline > portableReadyAt + startupMs)
        deadline = portableReadyAt;
    auto left = deadline - monotonicMs();
    return left <= 0 ? 0 : int((left + 999) / 1000);
}
void clearConfirmation() {
    ui.confirm = ui.queuedRestart = false;
    ui.secondsLeft = 0;
}
#include "picker.inc"
void enqueue(void *ptr) {
    if (panel.queued.action == Action::None)
        panel.queued = *static_cast<Command *>(ptr);
}
void hide(void *) {
    if (ui.prepareUntil) {
        ui.prepareUntil = 0;
        cancelReopen();
    }
    if (picker.busy)
        picker.cancel();
    if (nativePanel)
        closePanel();
    clearConfirmation();
    ui.visible = false;
    panel.queued = {};
}
void note(string caption, TextRole role = TextRole::Body) {
    panel.rows.push_back({std::move(caption), {}, role});
}
void button(string caption, Action action, size_t index = 0, bool selected = false) {
    panel.rows.push_back({std::move(caption), {action, index}, TextRole::Body, selected});
}
string display(string name) {
    for (auto &ch : name)
        if (ch == '#' || static_cast<unsigned char>(ch) < 32)
            ch = ' ';
    return name;
}
string describe(const Choice &selection) {
    auto *pack = ui.catalog.find(selection.id);
    string s = pack ? display(pack->name) : selection.id.substr(0, 8);
    if (!selection.variant.empty())
        s += " / " + display(selection.variant);
    return s;
}
constexpr size_t pageSize = 8;
void choose(const Item *pack) {
    ui.page = 0;
    ui.choice = {};
    if (!pack)
        return;
    ui.choice.id = pack->id;
    if (pack->variants.empty())
        return;
    const auto &current = ui.catalog.pending.id == pack->id ? ui.catalog.pending : ui.catalog.active;
    const auto &list = pack->variants;
    auto it = std::find(list.begin(), list.end(), current.id == pack->id ? current.variant : "default");
    if (it == list.end())
        it = list.begin();
    ui.choice.variant = *it;
    ui.page = size_t(it - list.begin()) / pageSize;
}
void options() {
    const auto &c = ui.catalog;
    const auto *pack = c.find(ui.choice.id);
    auto count = pack ? pack->variants.size() : c.packs.size();
    if (ui.page * pageSize >= count)
        ui.page = 0;
    if (pack) {
        note(display(pack->name), TextRole::Heading);
        note(count ? "Choose a variant" : "Default variant");
    } else {
        note("Installed shaders", TextRole::Section);
        if (!count)
            note("Use Import RD to add a .mcpack or .zip file.");
    }
    for (size_t i = ui.page * pageSize; i < std::min(count, (ui.page + 1) * pageSize); ++i) {
        if (pack) {
            const auto &v = pack->variants[i];
            button(display(v), Action::Variant, i, ui.choice.variant == v);
        } else {
            const auto &p = c.packs[i];
            button(display(p.name), Action::Choose, i, p.id == c.active.id);
        }
    }
    if (ui.page)
        button("Previous page", Action::Previous);
    if ((ui.page + 1) * pageSize < count)
        button("Next page", Action::Next);
    if (pack) {
        if (exitGame)
            button("Apply and restart", Action::AskRestart);
        else if (!supervised && canReopen())
            button("Apply and reopen on exit", Action::AskRestart);
        button("Activate on next launch", Action::Activate);
        button("Back to list", Action::List);
    } else {
        button("Import RD", Action::Import);
        if (c.pendingOp.empty() && !c.active.id.empty())
            button("Disable on next launch", Action::Disable);
        if (c.pendingOp.empty() && c.undo)
            button("Undo last change", Action::Undo);
    }
}
void draw() {
    const auto &c = ui.catalog;
    panel.rows.clear();
    if (!ui.error.empty())
        note(ui.error);
    if (picker.busy) {
        note("Import RD", TextRole::Heading);
        const auto phase = picker.phase.load();
        if (phase == ImportPhase::Canceling)
            note("Canceling file selection...");
        else if (phase == ImportPhase::Choosing) {
            note("Choose a .mcpack or .zip file in the Linux file picker.");
            button("Cancel import", Action::CancelPicker);
        } else {
            picker.showingExtraction = true;
            note("Checking and extracting the pack…");
        }
    } else if (!ui.valid) {
        button("Try again", Action::List);
    } else if (ui.waiting || c.busy) {
        note(ui.importing ? "Import RD" : "Shader Loader", TextRole::Heading);
        if (!c.busy && !ui.replyDeadline) {
            note("The RdDragon helper has not responded yet.");
            button("Check again", Action::List);
        } else if (ui.importing) {
            note("Choose a .mcpack or .zip file in the file picker.");
            note("The pack will appear here once imported.");
        } else {
            note("Waiting for RdDragon...");
        }
    } else if (ui.prepareUntil) {
        note("Preparing restart...", TextRole::Heading);
        button("Cancel change", Action::Cancel);
    } else if (c.restart) {
        note("Restarting Minecraft...", TextRole::Heading);
        note("Wait for the new window to open.");
    } else if (ui.queuedRestart) {
        note("Minecraft is loading.", TextRole::Heading);
        if (!ui.choice.id.empty())
            note(describe(ui.choice));
        note(string(exitGame ? "Restarting in " : "Reopening will be ready in ") +
             std::to_string(ui.secondsLeft) + " s.");
        note("Stay on the title screen.");
        button("Cancel restart", Action::Back);
    } else if (ui.confirm) {
        note(exitGame ? "Restart Minecraft?" : "Reopen Minecraft on exit?", TextRole::Heading);
        if (ui.secondsLeft)
            note("Minecraft is loading. Ready in " + std::to_string(ui.secondsLeft) + " s.");
        if (!ui.choice.id.empty())
            note(describe(ui.choice));
        note("Save and leave your world or server first.");
        if (!exitGame)
            note("After confirming, quit from the menu within 3 minutes. RdDragon will reopen this profile "
                 "once.");
        button(exitGame ? "I'm on the title screen. Restart" : "Confirm reopening", Action::ConfirmRestart);
        button("Back", Action::Back);
    } else {
        if (c.active.id.empty())
            note("No shader active", TextRole::Inactive);
        else
            note(describe(c.active), TextRole::Active);
        if (!c.message.empty())
            note(c.message);
        if (!c.pendingOp.empty()) {
            string next = c.pendingOp == "disable" ? "Disable" : "Restore previous selection";
            if (c.pendingOp == "activate")
                next = describe(c.pending);
            note("Next launch    " + next, TextRole::Pending);
            if (exitGame && ui.choice.id.empty())
                button("Restart now", Action::AskRestart);
            else if (!supervised && reopening())
                note("Quit from the menu within 3 minutes. RdDragon will reopen Minecraft.");
            else if (!supervised && canReopen() && ui.choice.id.empty())
                button("Reopen on exit", Action::AskRestart);
            else if (!exitGame)
                note("Save your world, quit Minecraft and reopen this profile.");
            button("Cancel change", Action::Cancel);
        }
        if (supervised || !reopening())
            options();
    }
    if (nativePanel) {
        panel.open = true;
        return;
    }
    if (closeWindow)
        button("Close", Action::Close);
    // Launcher controls need plain text and unique hidden IDs. show() copies the
    // labels, but button callbacks retain their command until the next redraw.
    std::vector<Control> controls;
    controls.reserve(panel.rows.size());
    for (auto &r : panel.rows) {
        Control ctrl{};
        if (r.command.action == Action::None) {
            if (r.role == TextRole::Active)
                r.caption.insert(0, "Active    ");
            ctrl = label(r.caption.c_str(), r.role == TextRole::Heading || r.role == TextRole::Section);
        } else {
            if (r.command.action == Action::Choose || r.command.action == Action::Variant) {
                if (r.command.action == Action::Variant)
                    r.caption.insert(0, r.selected ? "[x] " : "[ ] ");
                else if (r.selected)
                    r.caption += "  (active)";
                r.caption += "##rddragon" + std::to_string(r.command.index);
            }
            ctrl.button = {r.caption.c_str(), &r.command, enqueue};
        }
        controls.push_back(ctrl);
    }
    show(title, 0, nullptr, hide, int(controls.size()), controls.data());
}
void request(const char *op) {
    if (!supervised) {
        bool restart = strcmp(op, "activate_restart") == 0 || strcmp(op, "restart") == 0;
        if (!restart) {
            cancelReopen();
            ui.nextCheck = 0;
        }
        if (strcmp(op, "restart") != 0)
            ui.error = queueSelection(restart ? "activate" : op, ui.choice);
        if (ui.error.empty() && restart) {
            if (!armReopen())
                ui.error = "Reopening is unavailable. Your selection was saved.";
            else {
                ui.watching = true;
                if (exitGame)
                    ui.prepareUntil = monotonicMs() + 3000;
            }
        }
        loadLibrary(ui.catalog);
        choose(nullptr);
        return;
    }
    if (!supervisor::send(ui.session, op, ui.choice)) {
        ui.error = "Could not send the request to RdDragon.";
        return;
    }
    ui.waiting = true;
    ui.restartSent = strcmp(op, "activate_restart") == 0 || strcmp(op, "restart") == 0;
    ui.importing = strcmp(op, "import") == 0;
    choose(nullptr);
}
void apply(Command cmd) {
    const auto &c = ui.catalog;
    const auto *pack = c.find(ui.choice.id);
    switch (cmd.action) {
    case Action::AskRestart:
        ui.confirm = true;
        ui.secondsLeft = secondsUntilRestart();
        break;
    case Action::Back:
        clearConfirmation();
        break;
    case Action::ConfirmRestart:
        if (ui.confirm && (exitGame || (!supervised && canReopen()))) {
            ui.secondsLeft = secondsUntilRestart();
            if (ui.secondsLeft) {
                ui.queuedRestart = true;
                break;
            }
            clearConfirmation();
            request(pack ? "activate_restart" : "restart");
        }
        break;
    case Action::List:
        choose(nullptr);
        break;
    case Action::Import:
        if (supervised)
            request("import");
        else if (!picker.start())
            ui.error = "Could not start the Linux file picker.";
        break;
    case Action::CancelPicker:
        picker.cancel();
        break;
    case Action::Choose:
        if (cmd.index < c.packs.size())
            choose(&c.packs[cmd.index]);
        break;
    case Action::Variant:
        if (pack && cmd.index < pack->variants.size())
            ui.choice.variant = pack->variants[cmd.index];
        break;
    case Action::Activate:
        if (pack)
            request("activate");
        break;
    case Action::Disable:
        request("disable");
        break;
    case Action::Undo:
        request("undo");
        break;
    case Action::Cancel:
        request("cancel");
        break;
    case Action::Previous:
        if (ui.page)
            --ui.page;
        break;
    case Action::Next:
        ++ui.page;
        break;
    case Action::Close:
    case Action::None:
        break;
    }
}
void step() {
    Command cmd = panel.queued;
    panel.queued = {};
    if (ui.prepareUntil) {
        if (cmd.action == Action::Close || cmd.action == Action::Cancel) {
            ui.prepareUntil = 0;
            cancelReopen();
        } else {
            const bool ready = waiterReady();
            if (!ready && monotonicMs() < ui.prepareUntil)
                return;
            ui.prepareUntil = 0;
            if (ready && worldFilesClosed()) {
                ui.catalog.restart = true;
                draw();
                exitGame();
                return;
            }
            cancelReopen();
            ui.error = ready ? "Cannot verify that your world is closed. Save and exit to the title screen."
                             : "Reopening is unavailable. Your selection was saved.";
            draw();
            return;
        }
    }
    if (ui.watching && !supervised) {
        timespec now{};
        clock_gettime(CLOCK_MONOTONIC, &now);
        if (now.tv_sec >= ui.nextCheck) {
            ui.nextCheck = now.tv_sec + 1;
            if (!hasWaiter()) {
                ui.watching = false;
                if (!exitGame && ui.visible && cmd.action == Action::None && !ui.catalog.pendingOp.empty()) {
                    ui.error = "Time expired. Your selection is still saved.";
                    draw();
                }
            }
        }
    }
    if (!ui.visible && !ui.restartSent && !picker.busy && cmd.action == Action::None)
        return;
    // mod_init runs before GameActivity_onCreate. Resolve the stock client
    // path on opening the menu, not during every frame of gameplay.
    if (!exitGame && (cmd.action == Action::List || cmd.action == Action::Import) && canReopen())
        exitGame = activityExit();
    if (cmd.action == Action::Close && closeWindow) {
        hide(nullptr);
        if (!nativePanel)
            closeWindow(title);
        return;
    }
    // Only a visible restart confirmation needs a countdown. Redraw once per
    // second and submit the original selection once, through the normal checks.
    if (ui.confirm && ui.secondsLeft && cmd.action == Action::None) {
        auto left = secondsUntilRestart();
        if (left == ui.secondsLeft)
            return;
        ui.secondsLeft = left;
        if (left || !ui.queuedRestart) {
            draw();
            return;
        }
        cmd = {Action::ConfirmRestart};
    }
    if (cmd.action == Action::List || cmd.action == Action::Import)
        clearConfirmation();
    if (!supervised) {
        if (picker.busy) {
            if (cmd.action == Action::CancelPicker)
                picker.cancel();
            if (cmd.action == Action::List || cmd.action == Action::Import)
                ui.visible = true;
            const auto phase = picker.phase.load();
            if (phase != ImportPhase::Done) {
                if (ui.visible && (cmd.action != Action::None ||
                                   (phase == ImportPhase::Extracting && !picker.showingExtraction)))
                    draw();
                return;
            }
            picker.finish();
            if (!ui.visible)
                return;
            loadLibrary(ui.catalog);
            ui.error = picker.error;
            if (ui.error.empty()) {
                ui.catalog.message = picker.id.empty() ? "Import canceled." : "Import complete.";
                choose(ui.catalog.find(picker.id));
            }
            draw();
            return;
        }
        if (cmd.action == Action::None)
            return;
        ui.error.clear();
        ui.visible = true;
        ui.valid = true;
        if (cmd.action == Action::List || cmd.action == Action::Import) {
            if (cmd.action == Action::List)
                loadLibrary(ui.catalog);
            choose(nullptr);
        }
        apply(cmd);
        draw();
        return;
    }
    auto now = monotonicMs();
    if (cmd.action == Action::None && now < ui.nextCheck)
        return;
    ui.nextCheck = now + 200;
    const auto file = supervisor::catalogStamp();
    bool update = !(file == ui.observed);
    bool open = cmd.action == Action::List || cmd.action == Action::Import;
    if (!update && cmd.action == Action::None) {
        if (ui.replyDeadline && now >= ui.replyDeadline) {
            ui.replyDeadline = 0;
            draw();
        }
        return;
    }
    ui.visible = true;
    ui.error.clear();
    if (open || update) {
        ui.replyDeadline = 0;
        Catalog catalog;
        ui.observed = file;
        ui.valid =
            supervisor::readCatalog(file, catalog) && (ui.session.empty() || catalog.session == ui.session);
        if (!ui.valid) {
            ui.error = "Session unavailable. Reopen this profile in the launcher.";
            draw();
            return;
        }
        ui.session = catalog.session;
        clearConfirmation();
        ui.catalog = std::move(catalog);
        ui.waiting = !supervisor::available();
        bool finished = !ui.waiting && !ui.catalog.busy;
        if (finished && ui.restartSent) {
            ui.restartSent = false;
            if (ui.catalog.restart && exitGame) {
                draw();
                exitGame();
                return;
            }
        }
        choose(finished && ui.importing ? ui.catalog.find(ui.catalog.focus) : nullptr);
        if (finished)
            ui.importing = false;
        // Discard button indices when the catalog changes.
        if (cmd.action != Action::Import)
            cmd = {};
    }
    if (ui.valid && !ui.waiting && !ui.catalog.busy)
        apply(cmd);
    if (ui.waiting && !ui.catalog.busy)
        ui.replyDeadline = now + 10000;
    draw();
}
void frame(void *, void *display, void *surface) {
    step();
    if (!nativePanel || !ui.visible)
        return;
    if (!renderPanel(display, surface)) {
        WARN("GLES panel unavailable. Using launcher controls.");
        closePanel();
        nativePanel = false;
        draw();
    } else if (!panel.open)
        hide(nullptr);
}
bool off(void *) {
    return false;
}
} // namespace
void beginStartupDelay() {
    portableReadyAt = monotonicMs() + startupMs;
}
void setupMenu() {
    void *api = dlopen("libmcpelauncher_menu.so", RTLD_NOW);
    using Add = void (*)(size_t, Entry *);
    auto add = api ? reinterpret_cast<Add>(dlsym(api, "mcpelauncher_addmenu")) : nullptr;
    if (!add) {
        INFO("ImGui unavailable. Check the game log.");
        return;
    }
    show = reinterpret_cast<Show>(dlsym(api, "mcpelauncher_show_window"));
    void *window = dlopen("libmcpelauncher_gamewindow.so", RTLD_NOW);
    using AddSwap = void (*)(void *, void (*)(void *, void *, void *));
    auto swap = window ? reinterpret_cast<AddSwap>(dlsym(window, "game_window_add_swap_buffers_callback"))
                       : nullptr;
    if (!swap) {
        WARN("Drawing API unavailable. Active packs will continue to work.");
        return;
    }
    if (!show) {
        WARN("This client does not support the RdDragon panel.");
        return;
    }
    nativePanel = connectPanel(window);
    closeWindow = reinterpret_cast<Close>(dlsym(api, "mcpelauncher_close_window"));
    exitGame = reinterpret_cast<ExitGame>(dlsym(api, "lunar_request_exit_v1"));
    supervised = exitGame && supervisor::catalogStamp().inode;
    // The native exit callback also works with our one-shot portable relauncher.
    if (!supervised && exitGame && !canReopen())
        exitGame = nullptr;
    static Command import{Action::Import}, list{Action::List};
    static Entry commands[] = {{"Import RD", &import, off, enqueue, 0, nullptr},
                               {"Shader Loader", &list, off, enqueue, 0, nullptr}};
    static Entry menu = {"RdDragon", nullptr, off, [](void *) {}, std::size(commands), commands};
    swap(nullptr, frame);
    add(1, &menu);
    INFO("Import RD and Shader Loader available | custom panel %s | supervisor %s",
         nativePanel ? "yes" : "no", supervised ? "yes" : "no");
}
} // namespace rddragon
