#include "survey_desk.h"
#include <cmath>
#include <cwchar>
#include <unordered_set>
#include "gamersky_fold.h"
#include "survey_rules.h"
#include "vicehook_dyn.h"

namespace lmap {
namespace {
constexpr uint32_t kKeySerials = 0x40000000u;
constexpr uint64_t kLookMs = 250;
constexpr double kJumpM = 60.0;  // in a quarter of a second: a teleport
}  // namespace

bool SurveyDesk::placeBySurvey(OverlayAppState& st, const std::string& key) {
    const Marker* m = st.data.getMarker(st.data.refOf(key));
    if (!m || st.edits.locked()) return false;  // what was decided is not known yet
    if (const MarkerEdit* e = st.edits.find(key); e && (e->hasPlace || e->original)) return false;
    const SurveyRecord* r = st.surveys.best(*m);
    if (!r || correctionFor(*r, *m) != Correction::Automatic) return false;
    MarkerEdit& e = st.edits.edit(key);
    e.hasPlace = true;
    e.byHand = false;
    e.x = r->x;
    e.y = r->y;
    e.z = r->z;
    e.survey = r->id;
    vh::log("Survey: %s moved %.1f m", key.c_str(), std::hypot(r->x - m->ox, r->y - m->oy));
    return true;
}

void SurveyDesk::placeAll(OverlayAppState& st) {
    foldEdits(st.data, st.edits, st.baseDir, ProgressStore::now());
    int placed = 0;
    for (const auto& key : st.surveys.markers()) placed += placeBySurvey(st, key) ? 1 : 0;
    if (placed > 0) st.edits.save();
    st.data.applyEdits(st.edits);
}

void SurveyDesk::openRecorder(OverlayAppState& st) {
    if (m_recorder) return;
    m_recorder = std::make_unique<SurveyRecorder>(SurveyStore(st.baseDir / "releves"),
                                                  [window = m_game] { return makeGameCapture(window->load()); });
}

void SurveyDesk::init(OverlayAppState& st, const GameItemMap& items) {
    const auto folder = st.baseDir / "releves";
    st.edits.load(folder / "fiches.json");
    auto records = SurveyStore(folder).readAll();
    foldSurveys(st.data, records);
    st.surveys.load(records);
    placeAll(st);
    if (!st.edits.all().empty()) vh::log("Cards: %zu changed by the player or a survey", st.edits.all().size());
    std::unordered_set<std::string> keys;
    for (const auto& item : items.items()) {
        if (item.kind == 'c') {
            keys.insert(item.progressKey);
        } else if (item.kind == 'p' || item.kind == 'n') {
            if (const auto* pool = items.pool(item.progressKey)) keys.insert(pool->begin(), pool->end());
        } else if (item.kind == 's') {
            const auto set = items.sets().find(item.progressKey);
            if (set != items.sets().end()) keys.insert(set->second.progressKeys.begin(), set->second.progressKeys.end());
        }
    }
    m_keys.assign(keys.begin(), keys.end());
}

std::string SurveyDesk::newId() { return ProgressStore::now() + "-" + std::to_string(++m_count); }

void SurveyDesk::matched(uint32_t hash, const std::string& marker, bool learnt) {
    if (m_recorder) m_pending.matched(hash, marker, marker.empty() ? MarkerLink::None : learnt ? MarkerLink::Learnt : MarkerLink::Near, GetTickCount64());
}

void SurveyDesk::tick(OverlayAppState& st, SharedBridge& bridge, const PlayerTelemetry& tel, const GameItemMap& items,
                      HWND game) {
    const bool on = st.cfg.surveys;
    bridge.surveysOn.store(on && st.cfg.gameSync, std::memory_order_relaxed);
    const bool keyAsked = std::exchange(st.photoAsked, false);
    if (on && !m_recorder) {
        openRecorder(st);
        vh::log("Survey: on, %zu markers the game can report", m_keys.size());
    }
    const uint64_t nowMs = GetTickCount64();
    if (nowMs >= m_retryMs) {
        m_retryMs = nowMs + 5000;
        if (st.edits.retry()) placeAll(st);
    }
    if (!st.photoToDelete.empty()) {  // from the card, surveys on or not
        const std::string photo = std::exchange(st.photoToDelete, {});
        if (const SurveyRecord* r = st.surveys.withPhoto(st.card.key, photo)) {
            SurveyRecord without = *r;
            openRecorder(st);
            m_recorder->removePhoto(without, photo);
            std::erase(without.photos, photo);
            st.surveys.add(without);
        }
    }
    if (!m_recorder) return;
    m_game->store(game);

    std::vector<Pickup> seen;
    std::vector<std::pair<uint32_t, uint32_t>> resolved;
    if (const int cancelled = bridge.takePickups(seen, resolved)) {
        for (auto& [serial, record] : m_pending.cancel(cancelled == 2, nowMs)) m_recorder->write(serial, std::move(record));
    }
    for (const auto& p : seen) {
        m_recorder->keep(p.serial, p.atMs);
        m_pending.seen(p, newId());
    }
    for (const auto& [serial, hash] : resolved) {
        m_pending.resolved(serial, hash);
        const GameItem* item = items.find(hash);
        if (!item) continue;
        if (item->kind == 'c') m_pending.matched(hash, item->progressKey, MarkerLink::Exact, nowMs);
        else if (item->kind == 's') m_pending.matched(hash, {}, MarkerLink::None, nowMs);  // ticked only with its whole set
    }
    if (on && keyAsked) photoKey(st, tel, nowMs, bridge.gameVersion);

    if (nowMs >= m_lookNextMs) {
        m_lookNextMs = nowMs + kLookMs;
        if (tel.valid) {
            if (m_hadPlace && std::hypot(tel.wx - m_lastX, tel.wy - m_lastY) > kJumpM) m_recorder->forget();
            m_lastX = tel.wx;
            m_lastY = tel.wy;
        }
        m_hadPlace = tel.valid;
        double nearest = -1.0;
        const bool could = photoWanted(on && st.cfg.gameSync, tel, st.nativeMap.active, st.menuOpen, 0.0);
        if (could && st.data.nearestUncollectedKey(m_keys, tel.wx, tel.wy, kPhotoNearM, &nearest).empty()) nearest = -1.0;
        m_recorder->watch(could && nearest >= 0.0);
    }

    for (auto& [serial, record] : m_pending.ready(nowMs)) {
        record.gameBuild = bridge.gameVersion;
        vh::log("Survey: %08X (%08X) -> %s", record.hash, record.category, record.marker.empty() ? "no marker" : record.marker.c_str());
        m_recorder->write(serial, std::move(record));
    }
    tellResults(st);
}

void SurveyDesk::photoKey(OverlayAppState& st, const PlayerTelemetry& tel, uint64_t nowMs, uint32_t build) {
    if (!tel.valid) return;
    SurveyRecord record;
    record.id = newId();
    record.byKey = true;
    record.x = tel.wx;
    record.y = tel.wy;
    record.z = tel.wz;
    record.headingRad = tel.pedHeadingRad;
    record.speedMs = tel.speedMs;
    record.onFoot = !tel.inVehicle;
    record.gameBuild = build;
    m_keyTitle.clear();
    if (const Marker* m = st.data.getMarker(st.data.nearestMarker(st.cfg.source, tel.wx, tel.wy, kPhotoKeyM))) {
        record.marker = m->progressKey;
        record.link = MarkerLink::Near;
        m_keyTitle = m->displayTitle();
    }
    const uint32_t serial = kKeySerials + ++m_keySerial;
    m_recorder->keep(serial, nowMs, true);
    m_recorder->write(serial, std::move(record));
}

void SurveyDesk::tellResults(OverlayAppState& st) {
    for (const auto& r : m_recorder->takeResults()) {
        st.surveys.add(r.record);
        if (placeBySurvey(st, r.record.marker)) {
            st.data.applyEdit(r.record.marker, st.edits.find(r.record.marker));
            st.edits.save();
            const Marker* m = st.data.getMarker(st.data.refOf(r.record.marker));
            wchar_t toast[160];
            std::swprintf(toast, 160, st.texts.text("survey.moved"), std::hypot(m->wx - m->ox, m->wy - m->oy));
            st.showToast(toast, 4.0);
        }
        if (!r.written) {
            if (!std::exchange(m_failTold, true)) {
                vh::log("Survey: releves.jsonl cannot be written now, tried again every five seconds");
                st.showToast(st.texts.text("survey.failed"), 6.0);
            }
            continue;
        }
        m_failTold = false;
        if (r.full && !std::exchange(m_fullTold, true)) {
            vh::log("Survey: 1 GB of pictures, positions only from now on");
            st.showToast(st.texts.text("survey.full"), 6.0);
            continue;
        }
        if (r.serial <= kKeySerials) continue;
        if (r.photos == 0) {
            st.showToast(st.texts.text("survey.no_photo"), 4.0);
        } else if (r.serial != kKeySerials + m_keySerial || m_keyTitle.empty()) {
            st.showToast(st.texts.text("survey.photo_alone"), 4.0);
        } else {
            wchar_t toast[256];
            std::swprintf(toast, 256, st.texts.text("survey.photo"), m_keyTitle.substr(0, 120).c_str());
            st.showToast(toast, 4.0);
        }
    }
}

void SurveyDesk::stop(OverlayAppState& st) {
    st.edits.retry();
    if (!m_recorder) return;
    for (auto& [serial, record] : m_pending.ready(GetTickCount64(), true)) m_recorder->write(serial, std::move(record));
    m_recorder->stop();
    m_recorder.reset();
}

}  // namespace lmap
