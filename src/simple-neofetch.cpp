// simple-neofetch — a neofetch clone written in C++17 (single-file, single-binary).
//
// 参考 neofetch 实现：系统信息展示 + 发行版 ASCII logo + ANSI 颜色 + 配置文件。
// 默认开启全部功能；可通过 ~/.config/simple-neofetch（或 /etc/simple-neofetch.conf）
// 显式开关各项功能，也支持命令行参数覆盖。
//
// 编译（无第三方依赖）：
//   g++ -std=c++17 -O2 -Wall -Wextra -o simple-neofetch simple-neofetch.cpp
// 安装：
//   install -m 755 simple-neofetch /usr/local/bin/simple-neofetch   # 或 /usr/bin

#include <algorithm>
#include <arpa/inet.h>
#include <cctype>
#include <cstdio>
#include <cstdlib>
#include <cstring>
#include <dirent.h>
#include <filesystem>
#include <fstream>
#include <ifaddrs.h>
#include <iostream>
#include <net/if.h>
#include <netinet/in.h>
#include <pwd.h>
#include <sstream>
#include <string>
#include <sys/stat.h>
#include <sys/statvfs.h>
#include <sys/utsname.h>
#include <unistd.h>
#include <unordered_map>
#include <unordered_set>
#include <vector>

namespace fs = std::filesystem;

// ---------------------------------------------------------------------------
// 小工具
// ---------------------------------------------------------------------------

static std::string trim(const std::string& s) {
    size_t b = 0, e = s.size();
    while (b < e && std::isspace((unsigned char)s[b])) b++;
    while (e > b && std::isspace((unsigned char)s[e - 1])) e--;
    return s.substr(b, e - b);
}

static std::string toLower(std::string s) {
    std::transform(s.begin(), s.end(), s.begin(),
                   [](unsigned char c) { return std::tolower(c); });
    return s;
}

static std::string stripQuotes(const std::string& s) {
    std::string t = trim(s);
    if (t.size() >= 2 && (t.front() == '"' || t.front() == '\'') && t.back() == t.front())
        return t.substr(1, t.size() - 2);
    return t;
}

static std::vector<std::string> split(const std::string& s, const std::string& seps) {
    std::vector<std::string> out;
    std::string cur;
    for (char c : s) {
        if (seps.find(c) != std::string::npos) {
            if (!cur.empty()) out.push_back(cur);
            cur.clear();
        } else {
            cur += c;
        }
    }
    if (!cur.empty()) out.push_back(cur);
    return out;
}

static std::string readFile(const std::string& path) {
    std::ifstream f(path);
    if (!f) return "";
    std::ostringstream ss;
    ss << f.rdbuf();
    return ss.str();
}

static std::string execCmd(const std::string& cmd) {
    std::string out;
    char buf[512];
    FILE* p = popen(cmd.c_str(), "r");
    if (!p) return out;
    while (fgets(buf, sizeof(buf), p)) out += buf;
    pclose(p);
    return out;
}

// /proc/<pid>/comm —— 进程名（单行，无换行）
static std::string commOf(pid_t pid) {
    std::string c = trim(readFile("/proc/" + std::to_string(pid) + "/comm"));
    return c;
}

// /proc/<pid>/status 中的 PPid:
static pid_t ppidOf(pid_t pid) {
    std::string st = readFile("/proc/" + std::to_string(pid) + "/status");
    std::istringstream in(st);
    std::string line;
    while (std::getline(in, line)) {
        if (line.rfind("PPid:", 0) == 0)
            return (pid_t)std::strtol(trim(line.substr(5)).c_str(), nullptr, 10);
    }
    return -1;
}

static bool dirExists(const std::string& p) {
    struct stat st {};
    return stat(p.c_str(), &st) == 0 && S_ISDIR(st.st_mode);
}
static bool fileExists(const std::string& p) {
    struct stat st {};
    return stat(p.c_str(), &st) == 0 && S_ISREG(st.st_mode);
}

// 统计 path 下第一层目录数量
static size_t countTopDirs(const std::string& path) {
    if (!dirExists(path)) return 0;
    size_t n = 0;
    DIR* d = opendir(path.c_str());
    if (!d) return 0;
    struct dirent* e;
    while ((e = readdir(d))) {
        if (e->d_name[0] == '.') continue;
        if (e->d_type == DT_DIR) n++;
        else {
            std::string full = path + "/" + e->d_name;
            struct stat st {};
            if (stat(full.c_str(), &st) == 0 && S_ISDIR(st.st_mode)) n++;
        }
    }
    closedir(d);
    return n;
}

static bool processRunning(const std::string& comm) {
    DIR* d = opendir("/proc");
    if (!d) return false;
    struct dirent* e;
    while ((e = readdir(d))) {
        if (e->d_name[0] < '0' || e->d_name[0] > '9') continue;
        if (commOf((pid_t)std::strtol(e->d_name, nullptr, 10)) == comm) {
            closedir(d);
            return true;
        }
    }
    closedir(d);
    return false;
}

// ---------------------------------------------------------------------------
// ANSI 颜色
// ---------------------------------------------------------------------------
static const char* RST = "\033[0m";
// c: 0-7 普通色，8-15 亮色（加粗实现）
static std::string fg(int c, bool enabled) {
    if (!enabled) return "";
    if (c >= 8) return "\033[1;3" + std::to_string(c - 8) + "m";
    return "\033[3" + std::to_string(c) + "m";
}
static std::string bold(bool enabled) { return enabled ? "\033[1m" : ""; }

// ---------------------------------------------------------------------------
// ASCII logo 表
// ---------------------------------------------------------------------------
struct Logo {
    std::string name;
    std::vector<std::string> lines;
    std::vector<int> colors;  // 每行颜色（0-7 或 8-15）；可少于行数，不足循环取最后一个
    Logo(std::string n, std::vector<std::string> l, std::vector<int> c)
        : name(std::move(n)), lines(std::move(l)), colors(std::move(c)) {}
};

static std::vector<Logo> buildLogos() {
    std::vector<Logo> logos;
    logos.emplace_back("ubuntu", std::vector<std::string>{
        "            .-/+oossssoo+/-.",
        "        `:+ssssssssssssssssss+:`",
        "      -+ssssssssssssssssssyyssss+-",
        "    .ossssssssssssssssssdMMMNysssso.",
        "   /ssssssssssshdmmNNmmyNMMMMhssssss/",
        "  +sssssssshmdyyyyyyyyyhmNMMMMMNyysss+",
        " /ssssssshdmmNNNNNNNmhysssshmNNMMMyysss/",
        "+ssssssshmNNMMMMmmNMMMMMMMNhssssssyysss+",
        ":ssssssshNMMMMMMMMMMMMMMMNhsssssssyyysss:",
        "+ssssssshmNNMMMMmmNMMMMMMMNhssssssyysss+",
        " /ssssssshdmmNNNNNNNmhysssshmNNMMMyysss/",
        "  +sssssssshmdyyyyyyyyyhmNMMMMMNyysss+",
        "   /ssssssssssshdmmNNmmyNMMMMhssssssso/",
        "    .ossssssssssssssssssdMMMNysssso.",
        "      -+ssssssssssssssssssyyssss+-",
        "        `:+ssssssssssssssssss+:`",
        "            .-/+oossssoo+/-.",
    }, std::vector<int>{3, 11, 11, 11, 11, 3, 3, 3, 3, 3, 3, 3, 11, 11, 11, 11, 3});

    logos.emplace_back("linux", std::vector<std::string>{
        "            .--.",
        "           |o_o |",
        "           |:_/ |",
        "          //   \\ \\",
        "         (|     | )",
        "        /'\\_   _/`\\",
        "        \\___)=(___/",
    }, std::vector<int>{7, 7, 7, 7, 7, 7, 7});

    logos.emplace_back("arch", std::vector<std::string>{
        "                   /\\",
        "                  /  \\",
        "                 /\\   \\",
        "                /      \\",
        "               /   ,.   \\",
        "              /   ';;'   \\",
        "             /            \\",
        "            /              \\",
    }, std::vector<int>{6, 6, 6, 6, 4, 4, 4, 4});

    logos.emplace_back("debian", std::vector<std::string>{
        "   _______",
        "  / ____ \\",
        " / /    \\ \\",
        "| |  ()  | |",
        " \\ \\____/ /",
        "  \\______/",
    }, std::vector<int>{1, 1, 1, 1, 1, 1});

    logos.emplace_back("fedora", std::vector<std::string>{
        "          /^\\",
        "         |   |",
        "        /     \\",
        "       |       |",
        "      /    ^    \\",
        "     |  >  |  <  |",
        "    /  ^       ^  \\",
        "   |               |",
        "  /_________________\\",
    }, std::vector<int>{4, 4, 4, 4, 4, 4, 4, 4, 4});

    logos.emplace_back("manjaro", std::vector<std::string>{
        "      /\\",
        "     /  \\",
        "    / /\\ \\",
        "   / /  \\ \\",
        "  /_/    \\_\\",
    }, std::vector<int>{2, 2, 2, 2, 2});

    logos.emplace_back("mint", std::vector<std::string>{
        "    .------.",
        "   /        \\",
        "  |  ()  ()  |",
        "   \\        /",
        "    `------'",
    }, std::vector<int>{2, 2, 2, 2, 2});

    logos.emplace_back("pop", std::vector<std::string>{
        "    .------.",
        "   /        \\",
        "  |  o    o  |",
        "   \\        /",
        "    `------'",
    }, std::vector<int>{6, 6, 6, 6, 6});

    logos.emplace_back("kali", std::vector<std::string>{
        "   ,.,.",
        "  ,;.;;,",
        " ;;;;;;;;",
        "  `;;;'",
        "   `.'",
    }, std::vector<int>{4, 4, 4, 4, 4});

    logos.emplace_back("elementary", std::vector<std::string>{
        "    .------.",
        "   /  ____  \\",
        "  |  /    \\  |",
        "  | |      | |",
        "  |  \\____/  |",
        "   \\        /",
        "    `------'",
    }, std::vector<int>{4, 4, 4, 4, 4, 4, 4});

    logos.emplace_back("zorin", std::vector<std::string>{
        "   .--------.",
        "  /  .----.  \\",
        " |  /      \\  |",
        " |  \\      /  |",
        "  \\  `----'  /",
        "   `--------'",
    }, std::vector<int>{6, 6, 6, 6, 6, 6});

    logos.emplace_back("opensuse", std::vector<std::string>{
        "     ,___,",
        "   {o,o}",
        "   /)_)",
        "    \" \"",
    }, std::vector<int>{2, 2, 2, 2});

    logos.emplace_back("gentoo", std::vector<std::string>{
        "   _-----_",
        "  /       \\",
        " |  o   o  |",
        "  \\  ---  /",
        "   `-----'",
    }, std::vector<int>{5, 5, 5, 5, 5});

    logos.emplace_back("alpine", std::vector<std::string>{
        "     /\\",
        "    /  \\",
        "   / /\\ \\",
        "  / /  \\ \\",
        " /_/    \\_\\",
    }, std::vector<int>{4, 4, 4, 4, 4});

    logos.emplace_back("centos", std::vector<std::string>{
        "    ______",
        "   /      \\",
        "  |  () () |",
        "   \\______/",
    }, std::vector<int>{4, 4, 4, 4});

    logos.emplace_back("nixos", std::vector<std::string>{
        "  /\\  /\\",
        " /  \\/  \\",
        " \\  /\\  /",
        "  \\/  \\/",
    }, std::vector<int>{6, 6, 6, 6});

    logos.emplace_back("void", std::vector<std::string>{
        "    o",
        "   o o",
        "  o   o",
        " o     o",
        "o       o",
    }, std::vector<int>{2, 2, 2, 2, 2});

    logos.emplace_back("darwin", std::vector<std::string>{
        "    .-.",
        "   /   \\",
        "  |  o  |",
        "   \\   /",
        "    `-'",
    }, std::vector<int>{7, 7, 7, 7, 7});

    logos.emplace_back("windows", std::vector<std::string>{
        " +--+ +--+",
        " |  | |  |",
        " +--+ +--+",
        " |  | |  |",
        " +--+ +--+",
    }, std::vector<int>{6, 6, 6, 6, 6});
    return logos;
}

