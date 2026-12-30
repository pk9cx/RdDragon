#pragma once
#include "rddragon.hpp"
namespace rddragon {
struct Choice {
    string id, variant;
};
struct Item {
    string id, name;
    std::vector<string> variants;
    Version version{};
};
struct Catalog {
    string session, message, focus, pendingOp;
    int64_t restartAfterMs = 0;
    bool busy = false, undo = false, restart = false;
    Choice active, pending;
    std::vector<Item> packs;
    const Item *find(const string &id) const {
        for (const auto &p : packs)
            if (p.id == id)
                return &p;
        return nullptr;
    }
};
struct Storage {
    string directory, pending, previous;
};
const Storage &storage();
using RegisterHook = void (*)(const char *, void *, void **);
using ExitGame = void (*)();
void observeGameActivity(RegisterHook reg);
ExitGame activityExit();
bool canReopen();
bool hasWaiter();
bool reopening();
bool armReopen();
bool waiterReady();
bool worldFilesClosed();
void cancelReopen();
bool looksAndroid(const string &path);
void loadLibrary(Catalog &c);
void commitAtStart(Version game);
string queueSelection(const string &op, const Choice &choice);
bool validId(const string &id);
string importPack(const string &path, string &id);
string publishPack(const string &staging, string &id);
bool saveAtomic(const string &path, const string &data);
bool makeDir(const string &path);
} // namespace rddragon
