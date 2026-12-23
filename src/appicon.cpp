#include "appicon.hpp"
#include <algorithm>
#include <cctype>
#include <cstdlib>
#include <filesystem>
#include <fstream>
#include <sstream>

namespace fs = std::filesystem;

static std::string lower(std::string s) {
    for (auto& ch : s)
        ch = std::tolower((unsigned char)ch);
    return s;
}

static std::vector<fs::path> appDirs() {
    const char* home     = getenv("HOME");
    const char* dataHome = getenv("XDG_DATA_HOME");
    const char* dataDirs = getenv("XDG_DATA_DIRS");
    const std::string h  = home ? home : "";

    std::vector<fs::path> out = {dataHome && *dataHome ? fs::path(dataHome) : fs::path(h) / ".local/share"};
    std::stringstream     ss(dataDirs && *dataDirs ? dataDirs : "/usr/local/share:/usr/share");
    for (std::string d; std::getline(ss, d, ':');)
        out.emplace_back(d);
    out.emplace_back(fs::path(h) / ".local/share/flatpak/exports/share");
    out.emplace_back("/var/lib/flatpak/exports/share");
    for (auto& p : out)
        p /= "applications";
    return out;
}

std::vector<std::string> appIconNames(const std::string& cls) {
    if (cls.empty())
        return {};
    const std::string want = lower(cls);
    // Best match wins: file name = class (3), StartupWMClass = class (2), "org.x.Class" suffix (1).
    int             best = 0;
    std::string     icon;
    std::error_code ec;
    for (auto& dir : appDirs())
        for (auto e = fs::directory_iterator(dir, ec); !ec && e != fs::directory_iterator(); e.increment(ec)) {
            if (e->path().extension() != ".desktop")
                continue;
            std::ifstream in(e->path());
            std::string   line, found, wmClass;
            bool          entry = false;
            while (std::getline(in, line)) {
                if (line.starts_with("["))
                    entry = line == "[Desktop Entry]";
                else if (entry && line.starts_with("Icon="))
                    found = line.substr(5);
                else if (entry && line.starts_with("StartupWMClass="))
                    wmClass = line.substr(15);
            }
            const std::string stem  = lower(e->path().stem().string());
            const int         score = stem == want ? 3 : lower(wmClass) == want ? 2 : stem.ends_with("." + want) ? 1 : 0;
            if (score > best && !found.empty()) {
                best = score;
                icon = found;
            }
        }
    std::vector<std::string> out;
    if (!icon.empty())
        out.push_back(icon);
    out.push_back(cls);
    if (want != cls)
        out.push_back(want);
    out.push_back("application-x-executable");
    return out;
}
