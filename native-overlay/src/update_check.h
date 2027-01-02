#pragma once
#include <windows.h>  // __stdcall, which PengVIn's stand-in takes away
#include <memory>
#include <mutex>
#include <string>
#include <vector>

namespace lmap {

// This build, shown in the settings and written to the log
inline constexpr char kVersion[] = "1.57";
inline constexpr wchar_t kReleasePage[] = L"https://github.com/dimouch-design/Leonida-Map-Tracker/releases/latest";

// "v1.16", "1.16.2", "1.17-test1" -> {1, 16}, {1, 16, 2}, {1, 17}. Empty when it does not start with a number.
inline std::vector<int> versionNumbers(const std::string& text) {
    std::vector<int> out;
    size_t i = !text.empty() && (text[0] == 'v' || text[0] == 'V') ? 1 : 0;
    while (i < text.size() && text[i] >= '0' && text[i] <= '9' && out.size() < 4) {
        int n = 0;
        while (i < text.size() && text[i] >= '0' && text[i] <= '9') {
            if (n < 100000) n = n * 10 + (text[i] - '0');
            ++i;
        }
        out.push_back(n);
        if (i >= text.size() || text[i] != '.') break;
        ++i;
    }
    return out;
}

inline bool isNewerVersion(const std::string& candidate, const std::string& current) {
    auto a = versionNumbers(candidate), b = versionNumbers(current);
    if (a.empty() || b.empty()) return false;
    a.resize(4);
    b.resize(4);
    return a > b;
}

// The version at the end of the address GitHub sends "releases/latest" to
// (".../releases/tag/v1.16" -> "1.16"). Only digits and dots get through: the text is shown.
inline std::string versionFromReleaseUrl(const std::string& url) {
    const std::string mark = "/releases/tag/";
    const size_t at = url.rfind(mark);
    if (at == std::string::npos) return {};
    std::string out;
    for (int n : versionNumbers(url.substr(at + mark.size()))) {
        if (!out.empty()) out.push_back('.');
        out += std::to_string(n);
    }
    return out;
}

// Asks GitHub, once, which release is the latest. Started only when the player said yes. One HEAD request
// to the public release page, nothing about the player or the game in it; nothing is downloaded.
class UpdateCheck {
public:
    void start();
    // The latest version, once, when it is newer than this build; empty otherwise.
    std::string takeNewer();

private:
    struct Shared {
        std::mutex mtx;
        bool done = false;
        std::string latest;
    };
    static unsigned long __stdcall run(void* param);
    std::shared_ptr<Shared> m_shared;
};

}  // namespace lmap