// ---------------------------------------------------------------------------
// 配置
// ---------------------------------------------------------------------------
struct Options {
    bool ascii = true;          // 是否显示 ASCII logo
    std::string asciiDistro = "auto";  // auto | 发行版名 | none
    std::vector<int> asciiColors;      // 自定义 logo 颜色（空 = 用默认）
    bool color = true;          // ANSI 颜色
    std::vector<std::string> info;     // 空 = 全部
};

static const std::vector<std::string> kDefaultInfo = {
    "title", "os", "host", "kernel", "uptime", "packages", "shell",
    "resolution", "de", "wm", "wmtheme", "theme", "icons", "terminal",
    "terminal_font", "cpu", "gpu", "memory", "disk", "battery", "local_ip",
};

// 解析一行 "key = value"（# 开头为注释，支持行内注释）
static void parseConfigLine(const std::string& raw, Options& opt) {
    std::string line = raw;
    size_t hash = line.find('#');
    if (hash != std::string::npos) line = line.substr(0, hash);
    line = trim(line);
    if (line.empty()) return;
    size_t eq = line.find('=');
    if (eq == std::string::npos) return;
    std::string key = toLower(trim(line.substr(0, eq)));
    std::string val = stripQuotes(line.substr(eq + 1));
    if (key == "ascii") {
        std::string t = toLower(val);
        if (t == "auto" || t == "on") opt.ascii = true;
        else if (t == "off") opt.ascii = false;
    } else if (key == "ascii_distro") {
        opt.asciiDistro = toLower(val);
    } else if (key == "ascii_colors") {
        opt.asciiColors.clear();
        for (auto& t : split(val, " ,")) {
            if (t.empty()) continue;
            int c = std::atoi(t.c_str());
            if (c >= 0 && c <= 15) opt.asciiColors.push_back(c);
        }
    } else if (key == "color") {
        std::string t = toLower(val);
        if (t == "off" || t == "false") opt.color = false;
        else if (t == "on" || t == "true" || t == "auto") opt.color = true;
    } else if (key == "info" || key == "info_order") {
        opt.info.clear();
        for (auto& t : split(val, " ,")) {
            if (!t.empty()) opt.info.push_back(toLower(t));
        }
    }
}

static void loadConfigFile(const std::string& path, Options& opt) {
    std::ifstream f(path);
    if (!f) return;
    std::string line;
    while (std::getline(f, line)) parseConfigLine(line, opt);
}

static std::string defaultConfigPath() {
    const char* xdg = getenv("XDG_CONFIG_HOME");
    if (xdg && *xdg) return std::string(xdg) + "/simple-neofetch";
    const char* home = getenv("HOME");
    if (home && *home) return std::string(home) + "/.config/simple-neofetch";
    return ".simple-neofetch";
}

static const char* kConfigTemplate =
    "# simple-neofetch 配置文件\n"
    "# 本程序默认开启全部功能；以下设置用于显式调整。\n"
    "# 配置文件路径：~/.config/simple-neofetch （也可放 /etc/simple-neofetch.conf 作为系统默认）\n"
    "# 格式：key = value，'#' 开头为注释。命令行参数可覆盖此处设置。\n"
    "\n"
    "# 是否显示 ASCII logo：auto（默认，跟随 --off）| on | off\n"
    "ascii = auto\n"
    "\n"
    "# logo 对应的发行版：auto（自动检测）| ubuntu | arch | debian | fedora | manjaro | mint |\n"
    "# pop | kali | elementary | zorin | opensuse | gentoo | alpine | centos | nixos | void |\n"
    "# linux（通用 Tux）| none（不显示）\n"
    "ascii_distro = auto\n"
    "\n"
    "# logo 颜色（0-7：黑红绿黄蓝紫青白；8-15：对应亮色）。可多个，循环使用。留空用发行版默认色。\n"
    "# ascii_colors = 3 11\n"
    "\n"
    "# 是否输出 ANSI 颜色：auto（默认，非终端自动关闭）| on | off\n"
    "color = auto\n"
    "\n"
    "# 展示的信息项（空格或逗号分隔）。可用项：\n"
    "#   title os host kernel uptime packages shell resolution de wm wmtheme theme icons\n"
    "#   terminal terminal_font cpu gpu memory disk battery local_ip\n"
    "# all = 全部开启（默认）\n"
    "info = all\n";

// ---------------------------------------------------------------------------
// 信息检测
// ---------------------------------------------------------------------------
struct Info {
    std::string label;
    std::string value;
    bool hideIfMissing = false;  // 缺失时整行隐藏（如无电池）
};

static std::string osId;  // /etc/os-release 的 ID，用于选择默认 logo

// 读取发行版 ID（缓存到 osId）
static std::string distroId() {
    if (!osId.empty()) return osId;
    std::string content = readFile("/etc/os-release");
    std::istringstream in(content);
    std::string line;
    while (std::getline(in, line)) {
        size_t eq = line.find('=');
        if (eq == std::string::npos) continue;
        if (trim(line.substr(0, eq)) == "ID") {
            osId = toLower(stripQuotes(line.substr(eq + 1)));
            break;
        }
    }
    return osId;
}

static std::string detectOS() {
    struct utsname u{};
    if (uname(&u) == 0 && std::string(u.sysname) == "Darwin") {
        std::string v = trim(execCmd("sw_vers -productVersion 2>/dev/null"));
        return "macOS " + v;
    }
    std::string content = readFile("/etc/os-release");
    std::istringstream in(content);
    std::string line, pretty, name, version;
    while (std::getline(in, line)) {
        size_t eq = line.find('=');
        if (eq == std::string::npos) continue;
        std::string k = line.substr(0, eq), v = stripQuotes(line.substr(eq + 1));
        if (k == "PRETTY_NAME") pretty = v;
        else if (k == "NAME") name = v;
        else if (k == "VERSION_ID") version = v;
        else if (k == "ID") osId = toLower(v);
    }
    if (!pretty.empty()) return pretty;
    if (!name.empty()) return version.empty() ? name : name + " " + version;
    return "Linux";
}

static std::string detectHost() {
    std::string pn = trim(readFile("/sys/devices/virtual/dmi/id/product_name"));
    static const std::unordered_set<std::string> junk = {
        "To Be Filled By O.E.M.", "Not Applicable", "Not Specified", "None",
        "System Product Name", "Default string", "OEM", "Base Board Product Name",
    };
    if (!pn.empty() && junk.count(pn) == 0) {
        std::string pv = trim(readFile("/sys/devices/virtual/dmi/id/product_version"));
        if (!pv.empty() && pv != "Not Applicable" && junk.count(pv) == 0)
            return pn + " " + pv;
        return pn;
    }
    std::string bv = trim(readFile("/sys/devices/virtual/dmi/id/board_vendor"));
    std::string bn = trim(readFile("/sys/devices/virtual/dmi/id/board_name"));
    if (!bn.empty() && junk.count(bn) == 0)
        return bv.empty() ? bn : bv + " " + bn;
    char hn[256] = {0};
    gethostname(hn, sizeof(hn) - 1);
    return hn;
}

static std::string detectKernel() {
    struct utsname u{};
    if (uname(&u) != 0) return "Unknown";
    std::string s = u.machine;
    s += " " + std::string(u.sysname) + " " + u.release;
    return s;
}

static std::string detectUptime() {
    std::string c = trim(readFile("/proc/uptime"));
    if (c.empty()) return "Unknown";
    long long total = (long long)std::strtod(c.c_str(), nullptr);
    long long days = total / 86400, hours = (total % 86400) / 3600,
              mins = (total % 3600) / 60, secs = total % 60;
    std::ostringstream o;
    if (days > 0) {
        o << days << (days == 1 ? " day" : " days");
        if (hours || mins) {
            char buf[8];
            snprintf(buf, sizeof(buf), "%02lld:%02lld", hours, mins);
            o << ", " << buf;
        }
    } else if (hours > 0) {
        o << hours << (hours == 1 ? " hour" : " hours") << ", "
          << mins << (mins == 1 ? " min" : " mins");
    } else if (mins > 0) {
        o << mins << (mins == 1 ? " min" : " mins");
    } else {
        o << secs << (secs == 1 ? " sec" : " secs");
    }
    return o.str();
}

static size_t countDpkgPackages() {
    std::string st = readFile("/var/lib/dpkg/status");
    if (st.empty()) return 0;
    size_t n = 0, pos = 0;
    while ((pos = st.find("\nPackage:", pos)) != std::string::npos) { n++; pos += 9; }
    if (st.rfind("Package:", 0) == 0) n++;
    return n;
}

