#include "picker.hpp"
#include <dlfcn.h>
#include <cstring>
#include <ctime>
#include <unistd.h>

namespace rddragon {
namespace {
constexpr char service[] = "org.freedesktop.portal.Desktop";
constexpr char desktop[] = "/org/freedesktop/portal/desktop";
constexpr char chooser[] = "org.freedesktop.portal.FileChooser";
constexpr char request[] = "org.freedesktop.portal.Request";
constexpr char unavailable[] = "Could not open the Linux file picker. Check xdg-desktop-portal and your "
                               "desktop's FileChooser backend.";

// These are Linux GIO calls, not Android NDK dependencies. The launcher provides
// access to the libraries inside the current process (including a Flatpak runtime).
// Use only the C ABI, and release all returned allocations with GLib.
struct Context;
struct Connection;
struct Variant;
struct Error {
    unsigned domain;
    int code;
    char *message;
};
using Signal = void (*)(Connection *, const char *, const char *, const char *, const char *, Variant *,
                        void *);
using Destroy = void (*)(void *);
struct Gio {
    Context *(*g_main_context_new)();
    void (*g_main_context_push_thread_default)(Context *);
    void (*g_main_context_pop_thread_default)(Context *);
    void (*g_main_context_unref)(Context *);
    int (*g_main_context_iteration)(Context *, int);
    char *(*g_dbus_address_get_for_bus_sync)(int, void *, Error **);
    Connection *(*g_dbus_connection_new_for_address_sync)(const char *, unsigned, void *, void *, Error **);
    int (*g_dbus_connection_is_closed)(Connection *);
    int (*g_dbus_connection_close_sync)(Connection *, void *, Error **);
    unsigned (*g_dbus_connection_signal_subscribe)(Connection *, const char *, const char *, const char *,
                                                   const char *, const char *, unsigned, Signal, void *,
                                                   Destroy);
    void (*g_dbus_connection_signal_unsubscribe)(Connection *, unsigned);
    Variant *(*g_dbus_connection_call_sync)(Connection *, const char *, const char *, const char *,
                                            const char *, Variant *, const char *, unsigned, int, void *,
                                            Error **);
    Variant *(*g_variant_new_parsed)(const char *, ...);
    void (*g_variant_get)(Variant *, const char *, ...);
    int (*g_variant_lookup)(Variant *, const char *, const char *, ...);
    const char *(*g_variant_get_type_string)(Variant *);
    void (*g_variant_unref)(Variant *);
    char *(*g_filename_from_uri)(const char *, char **, Error **);
    void (*g_strfreev)(char **);
    void (*g_object_unref)(void *);
    void (*g_free)(void *);
    void (*g_error_free)(Error *);

