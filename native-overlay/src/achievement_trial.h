#pragma once
// Trial build only (LMAP_ACHIEVEMENT_TRIAL): what the game says of its achievements goes to
// LeonidaMap\succes_essai.txt, and one message of the game's own is shown, with the frames a second around it.
#include <algorithm>
#include <array>
#include <atomic>
#include <cstdint>
#include <cstdio>
#include <cstdlib>
#include <ctime>
#include <filesystem>
#include <fstream>
#include <mutex>
#include <string>

#include "achievements.h"
#include "game_build.h"
#include "game_notice.h"
#include "vicehook_dyn.h"

namespace lmap {

class AchievementTrial {
public:
    // On a thread of its own from the start of the game: the script only runs 70 s later or more, when the game may
    // already be telling its achievements. The other achievements mods go first, they want the addresses untouched.
    void listen() {
        for (Sleep(8000); !m_stopped; Sleep(250)) {
            const uint32_t build = vh::api().getGameVersion ? vh::api().getGameVersion() : 0u;
            void* base = vh::api().getGameBase ? vh::api().getGameBase() : nullptr;
            if (!base || build == 0) continue;
            std::lock_guard<std::mutex> lk(m_startMtx);
            if (m_stopped) return;
            const auto state = build == kKnownGameBuild ? AchievementWatch::tryStart(base, m_inbox) : AchievementWatch::State::Refused;
            if (state == AchievementWatch::State::Waiting) continue;
            m_otherBuild = build != kKnownGameBuild;
            m_listenMs = GetTickCount64();
            m_state = state;
            return;
        }
    }

    // At every frame of the game's script; playing: the player has been there for a while
    void tick(uint64_t nowMs, const std::filesystem::path& folder, bool playing) {
        if (m_stopped) return;
        if (m_startMs == 0) {
            m_startMs = nowMs;
            m_file = folder / "succes_essai.txt";
            write("== session, Leonida's script starts");
        }
        frames(nowMs);
        if (playing) asked(nowMs);
        const auto state = m_state.load();
        if (!m_settled && state != AchievementWatch::State::Waiting) {
            m_settled = true;
            write(std::string(state == AchievementWatch::State::Listening ? "listening: " : "NOT listening: ") +
                  (m_otherBuild ? "another version of the game" : AchievementWatch::detail()) + ", " +
                  std::to_string((static_cast<int64_t>(m_startMs) - static_cast<int64_t>(m_listenMs)) / 1000) + " s before the script");
        } else if (!m_settled && !m_waitTold && nowMs - m_startMs > 10000) {
            m_waitTold = true;
            write(std::string("still waiting to listen: ") + AchievementWatch::detail());
        }
        for (const auto& r : m_inbox.take()) {
            int& best = m_percent[static_cast<size_t>(r.id)];
            write("achievement " + std::to_string(r.id) + " " + std::to_string(r.percent) + "%" +
                  (best < 0 ? " (first told)" : best == r.percent ? " (told again)" : " (was " + std::to_string(best) + "%)"));
            best = r.percent;
            m_lastTold = nowMs;
        }
        // One message, once the game has told everything and the player is playing
        if (m_notice == 0 && m_tries < 5 && nowMs >= m_nextMs && playing && m_lastTold != 0 && nowMs - m_lastTold > 20000) {
            ++m_tries;
            m_nextMs = nowMs + 5000;
            const auto done = std::count(m_percent.begin(), m_percent.end(), 100);
            const auto told = std::count_if(m_percent.begin(), m_percent.end(), [](int p) { return p >= 0; });
            write("told: " + std::to_string(told) + " achievements, " + std::to_string(done) + " unlocked");
            write("frames a second before the message: " + std::to_string(m_fps));
            const std::string body = std::to_string(done) + " succ\xC3\xA8s sur 54 retrouv\xC3\xA9s";
            if (!m_gameNotice.attach()) {
                m_tries = 5;
                write("message: VISE does not offer it");
            } else if (const auto answer = m_gameNotice.toast("Leonida", body.c_str(), 6.0f); answer == VISE_OK) {
                write("message shown");
                m_notice = m_fpsMs = nowMs;
                m_frames = 0;
            } else {
                write("message refused by VISE: " + std::to_string(static_cast<int>(answer)));
            }
        }
    }

    // A message asked for from outside while the game runs: LeonidaMap\succes_message.txt, "kind 0-4|seconds|title|body"
    void asked(uint64_t nowMs) {
        if (nowMs < m_askMs) return;
        m_askMs = nowMs + 1000;
        const auto path = m_file.parent_path() / "succes_message.txt";
        std::error_code ec;
        if (!std::filesystem::exists(path, ec)) return;
        std::string kind, seconds, title, body;
        {
            std::ifstream in(path);
            std::getline(in, kind, '|');
            std::getline(in, seconds, '|');
            std::getline(in, title, '|');
            std::getline(in, body);
        }
        std::filesystem::remove(path, ec);
        const int k = std::atoi(kind.c_str());
        if (k < 0 || k > 4 || !m_gameNotice.attach()) return;
        const auto answer = m_gameNotice.show(static_cast<vise_gameui_notice_kind_t>(k), title.c_str(), body.c_str(),
                                              static_cast<float>(std::atof(seconds.c_str())));
        write("asked: kind " + std::to_string(k) + ", VISE answers " + std::to_string(static_cast<int>(answer)) + ", frames a second " +
              std::to_string(m_fps));
    }

    void stop() {
        if (m_stopped.exchange(true)) return;
        {
            std::lock_guard<std::mutex> lk(m_startMtx);
            AchievementWatch::stop();
        }
        write("== end");
    }

private:
    // Counted over two seconds
    void frames(uint64_t nowMs) {
        ++m_frames;
        if (nowMs - m_fpsMs < 2000) return;
        m_fps = static_cast<int>(m_frames * 1000 / (nowMs - m_fpsMs));
        m_frames = 0;
        m_fpsMs = nowMs;
        if (m_notice != 0 && m_after < 5) {
            ++m_after;
            write("frames a second " + std::to_string((nowMs - m_notice) / 1000) + " s after the message: " + std::to_string(m_fps));
        }
    }
    void write(const std::string& line) {
        char when[32] = "";
        const std::time_t now = std::time(nullptr);
        std::tm local{};
        if (localtime_s(&local, &now) == 0) std::strftime(when, sizeof(when), "%H:%M:%S ", &local);
        std::ofstream(m_file, std::ios::app) << when << line << '\n';
        vh::log("Achievements trial: %s", line.c_str());
    }

    AchievementInbox m_inbox;
    GameNotice m_gameNotice;
    std::filesystem::path m_file;
    std::array<int, kAchievements + 1> m_percent = [] { std::array<int, kAchievements + 1> a; a.fill(-1); return a; }();
    uint64_t m_startMs = 0, m_nextMs = 0, m_lastTold = 0, m_askMs = 0, m_notice = 0, m_fpsMs = 0, m_frames = 0;
    int m_fps = 0, m_after = 0, m_tries = 0;
    bool m_settled = false, m_waitTold = false;
    std::atomic<bool> m_stopped{false};
    std::mutex m_startMtx;
    std::atomic<AchievementWatch::State> m_state{AchievementWatch::State::Waiting};
    uint64_t m_listenMs = 0;    // both written before m_state
    bool m_otherBuild = false;
};

}  // namespace lmap