static std::string detectPackages() {
    std::vector<std::pair<size_t, std::string>> counts;
    size_t n;
    if ((n = countDpkgPackages()) > 0) counts.push_back({n, "dpkg"});
    if (dirExists("/var/lib/pacman/local"))
        if ((n = countTopDirs("/var/lib/pacman/local")) > 0) counts.push_back({n, "pacman"});
    if (dirExists("/var/db/pkg")) {
        size_t tot = 0;
        try {
            for (auto& cat : fs::directory_iterator("/var/db/pkg"))
                if (cat.is_directory()) tot += countTopDirs(cat.path().string());
        } catch (...) {}
        if (tot > 0) counts.push_back({tot, "portage"});
    }
    if (fileExists("/usr/bin/rpm") || fileExists("/bin/rpm")) {
        std::string out = trim(execCmd("rpm -qa 2>/dev/null | wc -l"));
        if (!out.empty() && std::atoi(out.c_str()) > 0)
            counts.push_back({(size_t)std::atoi(out.c_str()), "rpm"});
    }
    if (fileExists("/usr/bin/apk") || fileExists("/sbin/apk")) {
        std::string out = trim(execCmd("apk info 2>/dev/null | wc -l"));
        if (!out.empty() && std::atoi(out.c_str()) > 0)
            counts.push_back({(size_t)std::atoi(out.c_str()), "apk"});
    }
    n = countTopDirs("/var/lib/flatpak/app");
    const char* home = getenv("HOME");
    if (home) n += countTopDirs(std::string(home) + "/.local/share/flatpak/app");
    if (n > 0) counts.push_back({n, "flatpak"});
    n = countTopDirs("/var/lib/snapd/snaps");
    if (n > 0) counts.push_back({n, "snap"});
    if (dirExists("/nix/store")) {
        size_t tot = 0;
        try {
            for (auto& e : fs::directory_iterator("/nix/store"))
                if (e.is_directory()) tot++;
        } catch (...) {}
        if (tot > 0) counts.push_back({tot, "nix"});
    }
    if (counts.empty()) return "Not Found";
    std::ostringstream o;
    for (size_t i = 0; i < counts.size(); i++) {
        if (i) o << ", ";
        o << counts[i].first << " (" << counts[i].second << ")";
    }
    return o.str();
}

static std::string detectShell() {
    const char* sh = getenv("SHELL");
    std::string s = sh ? sh : "";
    if (s.empty()) {
        struct passwd* pw = getpwuid(getuid());
        if (pw && pw->pw_shell) s = pw->pw_shell;
    }
    if (s.empty()) return "Not Found";
    size_t slash = s.find_last_of('/');
    return slash == std::string::npos ? s : s.substr(slash + 1);
}

static std::string detectResolution() {
    // 优先 /sys/class/drm
    std::vector<std::string> modes;
    std::unordered_set<std::string> seen;
    try {
        for (auto& conn : fs::directory_iterator("/sys/class/drm")) {
            std::string p = conn.path().string();
            if (conn.path().filename().string().find("card") != 0) continue;
            std::string st = trim(readFile(p + "/status"));
            if (st != "connected") continue;
            std::string m = trim(readFile(p + "/modes"));
            if (m.empty()) continue;
            std::string first = m.substr(0, m.find('\n'));
            if (!first.empty() && seen.insert(first).second) modes.push_back(first);
        }
    } catch (...) {}
    if (modes.empty()) {
        // 回退 xrandr
        std::string out = execCmd("xrandr --current 2>/dev/null");
        std::istringstream in(out);
        std::string line;
        while (std::getline(in, line)) {
            size_t star = line.find('*');
            if (star == std::string::npos) continue;
            size_t b = line.find_first_of("0123456789");
            if (b == std::string::npos || b >= star) continue;
            std::string m = trim(line.substr(b, star - b));
            if (m.find('x') != std::string::npos && seen.insert(m).second)
                modes.push_back(m);
        }
    }
    if (modes.empty()) {
        std::string out = execCmd("wlr-randr 2>/dev/null");
        std::istringstream in(out);
        std::string line;
        while (std::getline(in, line)) {
            size_t p = line.find("current");
            if (p == std::string::npos) continue;
            std::istringstream ls(line.substr(p));
            std::string tok;
            std::vector<std::string> toks;
            while (ls >> tok) toks.push_back(tok);
            if (toks.size() >= 2 && toks[1].find('x') != std::string::npos) {
                std::string m = toks[1];
                if (seen.insert(m).second) modes.push_back(m);
            }
        }
    }
    if (modes.empty()) return "Not Found";
    std::string out;
    for (auto& m : modes) { if (!out.empty()) out += ", "; out += m; }
    return out;
}

static std::string detectDE() {
    const char* cur = getenv("XDG_CURRENT_DESKTOP");
    if (cur && *cur) {
        std::string s = cur;
        size_t c = s.rfind(':');
        if (c != std::string::npos) s = s.substr(c + 1);
        if (!s.empty()) return s;
    }
    static const std::vector<std::pair<const char*, const char*>> des = {
        {"gnome-shell", "GNOME"}, {"plasmashell", "KDE Plasma"}, {"xfce4-session", "XFCE"},
        {"mate-session", "MATE"}, {"cinnamon", "Cinnamon"}, {"lxqt-session", "LXQt"},
        {"lxsession", "LXDE"}, {"enlightenment", "Enlightenment"}, {"budgie-panel", "Budgie"},
        {"xfce4-panel", "XFCE"}, {"cosmic-comp", "COSMIC"},
    };
    for (auto& [comm, name] : des)
        if (processRunning(comm)) return name;
    return "Not Found";
}

static std::string detectWM() {
    const char* st = getenv("XDG_SESSION_TYPE");
    bool wayland = st && std::string(st) == "wayland";
    if (!wayland) {
        // X11：通过 xprop 获取
        std::string out = execCmd("xprop -root _NET_SUPPORTING_WM_CHECK 2>/dev/null");
        size_t p = out.rfind("0x");
        if (p != std::string::npos) {
            std::string wid = trim(out.substr(p));
            std::string name = trim(execCmd("xprop -id " + wid + " _NET_WM_NAME 2>/dev/null"));
            size_t q = name.find('"');
            if (q != std::string::npos) {
                size_t q2 = name.find('"', q + 1);
                if (q2 != std::string::npos) {
                    std::string w = name.substr(q + 1, q2 - q - 1);
                    if (!w.empty()) return w;
                }
            }
        }
    }
    static const std::vector<std::pair<const char*, const char*>> wms = {
        {"mutter", "Mutter"}, {"kwin_wayland", "KWin"}, {"kwin_x11", "KWin"},
        {"kwin", "KWin"}, {"sway", "Sway"}, {"wayfire", "Wayfire"},
        {"hyprland", "Hyprland"}, {"river", "River"}, {"weston", "Weston"},
        {"labwc", "Labwc"}, {"niri", "Niri"}, {"i3", "i3"}, {"openbox", "Openbox"},
        {"xfwm4", "Xfwm4"}, {"bspwm", "bspwm"}, {"dwm", "dwm"}, {"fluxbox", "Fluxbox"},
        {"icewm", "IceWM"}, {"awesome", "Awesome"}, {"marco", "Marco"},
        {"metacity", "Metacity"}, {"enlightenment", "Enlightenment"},
        {"herbstluftwm", "herbstluftwm"}, {"qtile", "qtile"}, {"xmonad", "Xmonad"},
        {"muffin", "Muffin"}, {"budgie-wm", "Budgie WM"},
        {"gnome-shell", "Mutter"},   // GNOME 的 Mutter 内嵌于 gnome-shell 进程
    };
    for (auto& [comm, name] : wms)
        if (processRunning(comm)) return name;
    return "Not Found";
}

static std::string gsettingsGet(const std::string& schema, const std::string& key) {
    return stripQuotes(trim(execCmd("gsettings get " + schema + " " + key + " 2>/dev/null")));
}

// 读取 ~/.config/gtk-3.0/settings.ini 中的 key
static std::string gtkIniGet(const std::string& key) {
    const char* home = getenv("HOME");
    if (!home) return "";
    std::string c = readFile(std::string(home) + "/.config/gtk-3.0/settings.ini");
    std::istringstream in(c);
    std::string line;
    while (std::getline(in, line)) {
        size_t eq = line.find('=');
        if (eq == std::string::npos) continue;
        if (trim(line.substr(0, eq)) == key) return trim(line.substr(eq + 1));
    }
    return "";
}

static std::string detectTheme();  // 前向声明（detectWMTheme 会回退到它）

static std::string detectWMTheme() {
    std::string t = gsettingsGet("org.gnome.desktop.wm.preferences", "theme");
    if (!t.empty()) return t;
    t = detectTheme();
    return t.empty() ? "Not Found" : t;
}

static std::string detectTheme() {
    std::string t = gsettingsGet("org.gnome.desktop.interface", "gtk-theme");
    if (t.empty()) t = gtkIniGet("gtk-theme-name");
    return t.empty() ? "Not Found" : t;
}

static std::string detectIcons() {
    std::string t = gsettingsGet("org.gnome.desktop.interface", "icon-theme");
    if (t.empty()) t = gtkIniGet("gtk-icon-theme-name");
    return t.empty() ? "Not Found" : t;
}

static std::string detectTerminalFont() {
    std::string t = gsettingsGet("org.gnome.desktop.interface", "monospace-font-name");
    return t.empty() ? "Not Found" : t;
}

static std::string detectTerminal() {
    const char* tp = getenv("TERM_PROGRAM");
    if (tp && *tp) return tp;
    // 向上遍历父进程链，跳过 shell
    static const std::unordered_set<std::string> skip = {
        "bash", "zsh", "fish", "sh", "dash", "ksh", "mksh", "tcsh", "csh",
        "nu", "pwsh", "powershell", "xonsh", "elvish", "ion", "oil", "oksh",
        "systemd", "systemd-user", "login", "dbus-daemon", "dbus-broker",
        "gnome-session", "gnome-session-b", "lightdm", "gdm", "gdm3", "sddm",
        "sshd", "sudo", "su", "tmux", "screen", "init",
    };
    static const std::unordered_map<std::string, std::string> termNames = {
        {"gnome-terminal", "GNOME Terminal"}, {"gnome-terminal-server", "GNOME Terminal"},
        {"konsole", "Konsole"}, {"alacritty", "Alacritty"}, {"kitty", "kitty"},
        {"wezterm", "WezTerm"}, {"xterm", "XTerm"}, {"uxterm", "UXTerm"},
        {"foot", "foot"}, {"ghostty", "Ghostty"}, {"st", "st"}, {"urxvt", "urxvt"},
        {"rxvt", "rxvt"}, {"xfce4-terminal", "XFCE Terminal"},
        {"mate-terminal", "MATE Terminal"}, {"lxterminal", "LXTerminal"},
        {"tilix", "Tilix"}, {"termite", "Termite"},
        {"pantheon-terminal", "Pantheon Terminal"}, {"guake", "Guake"},
        {"tilda", "Tilda"}, {"hyper", "Hyper"}, {"warp-terminal", "Warp"},
        {"rio", "Rio"}, {"x-terminal-emulator", "X Terminal"},
    };
    pid_t pid = getppid();
    for (int i = 0; i < 10 && pid > 1; i++) {
        std::string c = commOf(pid);
        if (c.empty()) break;
        auto it = termNames.find(c);
        if (it != termNames.end()) return it->second;
        if (skip.count(c)) {
            pid = ppidOf(pid);
            continue;
        }
        // 未知进程：很可能就是终端模拟器
        return c;
    }
    const char* term = getenv("TERM");
    return (term && *term) ? term : "Not Found";
}