    bool load() {
        auto api = dlopen("libmcpelauncher_mod.so", RTLD_NOW);
        if (!api)
            return false;
        auto open = reinterpret_cast<void *(*)(const char *, int)>(dlsym(api, "mcpelauncher_host_dlopen"));
        auto symbol =
            reinterpret_cast<void *(*)(void *, const char *)>(dlsym(api, "mcpelauncher_host_dlsym"));
        if (!open || !symbol)
            return false;
        // Keep GIO resident. Its worker threads and type system outlive the request.
        auto lib = open("libgio-2.0.so.0", RTLD_NOW | RTLD_LOCAL);
        if (!lib)
            return false;
#define RESOLVE(fn)                                                                                        \
    if (!(fn = reinterpret_cast<decltype(fn)>(symbol(lib, #fn))))                                          \
    return false
        RESOLVE(g_main_context_new);
        RESOLVE(g_main_context_push_thread_default);
        RESOLVE(g_main_context_pop_thread_default);
        RESOLVE(g_main_context_unref);
        RESOLVE(g_main_context_iteration);
        RESOLVE(g_dbus_address_get_for_bus_sync);
        RESOLVE(g_dbus_connection_new_for_address_sync);
        RESOLVE(g_dbus_connection_is_closed);
        RESOLVE(g_dbus_connection_close_sync);
        RESOLVE(g_dbus_connection_signal_subscribe);
        RESOLVE(g_dbus_connection_signal_unsubscribe);
        RESOLVE(g_dbus_connection_call_sync);
        RESOLVE(g_variant_new_parsed);
        RESOLVE(g_variant_get);
        RESOLVE(g_variant_lookup);
        RESOLVE(g_variant_get_type_string);
        RESOLVE(g_variant_unref);
        RESOLVE(g_filename_from_uri);
        RESOLVE(g_strfreev);
        RESOLVE(g_object_unref);
        RESOLVE(g_free);
        RESOLVE(g_error_free);
#undef RESOLVE
        return true;
    }
};
Gio gio{};
int64_t seconds() {
    timespec t{};
    clock_gettime(CLOCK_MONOTONIC, &t);
    return t.tv_sec;
}
struct Dialog {
    Context *context = gio.g_main_context_new();
    Connection *bus = nullptr;
    unsigned subscription = 0;
    string handle, selected, error;
    bool finished = false;
    Dialog() { gio.g_main_context_push_thread_default(context); }
    ~Dialog() {
        if (subscription)
            gio.g_dbus_connection_signal_unsubscribe(bus, subscription);
        if (bus) {
            gio.g_dbus_connection_close_sync(bus, nullptr, nullptr);
            gio.g_object_unref(bus);
        }
        gio.g_main_context_pop_thread_default(context);
        gio.g_main_context_unref(context);
    }
    bool connect() {
        // Private connection so this request cannot affect the launcher's own D-Bus clients.
        constexpr int session = 2;
        constexpr unsigned client = 1, messageBus = 8;
        auto address = gio.g_dbus_address_get_for_bus_sync(session, nullptr, nullptr);
        if (!address)
            return false;
        bus = gio.g_dbus_connection_new_for_address_sync(address, client | messageBus, nullptr, nullptr,
                                                         nullptr);
        gio.g_free(address);
        return bus != nullptr;
    }
    void readSelection(Variant *dict) {
        char **uris = nullptr;
        if (!gio.g_variant_lookup(dict, "uris", "^as", &uris)) {
            error = "The file picker did not return a file.";
            return;
        }
        char *file = nullptr;
        if (uris[0] && !uris[1]) {
            string_view uri(uris[0]);
            if ((uri.rfind("file:///", 0) == 0 || uri.rfind("file://localhost/", 0) == 0) &&
                uri.find_first_of("?#") == string_view::npos)
                file = gio.g_filename_from_uri(uris[0], nullptr, nullptr);
        }
        gio.g_strfreev(uris);
        if (file) {
            selected = file;
            gio.g_free(file);
        }
        auto name = lower(selected);
        if (name.empty() || name.front() != '/' || (!ends(name, ".mcpack") && !ends(name, ".zip")))
            error = "Choose one local .mcpack or .zip file.";
        else if (!stamp(selected).inode || access(selected.c_str(), R_OK))
            error = "Cannot read the selected file. Check its permissions or the Flatpak document portal.";
    }
    static void response(Connection *, const char *, const char *path, const char *, const char *,
                         Variant *params, void *data) {
        auto &d = *static_cast<Dialog *>(data);
        if (d.finished || d.handle != path)
            return;
        d.finished = true;
        if (strcmp(gio.g_variant_get_type_string(params), "(ua{sv})") != 0) {
            d.error = "Invalid response from the Linux file picker.";
            return;
        }
        unsigned status;
        Variant *results;
        gio.g_variant_get(params, "(u@a{sv})", &status, &results);
        if (status == 0)
            d.readSelection(results);
        else if (status != 1)
            d.error = "File selection failed. Try Import RD again.";
        gio.g_variant_unref(results);
    }
    bool open() {
        // Subscribe before OpenFile. The private context dispatches even an immediate
        // Response only after we know the actual request path from the method reply.
        subscription = gio.g_dbus_connection_signal_subscribe(bus, service, request, "Response", nullptr,
                                                              nullptr, 0, response, this, nullptr);
        if (!subscription)
            return false;
        // One dialog per private connection. Never interpolate user paths or shell commands.
        auto params = gio.g_variant_new_parsed(
            "('', 'RdDragon • Import RD', {"
            "'handle_token': <'rddragon_import'>, 'multiple': <false>, 'directory': <false>,"
            "'accept_label': <'Import'>, 'filters': <[('RenderDragon packs', ["
            "(uint32 0, '*.mcpack'), (uint32 0, '*.zip'), (uint32 0, '*.MCPACK'), (uint32 0, '*.ZIP'),"
            "(uint32 0, '*.[mM][cC][pP][aA][cC][kK]'), (uint32 0, '*.[zZ][iI][pP]')])]>"
            "})");
        Error *failure = nullptr;
        auto reply = gio.g_dbus_connection_call_sync(bus, service, desktop, chooser, "OpenFile", params,
                                                     "(o)", 0, 15000, nullptr, &failure);
        if (!reply) {
            if (failure) {
                WARN("FileChooser.OpenFile failed: %s", failure->message);
                gio.g_error_free(failure);
            }
            return false;
        }
        const char *path = nullptr;
        gio.g_variant_get(reply, "(&o)", &path);
        handle = path;
        gio.g_variant_unref(reply);
        return !handle.empty();
    }
    void close() {
        auto reply = gio.g_dbus_connection_call_sync(bus, service, handle.c_str(), request, "Close",
                                                     nullptr, nullptr, 0, 2000, nullptr, nullptr);
        if (reply)
            gio.g_variant_unref(reply);
    }
};
} // namespace

string choosePack(string &path, const std::atomic<ImportPhase> &phase) {
    static const bool ready = gio.load();
    if (!ready)
        return "Linux file picker unavailable. Check GIO (libgio-2.0.so.0) and the launcher mod API.";
    Dialog dialog;
    if (!dialog.connect())
        return "Cannot reach the desktop session bus. Check D-Bus and restart the launcher.";
    if (phase.load() != ImportPhase::Choosing)
        return {};
    if (!dialog.open())
        return unavailable;
    const auto deadline = seconds() + 600;
    while (!dialog.finished) {
        if (gio.g_dbus_connection_is_closed(dialog.bus))
            return "Lost connection to the Linux file picker. Try Import RD again.";
        if (phase.load() != ImportPhase::Choosing || seconds() >= deadline) {
            dialog.close();
            return phase.load() == ImportPhase::Choosing ? "File selection timed out. Try Import RD again."
                                                         : "";
        }
        // Only this worker waits, and only while the desktop dialog is open.
        if (!gio.g_main_context_iteration(dialog.context, false))
            usleep(50000);
    }
    path = std::move(dialog.selected);
    return dialog.error;
}
} // namespace rddragon
