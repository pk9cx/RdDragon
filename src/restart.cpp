#include <algorithm>
#include <cerrno>
#include "library.hpp"
#include <cstring>
#include <fcntl.h>
#include <unistd.h>
#include <sys/wait.h>
namespace rddragon {
namespace {
struct Launch {
    std::vector<string> args;
    string profile, ticket;
    pid_t child = -1;
    unsigned serial = 0;
    std::vector<pid_t> retired;
    bool initialized = false;
};
Launch plan;
string resolve(const string &link) {
    char path[4096];
    ssize_t n = readlink(link.c_str(), path, sizeof path);
    return n > 0 && n < ssize_t(sizeof path) && path[0] == '/' ? string(path, n) : string{};
}
bool supported() {
    string exe = resolve("/proc/self/exe");
    if (!ends(exe, "/mcpelauncher-client") || access("/bin/sh", X_OK) || access("/bin/sleep", X_OK) ||
        access("/bin/rm", X_OK))
        return false;
    int fd = open(root, O_RDONLY | O_DIRECTORY | O_CLOEXEC);
    if (fd < 0)
        return false;
    plan.profile = resolve("/proc/self/fd/" + std::to_string(fd));
    close(fd);
    if (plan.profile.empty())
        return false;
    File f(fopen("/proc/self/cmdline", "rb"), fclose);
    if (!f)
        return false;
    string data(65536, 0);
    auto n = fread(data.data(), 1, data.size(), f.get());
    if (!n || n == data.size() || data[n - 1] != 0)
        return false;
    data.resize(n);
    std::vector<string> args{exe};
    bool game = false;
    // Do not replay imports, links, sign-in actions or unknown arguments.
    for (size_t i = data.find('\0') + 1; i < n;) {
        string a = data.c_str() + i;
        i += a.size() + 1;
        if (a == "-dg" || a == "--game-dir" || a == "-dd" || a == "--data-dir" || a == "-dc" ||
            a == "--cache-dir" || a == "-ww" || a == "--width" || a == "-wh" || a == "--height" ||
            a == "-m" || a == "--mods") {
            if (i >= n || !data[i])
                return false;
            if (a == "-dg" || a == "--game-dir")
                game = true;
            args.push_back(a);
            args.emplace_back(data.c_str() + i);
            i += args.back().size() + 1;
        } else if (a == "-fes" || a == "--force-opengles" || a == "-df" || a == "--disable-fmod" ||
                   a == "-et" || a == "--emulate-touch" || a == "-tp" || a == "--texture-patch")
            args.push_back(a);
        else if ((a == "0" || a == "1") && (args.back() == "-tp" || args.back() == "--texture-patch"))
            args.push_back(a);
        else if (a != "-si" && a != "--stdin-import")
            return false;
    }
    if (!game)
        return false;
    plan.args = std::move(args);
    return true;
}
// The script is constant. Pass all paths and arguments as positional parameters.
// Wait at most three minutes. Removing the ticket cancels the attempt.
constexpr char waitScript[] = R"sh(
pid=$1
ticket=$2
pending=$3
shift 3
i=0
while [ -d "/proc/$pid" ]; do
    if IFS= read -r state 2>/dev/null < "/proc/$pid/stat"; then
        case "$state" in *") Z "*) break ;; esac
    fi
    [ -f "$ticket" ] || exit 0
    i=$((i+1))
    if [ "$i" -ge 720 ]; then /bin/rm -f -- "$ticket"; exit 0; fi
    /bin/sleep 0.25 || exit 1
done
[ -f "$ticket" ] && /bin/rm -- "$ticket" || exit 0
[ -f "$pending" ] || exit 0
exec "$@" </dev/null >/dev/null 2>&1
)sh";
} // namespace
bool canReopen() {
    if (!plan.initialized) {
        plan.initialized = true;
        supported();
    }
    return !plan.args.empty();
}
bool hasWaiter() {
    auto finished = [](pid_t pid) {
        auto result = waitpid(pid, nullptr, WNOHANG);
        return result > 0 || (result < 0 && errno != EINTR);
    };
    auto &old = plan.retired;
    old.erase(std::remove_if(old.begin(), old.end(), finished), old.end());
    if (plan.child > 0 && finished(plan.child))
        plan.child = -1;
    return plan.child > 0 || !old.empty();
}
bool reopening() {
    hasWaiter();
    return plan.child > 0 && !plan.ticket.empty() && stamp(plan.ticket).inode;
}
void cancelReopen() {
    if (!plan.ticket.empty())
        unlink(plan.ticket.c_str());
    plan.ticket.clear();
    // A canceled helper can still be sleeping. Reap it asynchronously, and
    // never reuse its ticket for a second attempt in this client process.
    if (plan.child > 0) {
        plan.retired.push_back(plan.child);
        plan.child = -1;
    }
}
bool armReopen() {
    if (!canReopen() || reopening() || plan.child > 0)
        return false;
    string pid = std::to_string(getpid());
    const auto prefix = std::strlen(root);
    auto key = storage().directory.substr(prefix) + "/reopen-" + pid + "-" + std::to_string(++plan.serial);
    plan.ticket = string(root) + key;
    File ticket(fopen(plan.ticket.c_str(), "wx"), fclose);
    if (!ticket)
        return false;
    ticket.reset();
    std::vector<string> command{"/bin/sh",
                                "-c",
                                waitScript,
                                "RdDragon",
                                pid,
                                plan.profile + key,
                                plan.profile + storage().pending.substr(prefix)};
    command.insert(command.end(), plan.args.begin(), plan.args.end());
    std::vector<char *> args;
    for (auto &s : command)
        args.push_back(s.data());
    args.push_back(nullptr);
    auto argv = args.data();
    auto child = fork();
    if (child == 0) {
        execv("/bin/sh", argv);
        _exit(127);
    }
    if (child < 0) {
        cancelReopen();
        return false;
    }
    plan.child = child;
    return true;
}
} // namespace rddragon