static std::string detectCPU() {
    std::string cpuinfo = readFile("/proc/cpuinfo");
    std::istringstream in(cpuinfo);
    std::string line, model, lastModel;
    int logical = 0, cores = 0, lastCores = 0;
    while (std::getline(in, line)) {
        size_t c = line.find(':');
        if (c == std::string::npos) continue;
        std::string k = trim(line.substr(0, c)), v = trim(line.substr(c + 1));
        if (k == "model name") { lastModel = v; model = v; }
        else if (k == "processor") logical++;
        else if (k == "cpu cores") lastCores = std::atoi(v.c_str());
        else if (k == "core id" && v.empty()) {}
        if (k == "cpu cores") cores = std::max(cores, lastCores);
    }
    if (logical == 0) logical = 1;
    if (model.empty()) {
        std::string hn = trim(readFile("/proc/device-tree/model"));
        if (hn.empty()) hn = trim(readFile("/sys/firmware/devicetree/base/model"));
        model = hn.empty() ? "Unknown CPU" : hn;
    }
    if (cores == 0) cores = logical;
    std::ostringstream o;
    o << model << " (" << logical << ")";
    // 最高频率
    std::string f = trim(readFile("/sys/devices/system/cpu/cpu0/cpufreq/cpuinfo_max_freq"));
    if (!f.empty()) {
        double khz = std::strtod(f.c_str(), nullptr);
        if (khz >= 1000000) { char b[32]; snprintf(b, sizeof(b), " @ %.1fGHz", khz / 1000000.0); o << b; }
        else if (khz >= 1000) { char b[32]; snprintf(b, sizeof(b), " @ %.0fMHz", khz / 1000.0); o << b; }
    }
    return o.str();
}

static std::string gpuVendorName(const std::string& id) {
    if (id.rfind("10DE", 0) == 0) return "NVIDIA";
    if (id.rfind("8086", 0) == 0) return "Intel";
    if (id.rfind("1002", 0) == 0 || id.rfind("1022", 0) == 0) return "AMD/ATI";
    if (id.rfind("1AF4", 0) == 0) return "Virtio";
    if (id.rfind("15AD", 0) == 0) return "VMware";
    if (id.rfind("1234", 0) == 0) return "QEMU";
    if (id.rfind("1A03", 0) == 0) return "Red Hat";
    if (id.rfind("13B5", 0) == 0) return "ARM";
    return "Unknown Vendor";
}

static std::string detectGPU() {
    std::vector<std::string> gpus;
    std::unordered_set<std::string> seen;
    // 首选 lspci
    std::string out = execCmd("lspci -mm 2>/dev/null");
    std::istringstream in(out);
    std::string line;
    while (std::getline(in, line)) {
        std::string lower = toLower(line);
        if (lower.find("vga") == std::string::npos &&
            lower.find("3d controller") == std::string::npos &&
            lower.find("display controller") == std::string::npos)
            continue;
        std::vector<std::string> q = split(line, "\"");
        // q: [0]=槽位 [1]=类别 [2]=" " [3]=厂商 [4]=" " [5]=设备 [6]=" -r.. -p.. " ...
        if (q.size() >= 6) {
            std::string vendor = trim(q[3]), dev = trim(q[5]);
            auto cut = [](std::string s, const std::string& tail) {
                if (s.size() >= tail.size() &&
                    s.compare(s.size() - tail.size(), tail.size(), tail) == 0)
                    return s.substr(0, s.size() - tail.size());
                return s;
            };
            vendor = cut(cut(vendor, " Corporation"), " Incorporated");
            // 设备名优先取括号内的型号，如 "GP107M [GeForce GTX 1050 Mobile]"
            size_t lb = dev.find('['), rb = dev.find(']');
            if (lb != std::string::npos && rb > lb)
                dev = trim(dev.substr(lb + 1, rb - lb - 1));
            std::string name = trim(vendor + " " + dev);
            if (name.empty()) name = trim(q[2]);
            if (!name.empty() && seen.insert(name).second) gpus.push_back(name);
        }
    }
    if (gpus.empty()) {
        // 回退 sysfs
        try {
            for (auto& card : fs::directory_iterator("/sys/class/drm")) {
                std::string p = card.path().string() + "/device";
                if (!dirExists(p)) continue;
                std::string uev = readFile(p + "/uevent");
                std::string driver, pci;
                std::istringstream us(uev);
                std::string l;
                while (std::getline(us, l)) {
                    size_t eq = l.find('=');
                    if (eq == std::string::npos) continue;
                    std::string k = l.substr(0, eq), v = l.substr(eq + 1);
                    if (k == "DRIVER") driver = v;
                    if (k == "PCI_ID") pci = v;
                }
                if (pci.empty()) continue;
                std::string name = gpuVendorName(pci);
                if (!driver.empty()) name += " (" + driver + ")";
                if (seen.insert(name).second) gpus.push_back(name);
            }
        } catch (...) {}
    }
    if (gpus.empty()) return "Not Found";
    std::string r;
    for (auto& g : gpus) { if (!r.empty()) r += ", "; r += g; }
    return r;
}

static std::string detectMemory() {
    std::string meminfo = readFile("/proc/meminfo");
    long long total = 0, avail = 0;
    std::istringstream in(meminfo);
    std::string line;
    while (std::getline(in, line)) {
        if (line.rfind("MemTotal:", 0) == 0) total = std::strtoll(line.c_str() + 9, nullptr, 10);
        else if (line.rfind("MemAvailable:", 0) == 0) avail = std::strtoll(line.c_str() + 13, nullptr, 10);
    }
    if (total <= 0) return "Not Found";
    long long used = total - avail;
    int pct = (int)(used * 100 / total);
    char b[160];
    auto gb = [](long long kib, char* buf) {
        if (kib >= 1024 * 1024) snprintf(buf, 64, "%.1fGiB", kib / 1048576.0);
        else snprintf(buf, 64, "%.0fMiB", kib / 1024.0);
    };
    char u[64], t[64];
    gb(used, u); gb(total, t);
    snprintf(b, sizeof(b), "%s / %s (%d%%)", u, t, pct);
    return b;
}

static std::string detectDisk(const std::string& path);  // 前向声明
static std::string detectDiskRoot() { return detectDisk("/"); }

static std::string detectDisk(const std::string& path) {
    struct statvfs v{};
    if (statvfs(path.c_str(), &v) != 0) return "Not Found";
    unsigned long long total = (unsigned long long)v.f_blocks * v.f_frsize;
    unsigned long long freeb = (unsigned long long)v.f_bfree * v.f_frsize;
    unsigned long long used = total - freeb;
    if (total == 0) return "Not Found";
    int pct = (int)(used * 100 / total);
    char b[160];
    auto gb = [](unsigned long long bytes, char* buf) {
        if (bytes >= 1024ull * 1024 * 1024 * 1024)
            snprintf(buf, 64, "%.1fTiB", bytes / 1099511627776.0);
        else snprintf(buf, 64, "%.1fGiB", bytes / 1073741824.0);
    };
    char u[64], t[64];
    gb(used, u); gb(total, t);
    std::string p = path == "/" ? "" : " (" + path + ")";
    snprintf(b, sizeof(b), "%s / %s (%d%%)%s", u, t, pct, p.c_str());
    return b;
}

static std::string detectBattery() {
    std::vector<std::string> parts;
    try {
        for (auto& ent : fs::directory_iterator("/sys/class/power_supply")) {
            std::string name = ent.path().filename().string();
            if (name.rfind("BAT", 0) != 0 && name.rfind("battery", 0) != 0) continue;
            std::string cap = trim(readFile(ent.path().string() + "/capacity"));
            if (cap.empty()) continue;
            std::string st = trim(readFile(ent.path().string() + "/status"));
            std::string suffix;
            if (st == "Full") suffix = " [Full]";
            else if (st == "Charging") suffix = " [Charging]";
            else if (st == "Discharging") suffix = " [Discharging]";
            else if (!st.empty()) suffix = " [" + st + "]";
            parts.push_back(cap + "%" + suffix);
        }
    } catch (...) {}
    if (parts.empty()) return "";
    std::string r;
    for (auto& p : parts) { if (!r.empty()) r += ", "; r += p; }
    return r;
}

static std::string detectLocalIP() {
    struct ifaddrs* ifa = nullptr;
    if (getifaddrs(&ifa) != 0) return "";
    std::string ip;
    for (struct ifaddrs* p = ifa; p; p = p->ifa_next) {
        if (!p->ifa_addr || p->ifa_addr->sa_family != AF_INET) continue;
        if (p->ifa_flags & IFF_LOOPBACK) continue;
        char buf[INET_ADDRSTRLEN] = {0};
        auto* s4 = (struct sockaddr_in*)p->ifa_addr;
        if (inet_ntop(AF_INET, &s4->sin_addr, buf, sizeof(buf))) { ip = buf; break; }
    }
    freeifaddrs(ifa);
    return ip.empty() ? "Not Found" : ip;
}

// 标题：user@host
static std::string detectTitle() {
    std::string user = "user";
    struct passwd* pw = getpwuid(getuid());
    if (pw && pw->pw_name) user = pw->pw_name;
    char hn[256] = {0};
    gethostname(hn, sizeof(hn) - 1);
    std::string host = hn[0] ? hn : "localhost";
    return user + "@" + host;
}

// ---------------------------------------------------------------------------
// 组装信息列表
// ---------------------------------------------------------------------------
using InfoFn = std::string (*)();
static const std::unordered_map<std::string, std::pair<std::string, InfoFn>> kInfoTable = {
    {"os", {"OS", detectOS}},
    {"host", {"Host", detectHost}},
    {"kernel", {"Kernel", detectKernel}},
    {"uptime", {"Uptime", detectUptime}},
    {"packages", {"Packages", detectPackages}},
    {"shell", {"Shell", detectShell}},
    {"resolution", {"Resolution", detectResolution}},
    {"de", {"DE", detectDE}},
    {"wm", {"WM", detectWM}},
    {"wmtheme", {"WM Theme", detectWMTheme}},
    {"theme", {"Theme", detectTheme}},
    {"icons", {"Icons", detectIcons}},
    {"terminal", {"Terminal", detectTerminal}},
    {"terminal_font", {"Terminal Font", detectTerminalFont}},
    {"cpu", {"CPU", detectCPU}},
    {"gpu", {"GPU", detectGPU}},
    {"memory", {"Memory", detectMemory}},
    {"disk", {"Disk", detectDiskRoot}},
    {"battery", {"Battery", detectBattery}},
    {"local_ip", {"Local IP", detectLocalIP}},
};

