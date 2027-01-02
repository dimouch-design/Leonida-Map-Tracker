// Surveys: pickups seen from the category counters, records and pictures (no game needed)
#include <windows.h>
#include <wincodec.h>
#include <cstdio>
#include <filesystem>
#include <fstream>
#include "../src/config.h"
#include "../src/game_capture.h"
#include "../src/gamersky_fold.h"
#include "../src/pickup_watch.h"
#include "../src/survey_desk.h"
#include "../src/survey_pending.h"
#include "../src/survey_recorder.h"
#include "../src/survey_rules.h"
#include "../src/survey_store.h"
#include "../src/marker_edits.h"
#include "../src/photo_view.h"
#include "../src/survey_index.h"
#include "../src/teleport_plan.h"
#include "../src/text_box.h"

#define CHECK(expr) do { \
    if (!(expr)) { \
        std::fprintf(stderr, "[FAIL] Line %d: %s\n", __LINE__, #expr); \
        return 1; \
    } \
} while (0)

#ifndef LEONIDA_ASSETS_DIR
#define LEONIDA_ASSETS_DIR "../assets"
#endif

using namespace lmap;

namespace {
std::filesystem::path freshFolder(const char* name) {
    const auto dir = std::filesystem::temp_directory_path() / "leonida_test_surveys" / name;
    std::filesystem::remove_all(dir);
    std::filesystem::create_directories(dir);
    return dir;
}

int testPickupWatch() {
    PickupWatch w;
    CHECK(w.update(1, 10) == 0);   // where it starts
    CHECK(w.update(1, 11) == 1);
    CHECK(w.update(1, 11) == 0);
    CHECK(w.update(1, 13) == 2);
    CHECK(w.update(1, 17) == 4);
    CHECK(w.update(1, 22) == 0);   // five: another save
    CHECK(w.update(1, 23) == 1);
    CHECK(w.update(1, 20) == 0);   // down: starts again
    CHECK(w.update(1, 21) == 1);
    CHECK(w.update(2, 5) == 0);    // each category has its own start
    w.reset();
    CHECK(w.update(1, 23) == 0);   // another save, two more: nothing

    // Two of a category within a second: each its own id, the oldest first
    OpenPickups open;
    open.add({1, 7, 0, {}, 1000});
    open.add({2, 7, 0, {}, 1200});
    open.add({3, 9, 0, {}, 1300});
    CHECK(open.wants(7) && open.wants(9) && !open.wants(8));
    Pickup p;
    CHECK(open.take(7, p) && p.serial == 1);
    CHECK(open.take(7, p) && p.serial == 2);
    CHECK(!open.take(7, p) && !open.wants(7));
    open.expire(6299);
    CHECK(open.wants(9));
    open.expire(6301);  // 5 s without an id
    CHECK(!open.wants(9));
    std::printf("[PASS] Pickups seen from the counters\n");
    return 0;
}

SurveyRecord sample() {
    SurveyRecord r;
    r.id = "20261225-204512-3";
    r.hash = 0xDDC7AB2B;
    r.category = 0xB04BDC3A;
    r.marker = "mg:1099445";
    r.link = MarkerLink::Learnt;
    r.x = -830.25; r.y = 769.5; r.z = 3.75;
    r.headingRad = 1.5f; r.speedMs = 2.25f;
    r.gameBuild = 1021;
    r.photos = {"20261225-204512-3-1.jpg", "20261225-204512-3-0.jpg"};
    return r;
}

int testSurveyStore() {
    const auto dir = freshFolder("store é");
    SurveyStore store(dir);
    const SurveyRecord a = sample();
    const std::string line = SurveyStore::toJson(a);
    CHECK(line.find('\n') == std::string::npos && line.find("\\\\") == std::string::npos && line.find(":/") == std::string::npos);
    CHECK(line.find("\"DDC7AB2B\"") != std::string::npos && line.find("\"auto\"") != std::string::npos);
    CHECK(store.append(a));
    SurveyRecord b = a;
    b.id = "20261225-204600-4";
    b.byKey = true;
    b.onFoot = false;
    b.marker.clear();
    b.link = MarkerLink::None;
    b.photos.clear();
    CHECK(store.append(b));
    auto all = store.readAll();
    CHECK(all.size() == 2 && all[0] == a && all[1] == b);

    // Cut in the middle of a line (power cut): the others stay, the next one starts a line of its own
    { std::ofstream f(dir / "releves.jsonl", std::ios::app | std::ios::binary); f << line.substr(0, 40); }
    CHECK(store.readAll().size() == 2);
    SurveyRecord c = a;
    c.id = "20261225-204700-5";
    CHECK(store.append(c));
    CHECK(store.readAll().size() == 3);

    // Held by another program: said, not waited for; then written
    HANDLE held = CreateFileW((dir / "releves.jsonl").c_str(), GENERIC_READ, 0, nullptr, OPEN_EXISTING, 0, nullptr);
    CHECK(held != INVALID_HANDLE_VALUE);
    const ULONGLONG before = GetTickCount64();
    c.id = "20261225-204800-6";
    CHECK(!store.append(c) && GetTickCount64() - before < 1000);
    CloseHandle(held);
    CHECK(store.append(c) && store.readAll().size() == 4);

    // Pictures up to the limit, those of earlier sessions counted; positions go on
    SurveyStore tight(dir, 1000);
    CHECK(tight.writePhoto("a", 0, std::vector<uint8_t>(600, 1)) == "a-0.jpg");
    CHECK(tight.photoRoom(400) && !tight.photoRoom(401));
    CHECK(tight.writePhoto("a", 1, std::vector<uint8_t>(500, 1)).empty());
    SurveyStore again(dir, 1000);
    CHECK(!again.photoRoom(401) && again.append(a));

    // The last line of a survey is the right one; one taken back is no more
    SurveyStore versions(freshFolder("versions"));
    SurveyRecord v = sample();
    v.marker.clear();
    CHECK(versions.append(v) && versions.append(b));
    v.marker = "mg:7";
    CHECK(versions.append(v));
    all = versions.readAll();
    CHECK(all.size() == 2 && all[0] == v && all[1] == b);
    b.cancelled = true;
    CHECK(versions.append(b) && versions.readAll().size() == 1);
    std::printf("[PASS] Survey file\n");
    return 0;
}

int testSurveyRules() {
    PlayerTelemetry foot;
    foot.valid = true;
    CHECK(photoWanted(true, foot, false, false, 39.9));
    CHECK(!photoWanted(true, foot, false, false, 40.1));
    CHECK(!photoWanted(true, foot, false, false, -1.0));
    CHECK(!photoWanted(false, foot, false, false, 5.0));
    CHECK(!photoWanted(true, foot, true, false, 5.0));
    CHECK(!photoWanted(true, foot, false, true, 5.0));
    PlayerTelemetry t = foot;
    t.inVehicle = true;
    CHECK(!photoWanted(true, t, false, false, 5.0));
    t = foot;
    t.screenFadedOut = true;
    CHECK(!photoWanted(true, t, false, false, 5.0));
    t = foot;
    t.valid = false;
    CHECK(!photoWanted(true, t, false, false, 5.0));
    std::printf("[PASS] When to take pictures\n");
    return 0;
}

struct FakeWorld {
    int grabs = 0, opened = 0;
    bool works = true, exists = true;
    int shade = -1;  // -1: brighter at each picture
};
class FakeSource : public PictureSource {
public:
    explicit FakeSource(FakeWorld& w) : m_w(w) { ++w.opened; }
    bool grab(Picture& out) override {
        ++m_w.grabs;
        if (!m_w.works) return false;
        out.w = 16;
        out.h = 8;
        out.bgra.assign(16 * 8 * 4, static_cast<uint8_t>(m_w.shade >= 0 ? m_w.shade : 10 + m_w.grabs * 10 % 200));
        return true;
    }
private:
    FakeWorld& m_w;
};

int jpegGrey(const std::filesystem::path& path, UINT& w, UINT& h) {
    IWICImagingFactory* wic = nullptr;
    IWICBitmapDecoder* decoder = nullptr;
    IWICBitmapFrameDecode* frame = nullptr;
    BYTE px[3] = {};
    int grey = -1;
    if (SUCCEEDED(CoCreateInstance(CLSID_WICImagingFactory, nullptr, CLSCTX_INPROC_SERVER, IID_PPV_ARGS(&wic))) &&
        SUCCEEDED(wic->CreateDecoderFromFilename(path.c_str(), nullptr, GENERIC_READ, WICDecodeMetadataCacheOnLoad, &decoder)) &&
        SUCCEEDED(decoder->GetFrame(0, &frame))) {
        frame->GetSize(&w, &h);
        WICRect one{4, 4, 1, 1};
        if (SUCCEEDED(frame->CopyPixels(&one, 3, 3, px))) grey = px[0];
    }
    if (frame) frame->Release();
    if (decoder) decoder->Release();
    if (wic) wic->Release();
    return grey;
}

int testSurveyRecorder() {
    const auto dir = freshFolder("recorder");
    FakeWorld world;
    const auto open = [&world]() -> std::unique_ptr<PictureSource> {
        if (!world.exists) return nullptr;
        return std::make_unique<FakeSource>(world);
    };
    SurveyRecorder rec(SurveyStore(dir), open, false);
    SurveyRecord r = sample();
    r.photos.clear();

    rec.step(500);
    CHECK(world.grabs == 0 && world.opened == 0);  // nothing asked, nothing opened
    rec.watch(true);
    for (uint64_t t = 1000; t <= 10000; t += 250) rec.step(t);
    CHECK(world.grabs == 10);  // one a second
    // The pickup at 10.2 s, target 9.2 s: the four before and one now, the one of about a second before first
    rec.keep(1, 10200);
    rec.write(1, r);
    rec.step(10500);
    auto all = SurveyStore(dir).readAll();
    CHECK(all.size() == 1 && all[0].photos.size() == 5);
    UINT w = 0, h = 0;
    const int first = jpegGrey(dir / "photos" / all[0].photos[0], w, h);
    CHECK(w == 16 && h == 8 && std::abs(first - 100) <= 4);  // the ninth, of 9 s

    // Two within a second: each its own pictures
    rec.keep(2, 10700);
    rec.keep(3, 10900);
    r.id = "b"; rec.write(2, r);
    r.id = "c"; rec.write(3, r);
    rec.step(10900);
    all = SurveyStore(dir).readAll();
    CHECK(all.size() == 3 && !all[1].photos.empty() && !all[2].photos.empty() && all[1].photos[0] != all[2].photos[0]);

    // Long after: the old pictures are of another place
    rec.watch(false);
    const int before = world.grabs;
    for (uint64_t t = 11000; t <= 15000; t += 250) rec.step(t);
    CHECK(world.grabs == before);
    rec.keep(4, 30000);
    r.id = "d"; rec.write(4, r);
    rec.step(30000);
    all = SurveyStore(dir).readAll();
    CHECK(all.size() == 4 && all[3].photos.size() == 1);

    // After a teleport the pictures before it are dropped, none for two seconds
    rec.watch(true);
    for (uint64_t t = 40000; t <= 43000; t += 250) rec.step(t);
    rec.forget();
    const int atJump = world.grabs;
    for (uint64_t t = 43250; t <= 45000; t += 250) rec.step(t);
    CHECK(world.grabs == atJump);
    rec.keep(5, 45100);
    r.id = "e"; rec.write(5, r);
    rec.step(45100);
    all = SurveyStore(dir).readAll();
    CHECK(all.size() == 5 && all[4].photos.size() == 1);

    // The photo key: that instant only
    for (uint64_t t = 46000; t <= 50000; t += 250) rec.step(t);
    rec.keep(6, 50100, true);
    r.id = "f"; rec.write(6, r);
    rec.step(50100);
    all = SurveyStore(dir).readAll();
    CHECK(all.size() == 6 && all[5].photos.size() == 1);

    // The window gives nothing (minimised), or cannot be captured: written without a picture, tried again later
    world.works = false;
    rec.forget();
    rec.keep(7, 60000);
    r.id = "g"; rec.write(7, r);
    rec.step(60000);
    all = SurveyStore(dir).readAll();
    CHECK(all.size() == 7 && all[6].photos.empty());
    for (uint64_t t = 63000; t <= 66000; t += 250) rec.step(t);
    world.works = true;
    for (uint64_t t = 66250; t <= 75000; t += 250) rec.step(t);
    rec.keep(8, 75100);
    r.id = "h"; rec.write(8, r);
    rec.step(75100);
    CHECK(SurveyStore(dir).readAll().back().photos.size() == 5);

    // The file held: told once, kept, written later
    rec.takeResults();
    HANDLE held = CreateFileW((dir / "releves.jsonl").c_str(), GENERIC_READ, 0, nullptr, OPEN_EXISTING, 0, nullptr);
    r.id = "i"; rec.keep(9, 76000); rec.write(9, r);
    rec.step(76000);
    auto results = rec.takeResults();
    CHECK(results.size() == 1 && results[0].serial == 9 && !results[0].written);
    CloseHandle(held);
    rec.step(76500);
    rec.step(81100);
    CHECK(rec.takeResults().empty());
    CHECK(SurveyStore(dir).readAll().back().id == "i");

    // Written a second time, complete: the same pictures, not taken nor written again
    rec.keep(20, 90000);
    r.id = "w"; r.marker.clear(); rec.write(20, r);
    rec.step(90000);
    const auto once = SurveyStore(dir).readAll().back();
    const int grabsThen = world.grabs;
    r.marker = "mg:20"; rec.write(20, r);
    rec.step(90100);
    const auto twice = SurveyStore(dir).readAll().back();
    CHECK(!once.photos.empty() && twice.id == "w" && twice.marker == "mg:20" && twice.photos == once.photos && world.grabs == grabsThen);

    // The black screen of a card opening is left out; alone, it is all there is. A picture taken away by the player
    world.shade = 40;
    for (uint64_t t = 95000; t <= 99000; t += 250) rec.step(t);
    world.shade = 0;
    rec.keep(21, 99500);
    r.id = "n"; r.marker.clear(); rec.write(21, r);
    rec.step(99500);
    SurveyRecord lit = SurveyStore(dir).readAll().back();
    CHECK(lit.id == "n" && lit.photos.size() == 4);
    rec.keep(22, 99700, true);
    r.id = "o"; rec.write(22, r);
    rec.step(99700);
    CHECK(SurveyStore(dir).readAll().back().photos.size() == 1);
    const std::string gone = lit.photos[1];
    CHECK(std::filesystem::exists(dir / "photos" / gone));
    rec.removePhoto(lit, gone);
    rec.step(99900);
    all = SurveyStore(dir).readAll();
    lit = *std::find_if(all.begin(), all.end(), [](const SurveyRecord& x) { return x.id == "n"; });
    CHECK(lit.photos.size() == 3 && !std::filesystem::exists(dir / "photos" / gone));
    CHECK(!SurveyStore(dir).removePhoto("../releves.jsonl") && !SurveyStore(dir).removePhoto("..") && std::filesystem::exists(dir / "releves.jsonl"));

    // Stopped with one waiting, with its own thread
    const auto dir2 = freshFolder("recorder2");
    {
        SurveyRecorder own(SurveyStore(dir2), open);
        own.watch(true);
        Sleep(200);
        own.keep(1, GetTickCount64());
        r.id = "z";
        own.write(1, r);
        own.stop();
    }
    CHECK(SurveyStore(dir2).readAll().size() == 1);
    std::printf("[PASS] Survey pictures\n");
    return 0;
}

int testSurveyPending() {
    using Items = std::vector<std::pair<uint32_t, SurveyRecord>>;
    SurveyPending pending;
    Pickup p{1, 77, 0, {}, 1000};
    p.at.wx = 5.0;
    p.at.wz = 9.0;
    pending.seen(p, "one");
    pending.resolved(1, 0xAB);
    pending.matched(0xAB, "mg:1", MarkerLink::Exact, 1300);
    CHECK(pending.ready(3999).empty());  // held three seconds: a save loading would take it back
    Items ready = pending.ready(4000);
    CHECK(ready.size() == 1 && ready[0].first == 1 && ready[0].second.x == 5.0 && ready[0].second.z == 9.0);
    CHECK(ready[0].second.id == "one" && ready[0].second.marker == "mg:1" && ready[0].second.link == MarkerLink::Exact &&
          ready[0].second.hash == 0xAB && ready[0].second.category == 77);
    CHECK(pending.ready(90000).empty());

    // Still without its marker: written all the same (the game may be quit), and again once it is complete
    pending.seen({2, 77, 0, {}, 100000}, "two");
    ready = pending.ready(103000);
    CHECK(ready.size() == 1 && ready[0].second.marker.empty());
    CHECK(pending.ready(104000).empty());
    pending.matched(77, "mg:2", MarkerLink::Near, 113000);  // a find only counted: confirmed 13 s later
    ready = pending.ready(113000);
    CHECK(ready.size() == 1 && ready[0].second.id == "two" && ready[0].second.marker == "mg:2" && ready[0].second.hash == 0);

    // A late match of a category is never kept for the next object of that category
    pending.matched(77, "mg:late", MarkerLink::Near, 120000);
    pending.seen({3, 77, 0, {}, 121000}, "three");
    pending.resolved(3, 0xCD);
    ready = pending.ready(124000);
    CHECK(ready.size() == 1 && ready[0].second.marker.empty() && ready[0].second.hash == 0xCD);
    pending.matched(0xCD, "mg:3", MarkerLink::Near, 125000);
    ready = pending.ready(125000);
    CHECK(ready.size() == 1 && ready[0].second.marker == "mg:3");

    // The marker known before the id
    pending.seen({4, 77, 0, {}, 130000}, "four");
    pending.matched(0xEE, "mg:4", MarkerLink::Near, 130100);
    pending.resolved(4, 0xEE);
    ready = pending.ready(133000);
    CHECK(ready.size() == 1 && ready[0].second.marker == "mg:4");

    // Never matched: nothing new to write at the end; an id come late is
    pending.seen({5, 77, 0, {}, 200000}, "five");
    pending.seen({6, 78, 0, {}, 200000}, "six");
    CHECK(pending.ready(203000).size() == 2);
    pending.resolved(6, 0xFF);
    ready = pending.ready(225000);
    CHECK(ready.size() == 1 && ready[0].second.id == "six" && ready[0].second.hash == 0xFF);
    CHECK(pending.ready(900000).empty());

    // A set's item: known, no marker of its own
    pending.seen({7, 78, 0, {}, 1000000}, "seven");
    pending.resolved(7, 0xEF);
    pending.matched(0xEF, "", MarkerLink::None, 1000000);
    CHECK(pending.ready(1003000).size() == 1 && pending.ready(1100000).empty());

    // Unloaded just after
    pending.seen({8, 78, 0, {}, 2000000}, "eight");
    CHECK(pending.ready(2000100, true).size() == 1);

    // A save loading: only what was just seen goes, unwritten. Another save seen after the fact: all of them, and
    // what was written of them is taken back
    pending.seen({9, 78, 0, {}, 3000000}, "nine");
    CHECK(pending.ready(3003000).size() == 1);
    pending.seen({10, 78, 0, {}, 3004000}, "ten");
    CHECK(pending.cancel(false, 3005000).empty());
    pending.matched(78, "mg:9", MarkerLink::Near, 3006000);
    ready = pending.ready(3010000);
    CHECK(ready.size() == 1 && ready[0].second.id == "nine");
    pending.seen({11, 78, 0, {}, 4000000}, "eleven");
    CHECK(pending.ready(4003000).size() == 1);
    pending.seen({12, 78, 0, {}, 4004000}, "twelve");
    ready = pending.cancel(true, 4005000);
    CHECK(ready.size() == 1 && ready[0].second.id == "eleven" && ready[0].second.cancelled);
    CHECK(pending.ready(9000000, true).empty());
    std::printf("[PASS] Pickups waiting for their marker\n");
    return 0;
}

int testSurveySettings() {
    const auto ini = freshFolder("ini") / "a.ini";
    Config fresh;
    CHECK(!fresh.surveys && fresh.photoKey == 0 && fresh.keyNameOf(KeyAction::Photo) == "none");
    fresh.surveys = true;
    fresh.setKey(KeyAction::Photo, 'K');
    CHECK(fresh.save(ini));
    Config back;
    CHECK(back.load(ini) && back.surveys && back.photoKey == 'K');
    back.resetKeys();
    CHECK(back.photoKey == 0 && back.surveys);
    { std::ofstream f(ini, std::ios::trunc); f << "menu_key=N\n"; }
    Config old;
    CHECK(old.load(ini) && !old.surveys && old.photoKey == 0);
    // The key that hides what is found (#50): none at first, kept once chosen
    CHECK(old.hideFoundKey == 0 && old.keyNameOf(KeyAction::HideFound) == "none");
    old.setKey(KeyAction::HideFound, 'J');
    CHECK(old.save(ini) && back.load(ini) && back.hideFoundKey == 'J');
    std::printf("[PASS] Survey settings\n");
    return 0;
}
int testMarkerEdits() {
    const auto path = freshFolder("edits é") / "fiches.json";
    MarkerEdits a;
    CHECK(a.load(path) == FileRead::Absent && a.all().empty());
    MarkerEdit place;
    place.hasPlace = true;
    place.x = -2778.15; place.y = -6438.93; place.z = 5.27;
    place.survey = "20261225-214931-4";
    a.edit("mg:1") = place;
    MarkerEdit note;
    note.note = "Derri\xC3\xA8re le \"bar\"\nà gauche \\ \xF0\x9F\x8C\xB4";
    note.noteLanguage = "fr";
    note.noteDate = "20261225";
    note.mainPhoto = "x-0.jpg";
    a.edit("mg:2") = note;
    a.edit("mg:gone-from-the-data").original = true;
    a.edit("mg:3").note = "";  // nothing: not kept
    CHECK(a.save() && a.all().size() == 3);
    MarkerEdits b;
    CHECK(b.load(path) == FileRead::Read && b.all().size() == 3);
    CHECK(*b.find("mg:1") == place && *b.find("mg:2") == note && b.find("mg:gone-from-the-data")->original);

    // Held: said, not written over, then written with what was there
    b.edit("mg:4").note = "four";
    HANDLE held = CreateFileW(path.c_str(), GENERIC_READ, 0, nullptr, OPEN_EXISTING, 0, nullptr);
    CHECK(held != INVALID_HANDLE_VALUE && !b.save());
    MarkerEdits late;
    CHECK(late.load(path, 0) == FileRead::Locked);
    late.edit("mg:5").note = "five";
    MarkerEdit& moved2 = late.edit("mg:2");  // a place only: its note is in the file, not known yet
    moved2.hasPlace = true;
    moved2.x = 1.0;
    CHECK(late.locked() && !late.save() && !late.retry());
    CloseHandle(held);
    CHECK(late.retry() && !late.locked() && late.find("mg:1") && !late.retry());
    MarkerEdits c;
    CHECK(c.load(path) == FileRead::Read && c.all().size() == 4 && c.find("mg:2")->note == note.note && c.find("mg:2")->hasPlace && c.find("mg:2")->mainPhoto == "x-0.jpg" && *c.find("mg:1") == place);
    b.retry();
    CHECK(c.load(path) == FileRead::Read && c.find("mg:4") && c.find("mg:1"));

    // Damaged: the copy of before, the damaged one kept
    { std::ofstream f(path, std::ios::binary | std::ios::trunc); f << "{\"mg:1\":{\"position\":{\"x\":1"; }
    MarkerEdits d;
    CHECK(d.load(path) == FileRead::Read && d.find("mg:1") && *d.find("mg:1") == place);
    CHECK(std::filesystem::exists(withSuffix(path, L".damaged")));
    d.edit("mg:6").note = "six";
    CHECK(d.save());
    MarkerEdits kept;  // the copy is a good one again
    CHECK(kept.load(withSuffix(path, L".bak")) == FileRead::Read && *kept.find("mg:1") == place);
    std::printf("[PASS] Cards file\n");
    return 0;
}

int testTextBox() {
    TextBox t;
    t.set(L"ab\r\ncd\te\x07");
    CHECK(t.text() == L"ab\ncd e" && t.caret() == t.text().size());
    t.caretAt(1);
    t.insert(L"X");
    CHECK(t.text() == L"aXb\ncd e" && t.caret() == 2);
    t.end();
    CHECK(t.caret() == 3);
    t.down();
    CHECK(t.caret() == 7);
    t.home();
    CHECK(t.caret() == 4);
    t.up();
    CHECK(t.caret() == 0);
    t.up();
    t.left();
    CHECK(t.caret() == 0);
    const std::wstring palm = L"\xD83C\xDF34";
    t.set(L"a" + palm + L"b");
    t.left();
    t.left();
    CHECK(t.caret() == 1);
    t.del();
    CHECK(t.text() == L"ab");
    t.insert(palm.substr(0, 1));  // typed: two messages
    t.insert(palm.substr(1));
    CHECK(t.text() == L"a" + palm + L"b");
    t.caretAt(2);
    CHECK(t.caret() == 1);
    t.caretAt(3);
    t.backspace();
    CHECK(t.text() == L"ab" && t.caret() == 1);
    t.set(std::wstring(TextBox::kMax - 1, L'x') + palm);
    CHECK(t.text().size() == TextBox::kMax - 1);  // half of it would fit
    t.insert(palm.substr(0, 1));
    CHECK(t.text().size() == TextBox::kMax - 1);
    t.insert(L"yz");
    CHECK(t.text().size() == TextBox::kMax && t.text().back() == L'y');
    t.insert(L"more");
    CHECK(t.text().size() == TextBox::kMax);
    std::printf("[PASS] Text box\n");
    return 0;
}

int testCorrections() {
    Marker card;
    card.source = MapSource::MapGenie;
    card.catId = 29173;
    card.progressKey = "mg:1097923";
    SurveyRecord r = sample();
    r.marker = card.progressKey;
    r.link = MarkerLink::Exact;
    r.speedMs = 0.0f;
    r.x = r.y = 0.0;
    const auto at = [&](double metres) { card.ox = metres; return correctionFor(r, card); };
    // Seen in game on 25 December
    CHECK(at(7.5) == Correction::Automatic && at(6.6) == Correction::Automatic);
    CHECK(at(1.6) == Correction::None && at(2.8) == Correction::None);
    CHECK(at(60.0) == Correction::Automatic && at(61.0) == Correction::ToConfirm);
    Marker hoop = card;
    hoop.catId = 29011;
    hoop.ox = 12.2;
    CHECK(correctionFor(r, hoop) == Correction::ToConfirm);
    for (int catId : {29093, 29182}) { hoop.catId = catId; CHECK(correctionFor(r, hoop) == Correction::ToConfirm); }
    const SurveyRecord good = r;
    r.link = MarkerLink::Near; CHECK(at(8.0) == Correction::ToConfirm); r = good;
    r.byKey = true; CHECK(at(8.0) == Correction::ToConfirm); r = good;
    r.onFoot = false; CHECK(at(8.0) == Correction::ToConfirm); r = good;
    r.speedMs = 2.1f; CHECK(at(8.0) == Correction::ToConfirm); r = good;
    r.link = MarkerLink::None; CHECK(at(8.0) == Correction::None); r = good;
    r.cancelled = true; CHECK(at(8.0) == Correction::None); r = good;

    // The marker's surveys: a sure one before a later one to confirm; written again, taken back
    card.ox = 8.0;
    SurveyIndex index;
    r.id = "1"; r.photos = {"1-0.jpg", "1-1.jpg", "../../evil.jpg", "C:\\x.jpg"};
    SurveyRecord first = r;
    first.marker.clear();
    index.load({first, r});
    CHECK(index.markers().size() == 1);
    SurveyRecord key = good;
    key.id = "2"; key.byKey = true; key.link = MarkerLink::Near; key.photos = {"2-0.jpg"};
    index.add(key);
    CHECK(index.best(card) && index.best(card)->id == "1");
    using Names = std::vector<std::string>;
    CHECK((index.photos(card.progressKey, "") == Names{"2-0.jpg", "1-0.jpg", "1-1.jpg"}));
    CHECK((index.photos(card.progressKey, "1-1.jpg") == Names{"1-1.jpg", "2-0.jpg", "1-0.jpg"}));
    CHECK((index.photos(card.progressKey, "unknown.jpg") == Names{"2-0.jpg", "1-0.jpg", "1-1.jpg"}));
    CHECK(index.withPhoto(card.progressKey, "1-1.jpg")->id == "1" && !index.withPhoto(card.progressKey, "z.jpg"));
    // The photo key pressed a few steps away, after the pickup (13 m in game): another view, never the main one,
    // unless the player chose it
    key.id = "3"; key.x += 13.0; key.photos = {"3-0.jpg"};
    index.add(key);
    CHECK((index.photos(card.progressKey, "") == Names{"2-0.jpg", "1-0.jpg", "1-1.jpg", "3-0.jpg"}));
    CHECK((index.photos(card.progressKey, "3-0.jpg") == Names{"3-0.jpg", "2-0.jpg", "1-0.jpg", "1-1.jpg"}));
    key.cancelled = true;
    index.add(key);
    r.cancelled = true;
    index.add(r);
    CHECK(index.best(card)->id == "2");
    std::printf("[PASS] From surveys to corrections\n");
    return 0;
}

int testPhotoView() {
    const auto dir = freshFolder("photos");
    Picture big;
    big.w = 1280; big.h = 720;
    big.bgra.assign(static_cast<size_t>(big.w) * big.h * 4, 120);
    CHECK(std::abs(brightness(big) - 120.0) < 1.0);
    const auto write = [&](const char* name, const std::vector<uint8_t>& data) {
        std::ofstream(dir / name, std::ios::binary).write(reinterpret_cast<const char*>(data.data()), static_cast<std::streamsize>(data.size()));
    };
    write("big.jpg", encodeJpeg(big));
    Picture small4 = big;
    small4.w = 64; small4.h = 36;
    small4.bgra.assign(64 * 36 * 4, 200);
    write("tiny.jpg", encodeJpeg(small4));
    write("empty.jpg", {});
    write("cut.jpg", {0xFF, 0xD8, 0xFF, 0xE0, 0, 16});
    const auto settle = [](PhotoView& v) { for (int i = 0; i < 300 && v.waiting(); ++i) Sleep(10); };
    PhotoView view;
    CHECK(!view.waiting() && !view.current());
    view.want(dir / "big.jpg");
    view.want(dir / "tiny.jpg");  // at once: only this one comes
    settle(view);
    CHECK(view.current() && view.current()->w == 64 && !view.failed());
    view.want(dir / "big.jpg");
    CHECK(!view.current() || view.current()->w != 64);
    settle(view);
    CHECK(view.current() && view.current()->w == PhotoView::kMaxWidth && view.current()->h == 438);
    for (const char* bad : {"empty.jpg", "cut.jpg", "absent.jpg"}) {
        view.want(dir / bad);
        settle(view);
        CHECK(view.failed() && !view.current());
    }
    view.want({});
    CHECK(!view.waiting() && !view.failed());
    { PhotoView gone; gone.want(dir / "big.jpg"); }  // while it reads
    std::printf("[PASS] Pictures of the cards\n");
    return 0;
}

int testKnownHeight() {
    float z = 0.0f;
    CHECK(teleportKnownZ(true, 100.7f, 101.7f, z) && std::fabs(z - 101.9f) < 0.01f);  // the roof, not the street
    CHECK(!teleportKnownZ(true, 4.0f, 101.7f, z));   // the street
    CHECK(!teleportKnownZ(true, 103.0f, 101.7f, z)); // a floor above
    CHECK(!teleportKnownZ(false, 0.0f, 101.7f, z));  // nothing loaded, or water
    // A marker's own height: in a room, on a shelf; under water the surface
    CHECK(teleportMarkerZUsable({true, 21.7f, false, 0.0f}, 2.0f) && teleportMarkerZUsable({true, 4.0f, true, 0.3f}, -0.1f));
    CHECK(!teleportMarkerZUsable({true, -60.0f, true, 0.3f}, -36.0f));
    CHECK(teleportKnownZ(true, 2.0f, 2.04f, z) && std::fabs(z - 3.2f) < 0.01f);  // the crate of Decor District, its roof at 21.7
    // No exact height: the map's, here the Ridgway's bunker, its ground at 4.2 and its roof at 12.0
    float look = 0.0f;
    CHECK(!teleportMapZ(0.0f, look) && teleportMapZ(4.2f, look) && std::fabs(look - 5.7f) < 0.01f);
    CHECK(teleportKnownZ(true, 4.2f, look, z) && std::fabs(z - 5.4f) < 0.01f);
    CHECK(teleportKnownZ(true, 5.5f, look, z) && teleportKnownZ(true, 2.9f, look, z) && !teleportKnownZ(true, 12.0f, look, z));
    CHECK(teleportHoldZ(150.0f, 2.0f, 0) == 150.0f && teleportHoldZ(150.0f, 2.0f, kTeleportCloserMs) == 3.0f);
    // The card "Amber" at 13.1: no floor by it, the street at 4.8 and the roof at 33.5
    CHECK(teleportBelowMarkerZ(true, 4.8f, {true, 33.5f, false, 0.0f}, 13.1f, z) && std::fabs(z - 6.0f) < 0.01f);
    CHECK(!teleportBelowMarkerZ(true, 4.8f, {true, 15.0f, false, 0.0f}, 13.1f, z));   // the roof is nearer
    CHECK(!teleportBelowMarkerZ(true, 4.8f, {true, 4.8f, false, 0.0f}, 13.1f, z));    // no roof: the usual way
    CHECK(!teleportBelowMarkerZ(true, -9.0f, {true, 33.5f, true, 0.3f}, 13.1f, z));   // the bottom of the water, under a bridge
    CHECK(!teleportBelowMarkerZ(false, 0.0f, {true, 33.5f, false, 0.0f}, 13.1f, z));
    std::printf("[PASS] Teleport to a known height\n");
    return 0;
}

// Moved markers are found where they are shown, whatever looks for them
int testMovedMarkers(const std::filesystem::path& assets) {
    MapDataStore data;
    CHECK(data.loadAll(assets));
    data.progressPath = freshFolder("moved") / "progress.json";
    const std::string key = "mg:1097923";
    const MarkerRef ref = data.refOf(key);
    CHECK(ref.valid() && !data.refOf("mg:0").valid());
    const Marker before = *data.getMarker(ref);
    const auto seenAt = [&](double x, double y) {
        std::vector<int> hits;
        data.mapgenie.queryWorldRect(x - 2.0, y - 2.0, x + 2.0, y + 2.0, hits);
        return std::find(hits.begin(), hits.end(), ref.index) != hits.end();
    };
    CHECK(seenAt(before.wx, before.wy));
    {   // Nonsense in the file: the data's place
        MarkerEdits edits;
        MarkerEdit& e = edits.edit(key);
        e.hasPlace = true;
        e.x = 1e12;
        data.applyEdits(edits);
        CHECK(!data.getMarker(ref)->moved && data.getMarker(ref)->wx == before.wx);
    }
    for (const double away : {900.0, 1900.0}) {  // other cells
        MarkerEdits edits;
        MarkerEdit& e = edits.edit(key);
        e.hasPlace = true;
        e.x = before.wx + away; e.y = before.wy; e.z = 5.0;
        e.note = "Sous la chaise";
        edits.edit("mg:0").original = true;  // not in the data: left alone
        data.applyEdits(edits);
        const Marker* m = data.getMarker(ref);
        CHECK(m->moved && m->oz == 5.0f && m->ox == before.wx && m->district == before.district);
        CHECK(seenAt(e.x, e.y) && !seenAt(before.wx, before.wy));
        CHECK(data.nearestMarker(MapSource::MapGenie, e.x, e.y, 5.0) == ref);
        CHECK(data.nearestUncollectedKey({key}, e.x, e.y, 5.0) == key && data.nearestUncollectedKey({key}, before.wx, before.wy, 5.0).empty());
        double wx = 0.0, wy = 0.0;
        data.shownPos(*m, wx, wy);
        CHECK(wx == e.x && wy == e.y && m->displayDescription() == L"Sous la chaise");
        std::vector<MarkerRef> hits;
        data.search(MapSource::MapGenie, "sous la CHAISE", 0.0, 0.0, false, hits, 20, L"fr");
        CHECK(std::find(hits.begin(), hits.end(), ref) != hits.end());
        e.original = true;
        CHECK(data.applyEdit(key, &e));
        CHECK(!data.getMarker(ref)->moved && data.getMarker(ref)->wx == before.wx && seenAt(before.wx, before.wy));
    }
    CHECK(data.applyEdit(key, nullptr) && data.getMarker(ref)->displayDescription() == before.displayDescription());
    std::printf("[PASS] Moved markers\n");
    return 0;
}

// The whole way but the game and its window: pickup, marker, file
int testSurveyDesk(const std::filesystem::path& assets) {
    OverlayAppState st;
    st.baseDir = freshFolder("desk");
    CHECK(st.data.loadAll(assets));
    st.data.progressPath = st.baseDir / "progress.json";  // never the one of the assets
    GameItemMap items;
    CHECK(items.load(assets / "data" / "game_items.txt"));
    st.cfg.source = MapSource::MapGenie;
    SharedBridge bridge;
    SurveyDesk desk;
    desk.init(st, items);
    PlayerTelemetry tel;
    tel.valid = true;

    // Off: nothing read, nothing written, not even a folder
    st.photoAsked = true;
    desk.tick(st, bridge, tel, items, nullptr);
    CHECK(!bridge.surveysOn && !st.photoAsked && !std::filesystem::exists(st.baseDir / "releves"));

    const GameItem* card = nullptr;
    for (const auto& item : items.items()) {
        if (item.kind == 'c') { card = &item; break; }
    }
    CHECK(card);
    const Marker* marker = nullptr;
    for (const auto& m : st.data.mapgenie.markers) {
        if (m.progressKey == card->progressKey) marker = &m;
    }
    CHECK(marker);
    tel.wx = marker->wx + 1.0;
    tel.wy = marker->wy;
    tel.wz = 12.5;

    st.cfg.surveys = true;
    st.cfg.gameSync = false;
    desk.tick(st, bridge, tel, items, nullptr);
    CHECK(!bridge.surveysOn);  // the pickups come with the game sync; the key works without
    st.cfg.gameSync = true;
    desk.tick(st, bridge, tel, items, nullptr);
    CHECK(bridge.surveysOn);

    // Of another save: dropped, the one waiting and the one just come
    bridge.pushPickup({9, 6, 0, tel, GetTickCount64()});
    desk.tick(st, bridge, tel, items, nullptr);
    bridge.pushPickup({2, 6, 0, tel, GetTickCount64()});
    bridge.cancelPickups(true);
    desk.tick(st, bridge, tel, items, nullptr);
    bridge.pushPickup({1, 5, 0, tel, GetTickCount64()});
    bridge.resolvePickup(1, card->hash);
    desk.tick(st, bridge, tel, items, nullptr);
    st.photoAsked = true;
    desk.tick(st, bridge, tel, items, nullptr);
    // One matched by position by the game sync, one waiting as the mod is unloaded
    bridge.pushPickup({3, 6, 0, tel, GetTickCount64()});
    bridge.resolvePickup(3, 0x1234);
    desk.tick(st, bridge, tel, items, nullptr);
    desk.matched(0x1234, "mg:1", false);
    desk.tick(st, bridge, tel, items, nullptr);
    bridge.pushPickup({4, 6, 0, tel, GetTickCount64()});
    desk.tick(st, bridge, tel, items, nullptr);
    desk.stop(st);
    const auto all = SurveyStore(st.baseDir / "releves").readAll();
    CHECK(all.size() == 4);  // the key's at once, the others once the mod stops
    CHECK(all[1].hash == card->hash && all[1].marker == card->progressKey && all[1].link == MarkerLink::Exact && all[1].z == 12.5 && !all[1].byKey);
    CHECK(all[0].byKey && all[0].link == MarkerLink::Near && !all[0].marker.empty());
    CHECK(all[2].hash == 0x1234 && all[2].marker == "mg:1" && all[2].link == MarkerLink::Near);
    CHECK(all[3].hash == 0 && all[3].marker.empty());

    // The card taken a metre from its marker: nothing to correct. From eight: moved, kept, and never again once undone
    CHECK(!st.data.getMarker(st.data.refOf(card->progressKey))->moved);
    const GameItem* trading = nullptr;
    for (const auto& item : items.items()) {
        const Marker* m = st.data.getMarker(st.data.refOf(item.progressKey));
        if (item.kind == 'c' && m && preciseCategory(*m) && item.progressKey != card->progressKey) { trading = &item; break; }
    }
    CHECK(trading);
    const Marker there = *st.data.getMarker(st.data.refOf(trading->progressKey));
    SurveyRecord far8 = sample();
    far8.id = "20261225-230000-9"; far8.marker = trading->progressKey; far8.link = MarkerLink::Exact; far8.speedMs = 0.0f;
    far8.x = there.wx + 8.0; far8.y = there.wy; far8.z = 7.0;
    CHECK(SurveyStore(st.baseDir / "releves").append(far8));
    const auto again = [&](OverlayAppState& s2) {
        s2.baseDir = st.baseDir;
        CHECK(s2.data.loadAll(assets));
        SurveyDesk d;
        d.init(s2, items);
        return 0;
    };
    {
        auto s2 = std::make_unique<OverlayAppState>();
        CHECK(again(*s2) == 0);
        const Marker* m = s2->data.getMarker(s2->data.refOf(trading->progressKey));
        CHECK(m->moved && m->wx == far8.x && m->oz == 7.0f);
        MarkerEdit& e = s2->edits.edit(trading->progressKey);
        e.hasPlace = false;
        e.original = true;
        CHECK(s2->edits.save());
        s2 = std::make_unique<OverlayAppState>();
        CHECK(again(*s2) == 0 && !s2->data.getMarker(s2->data.refOf(trading->progressKey))->moved);
    }

    // The file of what the player decided held as the mod starts: nothing decided for them, shown once it is read
    {
        const auto fiches = st.baseDir / "releves" / "fiches.json";
        HANDLE held = CreateFileW(fiches.c_str(), GENERIC_READ, 0, nullptr, OPEN_EXISTING, 0, nullptr);
        CHECK(held != INVALID_HANDLE_VALUE);
        auto s3 = std::make_unique<OverlayAppState>();
        s3->baseDir = st.baseDir;
        CHECK(s3->data.loadAll(assets));
        SurveyDesk d;
        d.init(*s3, items);
        CHECK(s3->edits.locked() && !s3->data.getMarker(s3->data.refOf(trading->progressKey))->moved);
        CloseHandle(held);
        d.tick(*s3, bridge, tel, items, nullptr);
        CHECK(!s3->edits.locked() && s3->edits.find(trading->progressKey)->original);
        CHECK(!s3->data.getMarker(s3->data.refOf(trading->progressKey))->moved);
        d.stop(*s3);
    }

    // The photo key's marker: found or not, within reach, of the source shown
    const MarkerRef near1 = st.data.nearestMarker(MapSource::MapGenie, marker->wx, marker->wy, 30.0);
    CHECK(near1.valid() && near1.source == MapSource::MapGenie);
    st.data.toggleCollected(near1);
    CHECK(st.data.nearestMarker(MapSource::MapGenie, marker->wx, marker->wy, 30.0) == near1);
    CHECK(!st.data.nearestMarker(MapSource::MapGenie, 90000.0, 90000.0, 30.0).valid());
    std::printf("[PASS] Surveys from the pickup to the file\n");
    return 0;
}
// What a Gamersky player did becomes MapGenie's (gamersky_fold.h)
int testGamerskyFold(const std::filesystem::path& assets) {
    const auto base = freshFolder("fold");
    std::filesystem::copy(assets / "data", base / "data", std::filesystem::copy_options::recursive);
    const auto ini = base / "LeonidaNativeMap.ini";
    const auto write = [](const std::filesystem::path& p, const std::string& text) { return writeWholeFile(p, text); };
    const auto read = [](const std::filesystem::path& p) {
        std::string text;
        readWholeFile(p, text);
        return text;
    };
    const auto category = [](const Dataset& ds, const std::string& name) {
        for (size_t i = 0; i < ds.categories.size(); ++i) if (ds.categories[i].name == name) return static_cast<int>(i);
        return -1;
    };
    const auto start = [&](const char* language, MapSource source, const std::string& stamp) {
        auto st = std::make_unique<OverlayAppState>();
        st->baseDir = base;
        st->iniPath = ini;
        st->cfg.uiLanguage = language;
        st->cfg.source = source;
        st->data.loadAll(base);
        st->data.applyMarkerLanguage(base / "data", language);
        foldGamersky(st->data, st->cfg, st->iniPath, stamp);
        return st;
    };

    MapDataStore plain;
    CHECK(plain.loadAll(base) && plain.gamerskyLinks.size() > 4500);
    // Two pairs: the same object under two numbers, and one that only Gamersky had (the same number)
    std::string gs, mg, only;
    for (const auto& [a, b] : plain.gamerskyLinks) {
        const auto &from = plain.gamersky.markers[a], &to = plain.mapgenie.markers[b];
        if (from.id != to.id && gs.empty()) gs = from.progressKey, mg = to.progressKey;
        if (from.id == to.id && only.empty()) only = std::to_string(from.id);
    }
    CHECK(!gs.empty() && !only.empty());
    // One left out of MapGenie: its key has nowhere to go
    std::unordered_set<std::string> linked;
    for (const auto& [a, b] : plain.gamerskyLinks) linked.insert(plain.gamersky.markers[a].progressKey);
    std::string alone;
    for (const auto& m : plain.gamersky.markers) if (!linked.count(m.progressKey)) alone = m.progressKey;
    CHECK(!alone.empty());

    // Progress: every tick is found again, what has no equivalent is kept, the file of before too
    const std::string before = "{\"collected\":[\"" + gs + "\",\"gs:" + only + "\",\"" + alone + "\",\"mg:1\",\"gs:99999999\"]}";
    CHECK(write(base / "progress.json", before));
    {
        const auto st = start("fr", MapSource::MapGenie, "a");
        const std::unordered_set<std::string> want = {mg, "mg:" + only, alone, "mg:1", "gs:99999999"};
        CHECK(st->data.progress.collected == want);
        CHECK(st->data.getMarker(st->data.refOf(mg))->collectedCached && !st->data.getMarker(st->data.refOf(gs))->collectedCached);
        ProgressStore disk;
        CHECK(disk.load(base / "progress.json") == ProgressLoad::Read && disk.collected == want);
        CHECK(read(base / "backups" / "before-1.47-a" / "progress.json") == before);
        // An old copy taken back is converted too
        ProgressCopy old;
        old.stamp = "20261201";
        old.readable = true;
        old.collected = {gs, "mg:2"};
        CHECK(st->data.restoreProgress(old, "20261227-120000"));
        CHECK((st->data.progress.collected == std::unordered_set<std::string>{mg, "mg:2"}));
    }
    // Unticked since: not ticked again at the next start, and nothing more is copied
    CHECK(write(base / "progress.json", "{\"collected\":[\"mg:2\"]}"));
    CHECK(start("fr", MapSource::MapGenie, "b")->data.progress.collected.size() == 1);
    CHECK(!std::filesystem::exists(base / "backups" / "before-1.47-b"));
    // In Chinese Gamersky stays as it is
    CHECK(write(base / "progress.json", before));
    {
        const auto st = start("zh", MapSource::Gamersky, "c");
        CHECK(st->data.progress.collected.count(gs) == 1 && st->data.progress.collected.count(mg) == 0);
        CHECK(st->cfg.source == MapSource::Gamersky && read(base / "progress.json") == before);
    }
    // No copy possible (a file where the folder should be): nothing is converted
    std::filesystem::remove_all(base / "backups");
    CHECK(write(base / "backups", "x"));
    CHECK(start("fr", MapSource::Gamersky, "d")->cfg.source == MapSource::Gamersky && read(base / "progress.json") == before);
    std::filesystem::remove(base / "backups");
    // All of them at once
    {
        std::string all = "{\"collected\":[";
        std::unordered_set<std::string> targets;
        for (const auto& [a, b] : plain.gamerskyLinks) {
            all += (all.back() == '[' ? "\"" : ",\"") + plain.gamersky.markers[a].progressKey + "\"";
            targets.insert(plain.mapgenie.markers[b].progressKey);
        }
        CHECK(write(base / "progress.json", all + "]}"));
        CHECK(start("de", MapSource::MapGenie, "e")->data.progress.collected == targets);
    }
    std::filesystem::remove(base / "progress.json");
    std::filesystem::remove(base / "progress.json.bak");  // else it is taken back

    // Categories: each of Gamersky's with markers at MapGenie has at least one there, never the unverified ones
    const auto map = foldedCategories(plain);
    for (size_t i = 0; i < map.size(); ++i) {
        bool has = false;
        for (const auto& [a, b] : plain.gamerskyLinks) has = has || plain.gamersky.markers[a].catIndex == static_cast<int>(i);
        CHECK(has == !map[i].empty());
        for (const int c : map[i]) CHECK(plain.mapgenie.categories[c].name != kUnverifiedCategory);
    }
    CHECK(category(plain.mapgenie, kUnverifiedCategory) >= 0);
    const int vehicles = plain.gamersky.markers[plain.refOf("gs:919732").index].catIndex;  // Standout Vehicles
    size_t kinds = 0;
    for (const auto& c : plain.mapgenie.categories) kinds += plain.mapgenie.groups[c.groupIndex].name == "Standout Vehicles";
    CHECK(kinds > 20 && map[vehicles].size() == kinds);

    // Filters and presets
    const int bank = category(plain.mapgenie, "Bank"), man = category(plain.mapgenie, "Leonida Man");
    CHECK(bank >= 0 && man >= 0);
    int banks = -1;
    for (const auto& [a, b] : plain.gamerskyLinks) if (plain.mapgenie.markers[b].catIndex == bank) banks = plain.gamersky.markers[a].catIndex;
    const auto filters = [&](std::initializer_list<int> atGamersky, std::initializer_list<int> atMapGenie) {
        MapDataStore d;
        d.loadAll(base);
        d.gamersky.setAllCategories(false);
        d.mapgenie.setAllCategories(false);
        for (const int i : atGamersky) d.gamersky.categories[i].enabled = true;
        for (const int i : atMapGenie) d.mapgenie.categories[i].enabled = true;
        d.presets.clear();
        d.storePreset(L"mine");
        for (auto& c : d.gamersky.categories) c.enabled = false;
        d.storePreset(L"theirs");
        for (const int i : atGamersky) d.gamersky.categories[i].enabled = true;
        return d.saveFilters(base / "filters.txt") && d.savePresets(base / "presets.txt");
    };
    const auto shown = [&](const OverlayAppState& st, int i) { return static_cast<bool>(st.data.mapgenie.categories[i].enabled); };
    CHECK(filters({vehicles}, {bank}));
    {   // MapGenie alone: Gamersky's filters were never seen
        const auto st = start("fr", MapSource::MapGenie, "f");
        CHECK(shown(*st, bank) && !shown(*st, man) && !std::filesystem::exists(base / "backups" / "before-1.47-f"));
    }
    {   // Merged: both
        const auto st = start("fr", MapSource::Both, "g");
        CHECK(st->cfg.source == MapSource::MapGenie && shown(*st, bank) && shown(*st, man));
        CHECK(st->data.presets[0].mapgenie[bank] && st->data.presets[0].mapgenie[man]);
        CHECK(st->data.presets[1].mapgenie[bank] && !st->data.presets[1].mapgenie[man]);
        for (const char* name : {"filters.txt", "presets.txt"}) CHECK(std::filesystem::exists(base / "backups" / "before-1.47-g" / name));
        Config again;
        CHECK(again.load(ini) && again.source == MapSource::MapGenie);
        const auto next = start("fr", MapSource::MapGenie, "h");  // read back from the files
        CHECK(shown(*next, bank) && shown(*next, man) && next->data.presets[0].mapgenie[man]);
    }
    CHECK(filters({vehicles, banks}, {category(plain.mapgenie, "Safe")}));
    {   // Gamersky alone: what it showed, not what MapGenie would have
        const auto st = start("fr", MapSource::Gamersky, "i");
        CHECK(shown(*st, bank) && shown(*st, man) && !shown(*st, category(plain.mapgenie, "Safe")));
        CHECK(!shown(*st, category(plain.mapgenie, kUnverifiedCategory)));
        CHECK(st->data.presets[1].mapgenie[category(plain.mapgenie, "Safe")]);  // made for MapGenie: as it was
    }
    CHECK(filters({vehicles}, {bank}));
    {   // Held by another program: left for the next start
        HANDLE held = CreateFileW((base / "filters.txt").c_str(), GENERIC_READ, 0, nullptr, OPEN_EXISTING, 0, nullptr);
        CHECK(held != INVALID_HANDLE_VALUE);
        const auto st = start("fr", MapSource::Both, "j");
        CloseHandle(held);
        CHECK(st->cfg.source == MapSource::Both);
    }

    // Notes, places, photos and surveys
    CHECK(write(base / "releves" / "fiches.json", "{\"" + gs + "\":{\"position\":{\"x\":1,\"y\":2,\"z\":3,\"choisie\":true,\"releve\":\"s1\"},"
          "\"note\":{\"texte\":\"old\",\"langue\":\"fr\",\"date\":\"20261225\"},\"photo\":\"p.jpg\"},"
          "\"" + mg + "\":{\"note\":{\"texte\":\"new\",\"langue\":\"fr\",\"date\":\"20261226\"}},"
          "\"" + alone + "\":{\"note\":{\"texte\":\"kept\",\"langue\":\"fr\",\"date\":\"20261226\"}}}"));
    SurveyRecord r;
    r.id = "20261225-120000-1";
    r.marker = gs;
    r.photos = {"p.jpg"};
    CHECK(SurveyStore(base / "releves").append(r));
    {
        const auto st = start("fr", MapSource::MapGenie, "k");
        SurveyDesk desk;
        desk.init(*st, GameItemMap{});
        const MarkerEdit* e = st->edits.find(mg);
        CHECK(e && e->hasPlace && e->byHand && e->survey == "s1" && e->note == "new\nold" && e->mainPhoto == "p.jpg");
        CHECK(!st->edits.find(gs) && st->edits.find(alone)->note == "kept");
        CHECK(st->surveys.photos(mg, "p.jpg").size() == 1 && st->surveys.photos(gs, "p.jpg").empty());
        desk.stop(*st);
        MarkerEdits disk;
        CHECK(disk.load(base / "releves" / "fiches.json") == FileRead::Read && *disk.find(mg) == *e && !disk.find(gs));
        int copies = 0;
        for (const auto& d : std::filesystem::directory_iterator(base / "backups")) copies += std::filesystem::exists(d.path() / "fiches.json");
        CHECK(copies == 1);
    }
    std::printf("[PASS] Gamersky's progress, filters and notes at MapGenie\n");
    return 0;
}

int testSaveSyncRegressions(const std::filesystem::path& assets) {
    // 1. 100%-complete position pools whose game hash count differs from marker count (18 meditation stats -> 11 markers)
    GameItemMap items;
    CHECK(items.load(assets / "data" / "game_items.txt"));
    std::vector<uint32_t> meditationHashes;
    for (const auto& item : items.items()) {
        if (item.kind == 'm' && item.progressKey == "meditation") meditationHashes.push_back(item.hash);
    }
    CHECK(meditationHashes.size() == 18 && items.pool("meditation") && items.pool("meditation")->size() == 11);
    GameSyncResolver resolver;
    std::vector<std::string> resolved;
    resolver.resolve(items, meditationHashes, resolved);
    CHECK(resolved.size() == 11 && resolved == *items.pool("meditation"));
    // The game answers 0 found for the magazines' ids: never unticked for it, ticked where one is picked up
    for (const char* topic : {"cars", "conspiracy", "fishing", "fitness", "guns", "prepper", "superrich", "wealth",
                              "maleporno", "femaleporno", "spanishgossip"}) {
        const uint32_t id = joaat(std::string("collectiblemagazine") + topic);
        CHECK(items.find(id) && items.find(id)->kind == 'p' && items.find(id)->progressKey == "reading");
        CHECK(resyncUnticks(items, {}, {id}, nullptr, {}).empty());
    }
    const auto* reading = items.pool("reading");
    CHECK(reading && std::find(reading->begin(), reading->end(), "mg:1091832") != reading->end());  // Drive Shaft 2

    // 2. Books with several markers, Wyman completed cars, and Arcade cabinet games resolve as 1-member sets
    resolved.clear();
    resolver.resolve(items, {0x01832C64u}, resolved);  // Ashes of Glory
    CHECK(resolved.size() == 3);
    resolved.clear();
    resolver.resolve(items, {joaat("wymantransgressorvehicle")}, resolved);
    CHECK(resolved.size() == 3);
    resolved.clear();
    resolver.resolve(items, {joaat("arcadegamesurvivor")}, resolved);
    CHECK(resolved.size() == 16);

    // 3. Chinese (foldGamersky == false): syncTwins, markCollectedKeys, toggleCollected, and resyncProgress mirror gs <-> mg
    const auto base = freshFolder("zh_twin_sync");
    std::filesystem::create_directories(base / "data");
    for (const char* name : {"gamersky.json", "mapgenie.json", "gamersky_links.txt"}) {
        std::filesystem::copy_file(assets / "data" / name, base / "data" / name, std::filesystem::copy_options::overwrite_existing);
    }
    const auto [gsFirst, mgFirst] = [&] {
        MapDataStore tmp;
        tmp.loadAll(base);
        return std::make_pair(tmp.gamersky.markers[static_cast<size_t>(tmp.gamerskyLinks[0].first)].progressKey,
                              tmp.mapgenie.markers[static_cast<size_t>(tmp.gamerskyLinks[0].second)].progressKey);
    }();
    { std::ofstream(base / "progress.json", std::ios::binary) << "{\"collected\":[\"gs:918204\"]}"; }
    MapDataStore data;
    CHECK(data.loadAll(base));
    data.applyMarkerLanguage(base / "data", "zh");
    CHECK(!data.foldGamersky && !data.gamerskyLinks.empty());
    CHECK(data.syncTwins(true) == 1);
    CHECK(data.progress.isCollected("gs:918204") && data.progress.isCollected("mg:918204"));
    CHECK(data.isCollected(data.refOf("gs:918204")) && data.isCollected(data.refOf("mg:918204")));

    CHECK(data.markCollectedKeys({mgFirst}, false) == 1);
    CHECK(data.progress.isCollected(mgFirst) && data.progress.isCollected(gsFirst));
    CHECK(data.isCollected(data.refOf(mgFirst)) && data.isCollected(data.refOf(gsFirst)));
    CHECK(!data.toggleCollected(data.refOf(mgFirst)));
    CHECK(!data.progress.isCollected(mgFirst) && !data.progress.isCollected(gsFirst));
    CHECK(!data.isCollected(data.refOf(mgFirst)) && !data.isCollected(data.refOf(gsFirst)));
    CHECK(data.toggleCollected(data.refOf(gsFirst)));
    CHECK(data.progress.isCollected(mgFirst) && data.progress.isCollected(gsFirst));
    CHECK(data.resyncProgress({mgFirst}, "20261228-120000") == 1);
    CHECK(!data.progress.isCollected(mgFirst) && !data.progress.isCollected(gsFirst));

    // One MapGenie marker linked to several Gamersky ones: they go together, and none comes back at the next start
    {
        std::unordered_map<int, std::vector<int>> byMg;
        for (const auto& [gs, mg] : data.gamerskyLinks) byMg[mg].push_back(gs);
        const auto several = std::find_if(byMg.begin(), byMg.end(), [](const auto& e) { return e.second.size() > 1; });
        CHECK(several != byMg.end());
        const std::string mg = data.mapgenie.markers[static_cast<size_t>(several->first)].progressKey;
        const std::string a = data.gamersky.markers[static_cast<size_t>(several->second[0])].progressKey;
        const std::string b = data.gamersky.markers[static_cast<size_t>(several->second[1])].progressKey;
        CHECK(data.toggleCollected(data.refOf(b)));
        CHECK(data.progress.isCollected(a) && data.progress.isCollected(b) && data.progress.isCollected(mg));
        CHECK(!data.toggleCollected(data.refOf(a)));
        CHECK(!data.progress.isCollected(a) && !data.progress.isCollected(b) && !data.progress.isCollected(mg));
        CHECK(data.syncTwins(false) == 0 && !data.progress.isCollected(a));
    }

    // 3b. A standout vehicle with two places, in any language: the game counts it once (seen in game on the Blue
    // Drake Penumbra, scanned at Gellhorn Raceway after its other place: not ticked)
    {
        const auto folder = freshFolder("same_objects");
        std::filesystem::create_directories(folder / "data");
        for (const char* name : {"gamersky.json", "mapgenie.json", "gamersky_links.txt", "same_objects.txt"}) {
            std::filesystem::copy_file(assets / "data" / name, folder / "data" / name, std::filesystem::copy_options::overwrite_existing);
        }
        const std::string one = "mg:1111277", two = "mg:1115603";
        for (const char* language : {"fr", "zh"}) {
            { std::ofstream(folder / "progress.json", std::ios::binary) << "{\"collected\":[\"" << one << "\"]}"; }
            MapDataStore cars;
            CHECK(cars.loadAll(folder) && cars.sameObjects.size() == 19);
            cars.applyMarkerLanguage(folder / "data", language);
            const int category = cars.getMarker(cars.refOf(one))->catIndex;
            CHECK(cars.mapgenie.categories[category].collectedCount == 1);
            CHECK(cars.syncTwins(true) >= 1 && cars.isCollected(cars.refOf(two)));  // ticked before this version
            CHECK(cars.mapgenie.categories[category].collectedCount == 2 && cars.syncTwins(true) == 0);
            ProgressStore saved;
            CHECK(saved.load(folder / "progress.json") == ProgressLoad::Read && saved.isCollected(two));
            CHECK(!cars.toggleCollected(cars.refOf(two)) && !cars.isCollected(cars.refOf(one)));
            CHECK(cars.syncTwins(true) == 0);  // unticked at one, it does not come back
            CHECK(cars.markCollectedKeys({two}) == 1 && cars.isCollected(cars.refOf(one)));  // by the game's counter
        }
        // A safe with two possible spots (issue 42): the second is no longer on the map, its tick goes to the first
        {
            const std::string kept = "mg:41061992409", gone = "mg:40607649091";
            const auto probe = std::make_unique<MapDataStore>();
            CHECK(probe->loadAll(folder));
            const bool first = probe->refOf(kept).valid();
            const std::string on = first ? kept : gone, off = first ? gone : kept;
            CHECK(probe->refOf(on).valid() && !probe->refOf(off).valid());
            { std::ofstream(folder / "progress.json", std::ios::binary) << "{\"collected\":[\"" << off << "\"]}"; }
            const auto safes = std::make_unique<MapDataStore>();
            CHECK(safes->loadAll(folder));
            CHECK(safes->syncTwins(true) == 1 && safes->isCollected(safes->refOf(on)));
            CHECK(!safes->toggleCollected(safes->refOf(on)) && safes->syncTwins(true) == 0 && !safes->isCollected(safes->refOf(on)));
            const auto again = std::make_unique<MapDataStore>();  // unticked, it does not come back at the next start
            CHECK(again->loadAll(folder) && again->syncTwins(true) == 0 && !again->isCollected(again->refOf(on)));
        }
        // Outside Chinese, Gamersky's markers are left alone, after a change of language as well
        MapDataStore cars;
        CHECK(cars.loadAll(folder));
        cars.applyMarkerLanguage(folder / "data", "zh");
        CHECK(cars.markCollectedKeys({mgFirst}) == 1 && cars.isCollected(cars.refOf(gsFirst)));
        CHECK(!cars.toggleCollected(cars.refOf(mgFirst)));
        cars.applyMarkerLanguage(folder / "data", "fr");
        CHECK(cars.markCollectedKeys({mgFirst}) == 1 && !cars.isCollected(cars.refOf(gsFirst)));
        std::printf("[PASS] A standout vehicle with two places is ticked and unticked at both\n");
    }

    // 4. Both protagonists' persistent inventories (Lucia 0xC0000002 + Jason 0xC0000003) are always included
    const auto invJasonActive = collectInventoryIds(
        0xFFFFFFFFC0000003ull, {0xFFFFFFFFFFFFFFFFull, 0xFFFFFFFFFFFFFFFFull, 0xFFFFFFFFFFFFFFFFull},
        true, [](uint32_t id) { return id == kLuciaInventoryId || id == kJasonInventoryId; });
    CHECK((invJasonActive == std::vector<uint32_t>{kJasonInventoryId, kLuciaInventoryId}));
    const auto invTempPed = collectInventoryIds(
        0xFFFFFFFFC0000007ull, {0xC000000Au}, true,
        [](uint32_t id) { return id == kLuciaInventoryId || id == kJasonInventoryId || id == 0xC000000Au; });
    CHECK((invTempPed == std::vector<uint32_t>{0xC0000007u, kLuciaInventoryId, kJasonInventoryId, 0xC000000Au}));

    // 5. Save reload resets the flags, cursors, and timers completely
    SyncSessionFlags flags;
    flags.scanBaselineDone = flags.statBaselineDone = flags.extraSummaryLogged = true;
    flags.scanCursor = flags.statCursor = flags.opCursor = flags.kitCursor = 5;
    flags.scanResumeMs = flags.statResumeMs = flags.extraResumeMs = 9999;
    flags.extraLastTotal = 51;
    flags.statLastLogged = 29;
    std::vector<bool> scanRep = {true, true}, opRep = {true}, opAns = {true}, kitRep = {true, false};
    flags.reset(scanRep, opRep, opAns, kitRep);
    CHECK(!flags.scanBaselineDone && !flags.statBaselineDone && !flags.extraSummaryLogged);
    CHECK(flags.scanCursor == 0 && flags.statCursor == 0 && flags.opCursor == 0 && flags.kitCursor == 0);
    CHECK(flags.scanResumeMs == 0 && flags.statResumeMs == 0 && flags.extraResumeMs == 0);
    CHECK(!scanRep[0] && !scanRep[1] && !opRep[0] && !opAns[0] && !kitRep[0]);

    std::printf("[PASS] Save sync regressions: pool completion, Chinese gs/mg twin sync, protagonist inventories, save reload reset\n");
    return 0;
}
}  // namespace