static std::vector<Info> collectInfo(const Options& opt) {
    std::vector<Info> out;
    std::vector<std::string> keys;
    if (opt.info.empty() || (opt.info.size() == 1 && opt.info[0] == "all"))
        keys = kDefaultInfo;
    else
        keys = opt.info;
    for (auto& k : keys) {
        std::string key = toLower(k);
        if (key == "title") {
            out.push_back({"", detectTitle(), false});
            continue;
        }
        auto it = kInfoTable.find(key);
        if (it == kInfoTable.end()) continue;
        std::string label = it->second.first;
        std::string value = it->second.second();
        if (key == "battery" && value.empty()) continue;   // 无电池整行隐藏
        if (value.empty()) value = "Not Found";
        out.push_back({label, value, false});
    }
    return out;
}

// ---------------------------------------------------------------------------
// 输出
// ---------------------------------------------------------------------------
static void printScreen(const Options& opt, const Logo& logo,
                        const std::vector<Info>& infos) {
    bool color = opt.color;
    int logoColor = opt.asciiColors.empty() ? 3 : opt.asciiColors[0];
    if (logoColor >= 8) logoColor -= 8;

    // logo 行颜色（每行）
    auto logoColorFor = [&](size_t i) -> int {
        if (!opt.asciiColors.empty())
            return opt.asciiColors[i % opt.asciiColors.size()];
        if (i < logo.colors.size()) return logo.colors[i];
        return logo.colors.empty() ? 3 : logo.colors.back();
    };

    size_t logoWidth = 0;
    for (auto& l : logo.lines) logoWidth = std::max(logoWidth, l.size());
    size_t maxLabel = 0;
    for (auto& inf : infos)
        if (!inf.label.empty()) maxLabel = std::max(maxLabel, inf.label.size());

    size_t n = opt.ascii ? std::max(logo.lines.size(), infos.size()) : infos.size();
    for (size_t i = 0; i < n; i++) {
        std::string left;
        if (opt.ascii && !logo.lines.empty() && i < logo.lines.size()) {
            std::string l = logo.lines[i];
            while (!l.empty() && l.back() == ' ') l.pop_back();
            left = fg(logoColorFor(i), color) + l;
            if (color) left += RST;
            left += std::string(logoWidth - l.size() + 2, ' ');
        } else if (opt.ascii) {
            left = std::string(logoWidth + 2, ' ');
        }
        std::string right;
        if (i < infos.size()) {
            auto& inf = infos[i];
            if (inf.label.empty()) {
                // title
                right = bold(color) + inf.value;
                if (color) right += RST;
            } else {
                std::string pad = std::string(maxLabel - inf.label.size(), ' ');
                right = fg(logoColor, color) + bold(color) + inf.label;
                if (color) right += RST;
                right += pad + ": " + inf.value;
            }
        }
        std::cout << left << right << "\n";
    }
}

// ---------------------------------------------------------------------------
// 导出引擎（--export / --booker-all）
// ---------------------------------------------------------------------------
struct Row {
    std::string label;
    std::string value;
};
struct Section {
    std::string title;
    std::vector<Row> rows;
};
using Report = std::vector<Section>;

enum class ExportFmt { None, Txt, Csv, Html, Pdf };

static ExportFmt parseExportFmt(const std::string& s) {
    std::string t = toLower(s);
    if (t == "txt") return ExportFmt::Txt;
    if (t == "csv") return ExportFmt::Csv;
    if (t == "html" || t == "htm") return ExportFmt::Html;
    if (t == "pdf") return ExportFmt::Pdf;
    return ExportFmt::None;
}

static const char* fmtExt(ExportFmt f) {
    switch (f) {
        case ExportFmt::Txt: return "txt";
        case ExportFmt::Csv: return "csv";
        case ExportFmt::Html: return "html";
        case ExportFmt::Pdf: return "pdf";
        default: return "txt";
    }
}

static std::string timestamp() {
    time_t t = time(nullptr);
    struct tm tmv {};
    localtime_r(&t, &tmv);
    char b[64];
    strftime(b, sizeof(b), "%Y%m%d-%H%M%S", &tmv);
    return b;
}

static std::string humanBytes(unsigned long long bytes) {
    char b[64];
    const char* units[] = {"B", "KiB", "MiB", "GiB", "TiB", "PiB"};
    int u = 0;
    double v = (double)bytes;
    while (v >= 1024.0 && u < 5) { v /= 1024.0; u++; }
    if (u == 0) snprintf(b, sizeof(b), "%.0f %s", v, units[u]);
    else snprintf(b, sizeof(b), "%.1f %s", v, units[u]);
    return b;
}

// ---------------- booker-all 扩展信息收集 ----------------
static void collectExtended(Report& rep) {
    // 硬件详情
    {
        Section s{"硬件详情", {}};
        auto add = [&](const char* f, const char* label) {
            std::string v = trim(readFile(std::string("/sys/devices/virtual/dmi/id/") + f));
            if (!v.empty()) s.rows.push_back({label, v});
        };
        add("sys_vendor", "系统厂商");
        add("product_name", "产品型号");
        add("product_version", "产品版本");
        add("bios_vendor", "BIOS 厂商");
        add("bios_version", "BIOS 版本");
        add("board_vendor", "主板厂商");
        add("board_name", "主板型号");
        // CPU 温度
        std::string zones;
        try {
            for (auto& z : fs::directory_iterator("/sys/class/thermal")) {
                std::string zn = z.path().filename().string();
                if (zn.rfind("thermal_zone", 0) != 0) continue;
                std::string type = trim(readFile(z.path().string() + "/type"));
                std::string tmp = trim(readFile(z.path().string() + "/temp"));
                if (tmp.empty()) continue;
                double t = std::strtod(tmp.c_str(), nullptr) / 1000.0;
                char b[64];
                snprintf(b, sizeof(b), "%.1f°C", t);
                if (!zones.empty()) zones += ", ";
                zones += (type.empty() ? zn : type) + "=" + b;
            }
        } catch (...) {}
        if (!zones.empty()) s.rows.push_back({"CPU/主板温度", zones});
        // 交换分区
        std::string swaps = readFile("/proc/swaps");
        std::vector<std::string> sw;
        std::istringstream swin(swaps);
        std::string sl;
        bool first = true;
        while (std::getline(swin, sl)) {
            if (first) { first = false; continue; }
            if (trim(sl).empty()) continue;
            std::istringstream ls(sl);
            std::string dev, type, sz, used, prio;
            ls >> dev >> type >> sz >> used >> prio;
            char b[64];
            snprintf(b, sizeof(b), "%s (%s)", dev.c_str(), humanBytes((unsigned long long)std::strtoull(sz.c_str(), nullptr, 10) * 1024).c_str());
            sw.push_back(b);
        }
        s.rows.push_back({"Swap", sw.empty() ? "无" : [&]{
            std::string r; for (auto& x : sw) { if (!r.empty()) r += ", "; r += x; } return r; }()});
        rep.push_back(std::move(s));
    }
    // 存储与分区
    {
        Section s{"存储与分区", {}};
        std::string parts = readFile("/proc/partitions");
        std::istringstream in(parts);
        std::string line;
        bool first = true;
        std::vector<std::string> devs;
        while (std::getline(in, line)) {
            if (first) { first = false; continue; }
            if (trim(line).empty()) continue;
            std::istringstream ls(line);
            int maj, min;
            unsigned long long blocks;
            std::string name;
            ls >> maj >> min >> blocks >> name;
            if (name.rfind("ram", 0) == 0 || name.rfind("loop", 0) == 0 ||
                name.rfind("zram", 0) == 0) continue;
            char b[128];
            snprintf(b, sizeof(b), "%s（%s）", name.c_str(), humanBytes(blocks * 1024).c_str());
            devs.push_back(b);
        }
        s.rows.push_back({"块设备", devs.empty() ? "无" : [&]{
            std::string r; for (auto& x : devs) { if (!r.empty()) r += ", "; r += x; } return r; }()});
        // 挂载点（真实设备）
        std::vector<std::string> mnts;
        std::string mounts = readFile("/proc/mounts");
        std::istringstream min2(mounts);
        while (std::getline(min2, line)) {
            std::istringstream ls(line);
            std::string dev, mp, fst;
            ls >> dev >> mp >> fst;
            if (dev.rfind("/dev/", 0) != 0) continue;
            if (dev.find("loop") != std::string::npos) continue;
            mnts.push_back(dev + " → " + mp + " (" + fst + ")");
        }
        s.rows.push_back({"挂载点", mnts.empty() ? "无" : [&]{
            std::string r; for (auto& x : mnts) { if (!r.empty()) r += ", "; r += x; } return r; }()});
        // 磁盘用量
        std::string d = detectDiskRoot();
        s.rows.push_back({"根分区", d});
        const char* home = getenv("HOME");
        if (home && dirExists(home)) {
            std::string dh = detectDisk(home);
            if (dh != d) s.rows.push_back({"用户分区", dh});
        }
        rep.push_back(std::move(s));
    }
    // 内核与模块
    {
        Section s{"内核与模块", {}};
        s.rows.push_back({"内核参数", trim(readFile("/proc/cmdline"))});
        std::string mods = readFile("/proc/modules");
        std::vector<std::string> names;
        size_t count = 0;
        std::istringstream in(mods);
        std::string line;
        while (std::getline(in, line)) {
            std::istringstream ls(line);
            std::string name, sz, used, cnt;
            ls >> name >> sz >> used >> cnt;
            names.push_back(name);
            count++;
        }
        s.rows.push_back({"已加载模块数", std::to_string(count)});
        s.rows.push_back({"模块列表", names.empty() ? "无" : [&]{
            std::string r; for (auto& x : names) { if (!r.empty()) r += ", "; r += x; } return r; }()});
        std::string aa = trim(readFile("/sys/module/apparmor/parameters/enabled"));
        s.rows.push_back({"AppArmor", aa == "Y" ? "enabled" : (aa.empty() ? "未加载" : "disabled")});
        std::string se = trim(readFile("/sys/fs/selinux/enforce"));
        s.rows.push_back({"SELinux", se.empty() ? "未启用" : (se == "1" ? "enforcing" : "permissive")});
        rep.push_back(std::move(s));
    }
    // 网络
    {
        Section s{"网络", {}};
        std::unordered_map<std::string, std::vector<std::string>> ifIPs;
        struct ifaddrs* ifa = nullptr;
        if (getifaddrs(&ifa) == 0) {
            for (struct ifaddrs* p = ifa; p; p = p->ifa_next) {
                if (!p->ifa_addr || !p->ifa_name) continue;
                char buf[INET6_ADDRSTRLEN] = {0};
                if (p->ifa_addr->sa_family == AF_INET) {
                    auto* s4 = (struct sockaddr_in*)p->ifa_addr;
                    inet_ntop(AF_INET, &s4->sin_addr, buf, sizeof(buf));
                    ifIPs[p->ifa_name].push_back(buf);
                } else if (p->ifa_addr->sa_family == AF_INET6) {
                    auto* s6 = (struct sockaddr_in6*)p->ifa_addr;
                    if (IN6_IS_ADDR_LINKLOCAL(&s6->sin6_addr)) continue;
                    inet_ntop(AF_INET6, &s6->sin6_addr, buf, sizeof(buf));
                    ifIPs[p->ifa_name].push_back(buf);
                }
            }
            freeifaddrs(ifa);
        }
        try {
            for (auto& e : fs::directory_iterator("/sys/class/net")) {
                std::string n = e.path().filename().string();
                if (n == "lo") continue;
                std::string state = trim(readFile(e.path().string() + "/operstate"));
                std::string mac = trim(readFile(e.path().string() + "/address"));
                std::string ips;
                auto it = ifIPs.find(n);
                if (it != ifIPs.end())
                    for (auto& ip : it->second) { if (!ips.empty()) ips += ", "; ips += ip; }
                std::string v = state;
                if (!mac.empty() && mac != "00:00:00:00:00:00") v += " | MAC: " + mac;
                if (!ips.empty()) v += " | IP: " + ips;
                s.rows.push_back({n, v});
            }
        } catch (...) {}
        rep.push_back(std::move(s));
    }
    // 服务与软件
    {
        Section s{"服务与软件", {}};
        s.rows.push_back({"软件包", detectPackages()});
        std::string running = trim(execCmd("systemctl list-units --type=service --state=running --no-pager --no-legend 2>/dev/null | wc -l"));
        std::string loaded = trim(execCmd("systemctl list-unit-files --type=service --no-pager --no-legend 2>/dev/null | wc -l"));
        std::string failed = trim(execCmd("systemctl list-units --type=service --state=failed --no-pager --no-legend 2>/dev/null | wc -l"));
        if (!running.empty() && !loaded.empty())
            s.rows.push_back({"systemd 服务", "运行中 " + running + " / 已安装 " + loaded + " / 失败 " + failed});
        std::string snaps = trim(execCmd("snap list 2>/dev/null | wc -l"));
        if (!snaps.empty() && snaps != "0") s.rows.push_back({"Snap 应用", snaps});
        rep.push_back(std::move(s));
    }
    // 用户与会话
    {
        Section s{"用户与会话", {}};
        std::vector<std::string> users;
        std::string passwd = readFile("/etc/passwd");
        std::istringstream in(passwd);
        std::string line;
        while (std::getline(in, line)) {
            std::vector<std::string> f = split(line, ":");
            if (f.size() < 7) continue;
            long uid = std::strtol(f[2].c_str(), nullptr, 10);
            if (uid < 1000) continue;
            std::string shell = f[6];
            if (shell.find("nologin") != std::string::npos) continue;
            users.push_back(f[0] + " (uid=" + f[2] + ", " + shell + ")");
        }
        s.rows.push_back({"普通用户", users.empty() ? "无" : [&]{
            std::string r; for (auto& x : users) { if (!r.empty()) r += ", "; r += x; } return r; }()});
        std::string who = trim(execCmd("who 2>/dev/null | awk '{print $1\"@\"$2\" (\"$3\" \"$4\")\"}' | sort -u"));
        if (!who.empty()) s.rows.push_back({"登录会话", who});
        rep.push_back(std::move(s));
    }
    // 环境与本地化
    {
        Section s{"环境与本地化", {}};
        static const std::vector<std::pair<const char*, const char*>> envs = {
            {"USER", "USER"}, {"LOGNAME", "LOGNAME"}, {"HOME", "HOME"},
            {"SHELL", "SHELL"}, {"LANG", "LANG"}, {"LC_ALL", "LC_ALL"},
            {"TERM", "TERM"}, {"TERM_PROGRAM", "TERM_PROGRAM"},
            {"XDG_SESSION_TYPE", "会话类型"}, {"XDG_CURRENT_DESKTOP", "桌面环境"},
            {"DISPLAY", "DISPLAY"}, {"WAYLAND_DISPLAY", "WAYLAND_DISPLAY"},
            {"EDITOR", "EDITOR"}, {"VISUAL", "VISUAL"},
        };
        for (auto& [env, label] : envs) {
            const char* v = getenv(env);
            if (v && *v) s.rows.push_back({label, v});
        }
        std::string tz = trim(readFile("/etc/timezone"));
        if (tz.empty()) {
            char buf[64] = {0};
            time_t t = time(nullptr);
            struct tm tmv {};
            localtime_r(&t, &tmv);
            strftime(buf, sizeof(buf), "%Z %z", &tmv);
            tz = buf;
        }
        s.rows.push_back({"时区", tz});
        rep.push_back(std::move(s));
    }
    // 设备列表
    {
        Section s{"设备列表", {}};
        std::string usb = trim(execCmd("lsusb 2>/dev/null"));
        if (!usb.empty()) s.rows.push_back({"USB 设备", usb});
        std::string pci = trim(execCmd("lspci 2>/dev/null"));
        if (!pci.empty()) s.rows.push_back({"PCI 设备", pci});
        rep.push_back(std::move(s));
    }
}

// ---------------- 导出写入 ----------------
static std::string htmlEscape(const std::string& s) {
    std::string o;
    for (unsigned char c : s) {
        switch (c) {
            case '&': o += "&amp;"; break;
            case '<': o += "&lt;"; break;
            case '>': o += "&gt;"; break;
            case '"': o += "&quot;"; break;
            case '\'': o += "&#39;"; break;
            default: o += (char)c;
        }
    }
    return o;
}

static std::string csvEscape(const std::string& s) {
    if (s.find_first_of(",\"\n") == std::string::npos) return s;
    std::string o = "\"";
    for (char c : s) {
        if (c == '"') o += "\"\"";
        else o += c;
    }
    o += "\"";
    return o;
}

static bool writeTxt(const Report& rep, const std::string& path) {
    std::ofstream f(path);
    if (!f) return false;
    f << "simple-neofetch 系统信息报告\n";
    f << "生成时间: " << timestamp() << "\n";
    f << std::string(60, '=') << "\n";
    for (auto& sec : rep) {
        f << "\n[" << sec.title << "]\n";
        size_t maxL = 0;
        for (auto& r : sec.rows) maxL = std::max(maxL, r.label.size());
        for (auto& r : sec.rows) {
            f << "  " << r.label << std::string(maxL - r.label.size(), ' ') << ": " << r.value << "\n";
        }
    }
    f << "\n" << std::string(60, '=') << "\n";
    return true;
}

static bool writeCsv(const Report& rep, const std::string& path) {
    std::ofstream f(path);
    if (!f) return false;
    if (rep.size() == 1 && rep[0].title == "系统概况")
        f << "Label,Value\n";
    else
        f << "Section,Label,Value\n";
    for (auto& sec : rep) {
        for (auto& r : sec.rows) {
            if (rep.size() == 1 && rep[0].title == "系统概况")
                f << csvEscape(r.label) << "," << csvEscape(r.value) << "\n";
            else
                f << csvEscape(sec.title) << "," << csvEscape(r.label) << "," << csvEscape(r.value) << "\n";
        }
    }
    return true;
}