// Places closed now: the estimate only for a closing seen together with its robbery, and the markers' state
int testClosedPlaces(const std::filesystem::path& assets) {
    using Change = PlaceWatch::Change;
    const auto at = [](int h, int m) { return h * 60 + m; };
    {  // the shop timed in the game: 15:36 -> 3:46
        PlaceWatch w;
        CHECK(w.look(false, false, 0, at(15, 23)) == Change::None && !w.closed());
        CHECK(w.look(true, true, 1, at(15, 36)) == Change::Closed && w.closed());
        CHECK(w.reopenMinute() == at(3, 50));
        CHECK(w.look(true, true, 1, at(23, 50)) == Change::None && w.reopenMinute() == at(3, 50));
        CHECK(w.look(true, true, 1, at(3, 40)) == Change::None && w.reopenMinute() == at(3, 50));
        CHECK(w.look(false, true, 1, at(3, 46)) == Change::Opened && !w.closed() && w.reopenMinute() == -1);
        // closed for the night later on: the old robbery explains nothing
        CHECK(w.look(true, true, 1, at(22, 2)) == Change::Closed && w.reopenMinute() == -1);
    }
    {  // closed without a robbery, or already closed at the first look
        PlaceWatch w, first;
        w.look(false, false, 0, at(22, 0));
        CHECK(w.look(true, false, 0, at(22, 2)) == Change::Closed && w.reopenMinute() == -1);
        CHECK(first.look(true, true, 1, at(12, 0)) == Change::None && first.closed() && first.reopenMinute() == -1);
    }
    {  // robbed again: the count alone rises, a little before or after the closing
        PlaceWatch w, later;
        w.look(false, true, 1, at(10, 0));
        w.look(false, true, 2, at(10, 2));
        CHECK(w.look(true, true, 2, at(10, 5)) == Change::Closed && w.reopenMinute() == at(22, 20));
        later.look(false, true, 1, at(10, 0));
        later.look(true, true, 1, at(10, 5));
        CHECK(later.reopenMinute() == -1);
        later.look(true, true, 2, at(10, 9));
        CHECK(later.reopenMinute() == at(22, 20));
    }
    {  // still closed well after the estimate, and a clock put back a little
        PlaceWatch w;
        w.look(false, false, 0, at(8, 0));
        w.look(true, true, 1, at(8, 0));
        w.look(true, true, 1, at(7, 58));
        CHECK(w.reopenMinute() == at(20, 10));
        w.look(true, true, 1, at(20, 0));
        CHECK(w.reopenMinute() == at(20, 10));
        w.look(true, true, 1, at(20, 40));
        CHECK(w.closed() && w.reopenMinute() == -1);
    }
    {
        SharedBridge bridge;
        std::vector<ClosedPlace> got;
        bridge.setClosedPlaces({});
        CHECK(!bridge.takeClosedPlaces(got));
        bridge.setClosedPlaces({{0xAEE411C4u, 230}});
        CHECK(bridge.takeClosedPlaces(got) && got.size() == 1 && got[0].reopenMinute == 230);
        bridge.setClosedPlaces({{0xAEE411C4u, 230}});
        CHECK(!bridge.takeClosedPlaces(got));
        bridge.setClosedPlaces({});
        CHECK(bridge.takeClosedPlaces(got) && got.empty());
    }
    MapDataStore data;
    ProgressStore none;
    CHECK(data.mapgenie.loadFromJson(assets / "data" / "mapgenie.json", MapSource::MapGenie, none));
    const MarkerRef shop = data.refOf("mg:1090247"), bank = data.refOf("mg:1090132");
    CHECK(shop.valid() && bank.valid());
    data.setClosed({{"mg:1090247", 230}, {"mg:1090132", -1}, {"mg:0", 5}});
    CHECK(data.closedMarkers().size() == 2 && data.getMarker(shop)->closedNow && data.getMarker(shop)->reopenMinute == 230);
    CHECK(data.getMarker(bank)->closedNow && data.getMarker(bank)->reopenMinute == -1);
    data.setClosed({{"mg:1090132", -1}});
    CHECK(data.closedMarkers().size() == 1 && !data.getMarker(shop)->closedNow && data.getMarker(shop)->reopenMinute == -1);
    std::printf("[PASS] Closed places: state, estimate after a robbery, markers\n");
    return 0;
}

int main(int argc, char** argv) {
    const std::filesystem::path assets = argc > 1 ? std::filesystem::path(argv[1]) : std::filesystem::path(LEONIDA_ASSETS_DIR);
    CoInitializeEx(nullptr, COINIT_MULTITHREADED);
    if (testPickupWatch() || testSurveyStore() || testSurveyRules() || testSurveyRecorder() || testSurveyPending() || testSurveySettings() ||
        testMarkerEdits() || testTextBox() || testCorrections() || testPhotoView() || testKnownHeight() || testMovedMarkers(assets) ||
        testSurveyDesk(assets) || testGamerskyFold(assets) || testSaveSyncRegressions(assets) || testClosedPlaces(assets)) return 1;
    std::printf("All survey tests passed\n");
    return 0;
}