static bool writeHtml(const Report& rep, const std::string& path) {
    std::ofstream f(path);
    if (!f) return false;
    char hn[256] = {0};
    gethostname(hn, sizeof(hn) - 1);
    size_t totalRows = 0;
    for (auto& sec : rep) totalRows += sec.rows.size();
    f << "<!DOCTYPE html>\n<html lang=\"zh-CN\">\n<head>\n"
      << "<meta charset=\"utf-8\">\n"
      << "<meta name=\"viewport\" content=\"width=device-width, initial-scale=1\">\n"
      << "<title>simple-neofetch 系统报告 - " << htmlEscape(hn) << "</title>\n"
      << "<style>\n"
      << ":root{--bg:#f5f6f8;--card:#fff;--fg:#1c2333;--muted:#667;--line:#e3e6ec;--acc:#e95420;--hl:#fff3e8}\n"
      << "body.dark{--bg:#14161c;--card:#1e2129;--fg:#e6e8ee;--muted:#9aa1b2;--line:#2c3140;--acc:#f0844f;--hl:#2a2118}\n"
      << "*{box-sizing:border-box;margin:0;padding:0}\n"
      << "body{background:var(--bg);color:var(--fg);font:15px/1.6 'Segoe UI',system-ui,'PingFang SC','Microsoft YaHei',sans-serif;padding:24px}\n"
      << ".wrap{max-width:980px;margin:0 auto}\n"
      << "header{display:flex;flex-wrap:wrap;gap:12px;align-items:baseline;justify-content:space-between;margin-bottom:16px}\n"
      << "h1{font-size:22px;color:var(--acc)}\n"
      << ".meta{color:var(--muted);font-size:13px}\n"
      << ".toolbar{display:flex;flex-wrap:wrap;gap:8px;margin-bottom:16px}\n"
      << "input#search{flex:1;min-width:220px;padding:8px 12px;border:1px solid var(--line);border-radius:8px;background:var(--card);color:var(--fg);font-size:14px}\n"
      << "button{padding:8px 14px;border:1px solid var(--line);border-radius:8px;background:var(--card);color:var(--fg);cursor:pointer;font-size:13px}\n"
      << "button:hover{border-color:var(--acc);color:var(--acc)}\n"
      << ".card{border:1px solid var(--line);border-radius:12px;background:var(--card);margin-bottom:14px;overflow:hidden}\n"
      << ".sec-title{display:flex;align-items:center;gap:10px;padding:12px 16px;cursor:pointer;user-select:none;font-size:16px;font-weight:600}\n"
      << ".sec-title:hover{background:var(--hl)}\n"
      << ".sec-title .cnt{font-size:12px;color:var(--muted);background:var(--line);border-radius:10px;padding:1px 8px}\n"
      << ".sec-title .arr{margin-left:auto;transition:transform .15s}\n"
      << ".card.collapsed .arr{transform:rotate(-90deg)}\n"
      << ".card.collapsed .rows{display:none}\n"
      << ".rows{border-top:1px solid var(--line)}\n"
      << ".row{display:flex;gap:12px;padding:7px 16px;border-bottom:1px solid var(--line);align-items:baseline}\n"
      << ".row:last-child{border-bottom:none}\n"
      << ".row:hover{background:var(--hl)}\n"
      << ".row .label{flex:0 0 170px;font-weight:600;color:var(--acc)}\n"
      << ".row .value{flex:1;word-break:break-all;white-space:pre-wrap}\n"
      << ".row button.copy-row{flex:0 0 auto;opacity:0;border:none;background:none;color:var(--muted);font-size:13px;cursor:pointer}\n"
      << ".row:hover button.copy-row{opacity:1}\n"
      << "button.copy-sec{margin-left:auto;font-size:12px;padding:3px 10px}\n"
      << ".noshow{display:none!important}\n"
      << "#empty{display:none;text-align:center;color:var(--muted);padding:40px 0}\n"
      << "@media(max-width:640px){.row{flex-direction:column;gap:2px}.row .label{flex:none}}\n"
      << "</style>\n</head>\n<body>\n<div class=\"wrap\">\n"
      << "<header><h1>⚡ simple-neofetch 系统信息报告</h1><div class=\"meta\">主机 " << htmlEscape(hn)
      << " · 生成时间 " << timestamp() << " · 共 " << rep.size() << " 节 / " << totalRows << " 项</div></header>\n"
      << "<div class=\"toolbar\">\n"
      << "<input id=\"search\" type=\"text\" placeholder=\"🔍 搜索标签或值…（实时过滤）\">\n"
      << "<button id=\"btn-theme\" title=\"切换深色/浅色\">🌙 深色模式</button>\n"
      << "<button id=\"btn-expand\">展开全部</button>\n"
      << "<button id=\"btn-collapse\">收起全部</button>\n"
      << "<button id=\"btn-copy-all\">复制全文</button>\n"
      << "</div>\n<main id=\"main\">\n";
    int idx = 0;
    for (auto& sec : rep) {
        f << "<section class=\"card\" data-idx=\"" << idx << "\">\n"
          << "<h2 class=\"sec-title\"><span class=\"arr\">▼</span>" << htmlEscape(sec.title)
          << " <span class=\"cnt\">" << sec.rows.size() << " 项</span>"
          << "<button class=\"copy-sec\" title=\"复制本节\">复制本节</button></h2>\n"
          << "<div class=\"rows\">\n";
        for (auto& r : sec.rows) {
            f << "<div class=\"row\" data-s=\"" << idx << "\" data-label=\"" << htmlEscape(r.label)
              << "\" data-value=\"" << htmlEscape(r.value) << "\">\n"
              << "<span class=\"label\">" << htmlEscape(r.label) << "</span>\n"
              << "<span class=\"value\">" << htmlEscape(r.value) << "</span>\n"
              << "<button class=\"copy-row\" title=\"复制此行\">⧉</button>\n</div>\n";
        }
        f << "</div>\n</section>\n";
        idx++;
    }
    f << "</main>\n<div id=\"empty\">没有匹配的结果</div>\n"
      << "<footer style=\"margin-top:24px;text-align:center;color:var(--muted);font-size:12px\">"
      << "由 simple-neofetch v1.1.0 生成</footer>\n"
      << "<script>\n"
      << "const cards=[...document.querySelectorAll('.card')];\n"
      << "const rows=[...document.querySelectorAll('.row')];\n"
      << "// 折叠/展开\n"
      << "document.querySelectorAll('.sec-title').forEach(t=>t.addEventListener('click',e=>{\n"
      << "  if(e.target.classList.contains('copy-sec'))return;\n"
      << "  t.parentElement.classList.toggle('collapsed');\n"
      << "}));\n"
      << "document.getElementById('btn-expand').onclick=()=>cards.forEach(c=>c.classList.remove('collapsed'));\n"
      << "document.getElementById('btn-collapse').onclick=()=>cards.forEach(c=>c.classList.add('collapsed'));\n"
      << "// 深色模式\n"
      << "const btnT=document.getElementById('btn-theme');\n"
      << "btnT.onclick=()=>{document.body.classList.toggle('dark');\n"
      << "  btnT.textContent=document.body.classList.contains('dark')?'☀️ 浅色模式':'🌙 深色模式';};\n"
      << "// 搜索过滤（实时）\n"
      << "const empty=document.getElementById('empty');\n"
      << "document.getElementById('search').addEventListener('input',e=>{\n"
      << "  const q=e.target.value.trim().toLowerCase();let vis=0;\n"
      << "  rows.forEach(r=>{\n"
      << "    const hit=!q||r.dataset.label.toLowerCase().includes(q)||r.dataset.value.toLowerCase().includes(q);\n"
      << "    r.classList.toggle('noshow',!hit);if(hit)vis++;\n"
      << "  });\n"
      << "  cards.forEach(c=>{const any=[...c.querySelectorAll('.row')].some(r=>!r.classList.contains('noshow'));\n"
      << "    c.classList.toggle('noshow',!any);});\n"
      << "  empty.style.display=vis?'none':'block';\n"
      << "});\n"
      << "// 复制工具\n"
      << "async function copy(text){try{await navigator.clipboard.writeText(text);}\n"
      << "  catch(e){const ta=document.createElement('textarea');ta.value=text;document.body.appendChild(ta);\n"
      << "    ta.select();document.execCommand('copy');ta.remove();}}\n"
      << "document.querySelectorAll('.copy-row').forEach(b=>b.onclick=()=>{\n"
      << "  const r=b.closest('.row');copy(r.dataset.label+': '+r.dataset.value);\n"
      << "  const t=b.textContent;b.textContent='✓';setTimeout(()=>b.textContent=t,800);});\n"
      << "document.querySelectorAll('.copy-sec').forEach(b=>b.onclick=()=>{\n"
      << "  const sec=b.closest('.card');const lines=[...sec.querySelectorAll('.row')]\n"
      << "    .map(r=>r.dataset.label+': '+r.dataset.value).join('\\n');copy(lines);\n"
      << "  const t=b.textContent;b.textContent='✓ 已复制';setTimeout(()=>b.textContent=t,1200);});\n"
      << "document.getElementById('btn-copy-all').onclick=()=>{\n"
      << "  const all=rows.map(r=>r.dataset.label+': '+r.dataset.value).join('\\n');copy(all);\n"
      << "  const b=document.getElementById('btn-copy-all');const t=b.textContent;\n"
      << "  b.textContent='✓ 已复制全文';setTimeout(()=>b.textContent=t,1200);};\n"
      << "</script>\n</div>\n</body>\n</html>\n";
    return true;
}

// 极简 PDF 生成器（无字体嵌入，仅 ASCII；作为浏览器不可用时的兜底）
static bool writeMinimalPdf(const Report& rep, const std::string& path) {
    std::vector<std::string> lines;
    lines.push_back("simple-neofetch system report");
    lines.push_back("generated: " + timestamp());
    lines.push_back(std::string(60, '='));
    for (auto& sec : rep) {
        lines.push_back("");
        lines.push_back("[" + sec.title + "]");
        size_t maxL = 0;
        for (auto& r : sec.rows) maxL = std::max(maxL, r.label.size());
        for (auto& r : sec.rows) {
            std::string line = "  " + r.label + std::string(maxL - r.label.size(), ' ') + ": " + r.value;
            // 换行 + ASCII 化
            while (line.size() > 92) {
                size_t cut = line.rfind(' ', 92);
                if (cut == std::string::npos || cut < 60) cut = 92;
                lines.push_back(line.substr(0, cut));
                line = "    " + line.substr(cut + (line[cut] == ' ' ? 1 : 0));
            }
            lines.push_back(line);
        }
    }
    auto esc = [](const std::string& s) {
        std::string o;
        for (unsigned char c : s) {
            if (c < 32 || c > 126) { o += '?'; continue; }
            if (c == '(' || c == ')' || c == '\\') o += '\\';
            o += (char)c;
        }
        return o;
    };
    int perPage = 52;
    int pages = (int)((lines.size() + perPage - 1) / perPage);
    if (pages < 1) pages = 1;
    std::vector<std::string> pageStreams;
    for (int p = 0; p < pages; p++) {
        std::string s = "BT /F1 10 Tf 50 770 Td 14 TL\n";
        for (int i = p * perPage; i < (int)lines.size() && i < (p + 1) * perPage; i++)
            s += "(" + esc(lines[i]) + ") Tj T*\n";
        s += "ET";
        pageStreams.push_back(s);
    }
    std::ofstream f(path, std::ios::binary);
    if (!f) return false;
    f << "%PDF-1.4\n";
    std::vector<std::pair<int, long>> offsets;
    auto emit = [&](const std::string& body) {
        offsets.push_back({(int)offsets.size() + 1, (long)f.tellp()});
        f << body << "\n";
    };
    emit("1 0 obj\n<< /Type /Catalog /Pages 2 0 R >>\nendobj");
    std::string kids;
    for (int p = 0; p < pages; p++) {
        if (!kids.empty()) kids += " ";
        kids += std::to_string(3 + p * 2) + " 0 R";
    }
    emit("2 0 obj\n<< /Type /Pages /Kids [" + kids + "] /Count " + std::to_string(pages) + " >>\nendobj");
    for (int p = 0; p < pages; p++) {
        int pageObj = 3 + p * 2, contObj = 4 + p * 2;
        emit(std::to_string(pageObj) + " 0 obj\n<< /Type /Page /Parent 2 0 R /MediaBox [0 0 612 792] "
             "/Resources << /Font << /F1 4 0 R >> >> /Contents " + std::to_string(contObj) + " 0 R >>\nendobj");
        emit(std::to_string(contObj) + " 0 obj\n<< /Length " + std::to_string(pageStreams[p].size()) +
             " >>\nstream\n" + pageStreams[p] + "\nendstream\nendobj");
    }
    emit("4 0 obj\n<< /Type /Font /Subtype /Type1 /BaseFont /Helvetica /Encoding /WinAnsiEncoding >>\nendobj");
    long xref = f.tellp();
    f << "xref\n0 " << (offsets.size() + 1) << "\n";
    f << "0000000000 65535 f \n";
    for (auto& [num, off] : offsets) {
        char b[32];
        snprintf(b, sizeof(b), "%010ld 00000 n \n", off);
        f << b;
    }
    f << "trailer\n<< /Size " << (offsets.size() + 1) << " /Root 1 0 R >>\nstartxref\n" << xref << "\n%%EOF\n";
    return true;
}

// PDF：优先用无头浏览器渲染交互 HTML，失败则退回极简 PDF
static bool writePdf(const Report& rep, const std::string& path) {
    const char* home = getenv("HOME");
    std::string tmpHtml = (home ? std::string(home) : "/tmp") + "/.simple-neofetch-tmp.html";
    if (!writeHtml(rep, tmpHtml)) return false;
    std::string url = "file://" + tmpHtml;
    std::vector<std::pair<std::string, std::string>> browsers = {
        {"chromium-daily",   " --headless --disable-gpu --no-sandbox --print-to-pdf="},
        {"chromium",         " --headless --disable-gpu --no-sandbox --print-to-pdf="},
        {"chromium-browser", " --headless --disable-gpu --no-sandbox --print-to-pdf="},
        {"google-chrome",    " --headless --disable-gpu --no-sandbox --print-to-pdf="},
        {"google-chrome-stable", " --headless --disable-gpu --no-sandbox --print-to-pdf="},
        {"brave-browser",    " --headless --disable-gpu --no-sandbox --print-to-pdf="},
        {"firefox",          " --headless --print-to-pdf "},
        {"wkhtmltopdf",      " "},
    };
    for (auto& [bin, flag] : browsers) {
        // 依次在 PATH、~/.local/bin、/usr/local/bin 中查找
        std::string which = trim(execCmd("command -v " + bin + " 2>/dev/null"));
        if (which.empty()) {
            const char* home = getenv("HOME");
            std::string cand1 = home ? std::string(home) + "/.local/bin/" + bin : "";
            std::string cand2 = "/usr/local/bin/" + std::string(bin);
            if (!cand1.empty() && fileExists(cand1)) which = cand1;
            else if (fileExists(cand2)) which = cand2;
        }
        if (which.empty()) continue;
        std::string cmd;
        if (bin == "wkhtmltopdf") cmd = which + " " + url + " " + path;
        else if (bin == "firefox") cmd = which + flag + path + " " + url;
        else cmd = which + flag + path + " " + url;
        execCmd(cmd + " 2>/dev/null");
        if (fileExists(path) && fs::file_size(path) > 500) return true;
    }
    // 兜底：内建极简 PDF
    return writeMinimalPdf(rep, path);
}

static bool exportReport(const Report& rep, ExportFmt fmt, const std::string& path) {
    switch (fmt) {
        case ExportFmt::Txt: return writeTxt(rep, path);
        case ExportFmt::Csv: return writeCsv(rep, path);
        case ExportFmt::Html: return writeHtml(rep, path);
        case ExportFmt::Pdf: return writePdf(rep, path);
        default: return false;
    }
}

// 汇总报告：标准信息 + （可选）booker-all 扩展信息
static Report buildReport(const Options& opt, bool all) {
    Report rep;
    Section sys;
    sys.title = "系统概况";
    for (auto& inf : collectInfo(opt)) sys.rows.push_back({inf.label, inf.value});
    rep.push_back(std::move(sys));
    if (all) collectExtended(rep);
    return rep;
}

// ---------------------------------------------------------------------------
// CLI
// ---------------------------------------------------------------------------
static void printHelp() {
    std::cout <<
        "simple-neofetch " << "1.1.0" << " - a neofetch clone in C++\n"
        "\n"
        "用法: simple-neofetch [选项]\n"
        "\n"
        "信息展示选项:\n"
        "  --ascii_distro <name>  指定 logo（ubuntu|arch|debian|fedora|linux|none|...）\n"
        "  --ascii_colors <list>  自定义 logo 颜色，如 \"3 11\"\n"
        "  --off                  不显示 ASCII logo\n"
        "  --color / --nocolor    强制开启 / 关闭颜色\n"
        "  --info <list>          指定显示的信息项，如 \"os cpu memory\"（空格或逗号分隔）\n"
        "\n"
        "导出选项:\n"
        "  --export <fmt>         导出系统信息为文档: txt | csv | html | pdf\n"
        "                         （html 为可交互页面：搜索/折叠/复制/深色模式）\n"
        "  --booker-all [fmt]     导出系统全部信息（含硬件/分区/模块/网络/服务/用户等\n"
        "                         扩展章节），默认 html\n"
        "  -o, --output <file>    指定导出文件路径（默认 simple-neofetch-<时间戳>.<扩展名>）\n"
        "\n"
        "配置文件选项:\n"
        "  --config <file>        使用指定的配置文件（默认 ~/.config/simple-neofetch）\n"
        "  --write-config         生成默认配置文件到 ~/.config/simple-neofetch 后退出\n"
        "\n"
        "其他:\n"
        "  -h, --help             显示本帮助\n"
        "  -v, --version          显示版本号\n"
        "\n"
        "可显示的信息项: title os host kernel uptime packages shell resolution de wm\n"
        "  wmtheme theme icons terminal terminal_font cpu gpu memory disk battery local_ip\n";
}

int main(int argc, char** argv) {
    Options opt;

    // 第一遍：只收集 --config / --write-config（加载配置前需要知道配置文件路径）
    std::string configPath;
    bool writeConfig = false;
    for (int i = 1; i < argc; i++) {
        std::string a = argv[i];
        if (a == "--config" && i + 1 < argc) configPath = argv[++i];
        else if (a == "--write-config") writeConfig = true;
    }

    // 读取配置：系统默认 → 用户显式指定的配置 / 用户默认配置
    loadConfigFile("/etc/simple-neofetch.conf", opt);
    if (!configPath.empty()) {
        loadConfigFile(configPath, opt);
    } else {
        loadConfigFile(defaultConfigPath(), opt);
    }

    // 第二遍：CLI 参数覆盖配置
    bool asciiOff = false;
    bool bookerAll = false;
    ExportFmt exportFmt = ExportFmt::None;
    std::string outputPath;
    auto isFmt = [](const std::string& s) { return parseExportFmt(s) != ExportFmt::None; };
    for (int i = 1; i < argc; i++) {
        std::string a = argv[i];
        if (a == "-h" || a == "--help") { printHelp(); return 0; }
        if (a == "-v" || a == "--version") { std::cout << "simple-neofetch 1.1.0\n"; return 0; }
        if (a == "--config" || a == "--write-config") continue;
        if (a == "--off") asciiOff = true;
        else if (a == "--color") opt.color = true;
        else if (a == "--nocolor") opt.color = false;
        else if ((a == "--ascii_distro" || a == "--ascii") && i + 1 < argc)
            opt.asciiDistro = toLower(argv[++i]);
        else if (a == "--ascii_colors" && i + 1 < argc) {
            opt.asciiColors.clear();
            for (auto& t : split(argv[++i], " ,")) {
                int c = std::atoi(t.c_str());
                if (c >= 0 && c <= 15) opt.asciiColors.push_back(c);
            }
        }
        else if (a == "--info" && i + 1 < argc) {
            opt.info.clear();
            for (auto& t : split(argv[++i], " ,")) {
                if (!t.empty()) opt.info.push_back(toLower(t));
            }
        }
        else if (a == "--export") {
            // 格式可选：紧跟一个合法格式名则消费，否则默认 html
            if (i + 1 < argc && isFmt(argv[i + 1])) exportFmt = parseExportFmt(argv[++i]);
            else exportFmt = ExportFmt::Html;
        }
        else if (a == "--booker-all") {
            bookerAll = true;
            if (i + 1 < argc && isFmt(argv[i + 1])) exportFmt = parseExportFmt(argv[++i]);
            else if (exportFmt == ExportFmt::None) exportFmt = ExportFmt::Html;
        }
        else if ((a == "-o" || a == "--output") && i + 1 < argc) outputPath = argv[++i];
        else {
            std::cerr << "simple-neofetch: 未知选项: " << a << "\n"
                      << "用 --help 查看用法\n";
            return 1;
        }
    }

    if (asciiOff) opt.ascii = false;

    if (writeConfig) {
        std::string p = configPath.empty() ? defaultConfigPath() : configPath;
        std::ofstream f(p);
        if (!f) {
            std::cerr << "simple-neofetch: 无法写入 " << p << "\n";
            return 1;
        }
        f << kConfigTemplate;
        std::cout << "已写入默认配置: " << p << "\n";
        return 0;
    }

    // 导出模式：--export / --booker-all
    if (exportFmt != ExportFmt::None) {
        Report rep = buildReport(opt, bookerAll);
        std::string path = outputPath;
        if (path.empty())
            path = "simple-neofetch-" + timestamp() + "." + fmtExt(exportFmt);
        if (!exportReport(rep, exportFmt, path)) {
            std::cerr << "simple-neofetch: 导出失败: " << path << "\n";
            return 1;
        }
        size_t total = 0;
        for (auto& s : rep) total += s.rows.size();
        std::cout << "已导出 " << (bookerAll ? "全部信息（" + std::to_string(rep.size()) + " 节）" :
                                   std::to_string(rep.size()) + " 节")
                  << " / " << total << " 项 → " << path
                  << " (" << (long long)fs::file_size(path) << " 字节)\n";
        return 0;
    }

    // 颜色自动检测
    if (opt.color && !isatty(STDOUT_FILENO)) opt.color = false;

    // 选择 logo（distroId 会先解析 /etc/os-release）
    std::vector<Logo> logos = buildLogos();
    const Logo* logo = nullptr;
    std::string distro = distroId().empty() ? "linux" : distroId();
    if (opt.asciiDistro != "none" && opt.asciiDistro != "off") {
        std::string want = opt.asciiDistro == "auto" ? distro : opt.asciiDistro;
        for (auto& lg : logos)
            if (lg.name == want) { logo = &lg; break; }
        if (!logo) {
            for (auto& lg : logos)
                if (lg.name == "linux") { logo = &lg; break; }
        }
    }

    std::vector<Info> infos = collectInfo(opt);
    if (logo) {
        printScreen(opt, *logo, infos);
    } else {
        // 无 logo：只打印信息
        size_t maxLabel = 0;
        for (auto& inf : infos)
            if (!inf.label.empty()) maxLabel = std::max(maxLabel, inf.label.size());
        int logoColor = opt.asciiColors.empty() ? 3 : opt.asciiColors[0];
        if (logoColor >= 8) logoColor -= 8;
        for (auto& inf : infos) {
            if (inf.label.empty()) {
                std::cout << (opt.color ? bold(true) : "") << inf.value;
                if (opt.color) std::cout << RST;
                std::cout << "\n";
            } else {
                std::string pad = std::string(maxLabel - inf.label.size(), ' ');
                std::cout << fg(logoColor, opt.color) << bold(opt.color) << inf.label;
                if (opt.color) std::cout << RST;
                std::cout << pad << ": " << inf.value << "\n";
            }
        }
    }
    return 0;
}
