#pragma once

#include "../macros/macro.hpp"
#include "../macros/cps.hpp"
#include <map>
#ifndef NOMINMAX
#define NOMINMAX
#endif
#include <windows.h>
#include <unordered_set>
#include <limits>
#include <algorithm>
#include <array>
#include <cmath>
#include <cstdio>
#include <string>
#include <string_view>
#include <utility>
#include <vector>
#include "jump_preview.hpp"
#include "frame_keys.hpp"
#include "../visuals/hitboxes.hpp"
#include "../visuals/trajectory_options.hpp"
#include "../playback/playback_clock.hpp"
#include "../playback/bookmarks.hpp"
#include "../render/options.hpp"
#include "../diagnostics/profiling.hpp"

namespace trbot::ui {
namespace fs = std::filesystem;
inline std::string utf8(fs::path const& path) {
    auto u = path.u8string();
    return {u.begin(), u.end()};
}
using std::string;
using std::vector;
using trbot::Event;

inline string number(int n) {
    auto s = std::to_string(n);
    for (int i = int(s.size()) - 3; i > 0; i -= 3)
        s.insert(i, ",");
    return s;
}
inline string clockText(double seconds) {
    auto s = uint64_t(std::clamp(seconds, 0., 1e15));
    char buf[48];
    snprintf(buf, sizeof buf, "%02llu:%02llu.%d", s / 60, s % 60, int(std::fmod(seconds * 10, 10.)));
    return buf;
}
inline string trim(string s) {
    if (s.find_first_not_of(" \t") == s.npos)
        return {};
    return s.substr(s.find_first_not_of(" \t"), s.find_last_not_of(" \t") - s.find_first_not_of(" \t") + 1);
}
inline std::wstring toWide(const string &s) {
    int count = MultiByteToWideChar(CP_UTF8, 0, s.data(), int(s.size()), nullptr, 0);
    std::wstring w(count, L' ');
    if (count)
        MultiByteToWideChar(CP_UTF8, 0, s.data(), int(s.size()), w.data(), count);
    return w;
}
inline string fold(const string &s) {
    auto w = toWide(s);
    int count = int(w.size());
    if (count)
        CharLowerBuffW(w.data(), count);
    string result(WideCharToMultiByte(CP_UTF8, 0, w.data(), count, nullptr, 0, nullptr, nullptr), ' ');
    if (!result.empty())
        WideCharToMultiByte(CP_UTF8, 0, w.data(), count, result.data(), int(result.size()), nullptr, nullptr);
    return result;
}
inline string cleanName(string s) {
    s = trim(s);
    if (fold(s).ends_with(".txt") || fold(s).ends_with(".slc"))
        s.resize(s.size() - 4);
    s = trim(s);
    if (s.empty() || s.back() == '.' || s.find_first_of("\\/:*?\"<>|") != s.npos)
        return {};
    return s;
}
struct Source {
    int id;
    string name, path, formats;
    bool enabled = true;
    bool temporary = false;
};
struct Row {
    int id, source;
    string name, ext;
    int count;
    bool star;
    int64_t stamp;
    int rate;
    vector<Event> recorded;
    string slcMeta{};
    bool canRewrite = true;
    string file() const { return name + ext; }
    bool silicate() const { return !slcMeta.empty(); }
    bool imported() const { return silicate() || fold(ext) != ".txt"; }
    static bool hasMovement(const vector<Event>& data) {
        return std::any_of(data.begin(), data.end(), [](const Event& e) { return e.button != 1; });
    }
    bool movement = hasMovement(recorded);
    cps::WarpTrack warps{};
    bool canOverwriteAt(int tps) const {
        return canRewrite && silicate() == (fold(ext) == ".slc") &&
               (silicate() || tps <= 10000 || rate > 10000);
    }
};
enum Order { Recent, Name, Inputs, SourceName };
using trbot::HitboxOptions;
struct Studio {
    static constexpr int local = 1;
    static constexpr int themeCount = 11;
    static constexpr float sliderSpeed = 2.f;
    int rate = 240, fps = 60;
    float speed = 1;
    bool syncAudio = false, keepPitch = true, overwrite = false;
    bool replaceImports = false;
    bool allowClicks = false;
    bool frameAdvance = false, paused = false;
    int holdDelay = 300, stepTPS = 30, savedStates = 240;
    TimingOptions timingOptions;
    HitboxOptions hitboxes;
    TrajectoryOptions trajectory;
    FrameKeys frameKeys;
    video::State video;
    cps::Limits cpsLimits;
    struct WarpPreference {
        int64_t stamp = 0;
        cps::Warps points;
    };
    std::map<string,WarpPreference> warpPreferences;
    cps::Warps takeWarps;
    void readWarps(Row& r, cps::Warps embedded);
    void storeWarps(Row& r);
    void observeWarp(uint64_t tick, double factor);
    int stepKey = 0, keyDirection = 0;
    double repeatAt = 0.;
    void clearFrameInput() {
        pendingSteps = 0;
        stepKey = 0;
        if (request == Rewind) request = NonePending;
    }
    void leaveLevel() {
        clearFrameInput();
        if (phase == Idle && events.empty()) time = 0.;
    }
    void toggleFrameAdvance() {
        frameAdvance = !frameAdvance;
        if (frameAdvance) time = double(frame()) / rate;
        clearFrameInput();
    }
    bool pressFrameKey(int key, double now) {
        const int action = frameKeys.find(key);
        if (action == FrameKeys::Toggle) {
            toggleFrameAdvance();
            return true;
        }
        if (action < 0 || action == FrameKeys::Menu || !frameAdvance) return false;
        stepKey = key;
        keyDirection = action == FrameKeys::Forward ? 1 : -1;
        step(keyDirection);
        repeatAt = now + holdDelay / 1000.;
        return true;
    }
    void repeatFrameKey(double now) {
        if (!frameAdvance || !stepKey || now < repeatAt) return;
        const int count = 1 + int(std::min(now - repeatAt, .25) * stepTPS);
        repeatAt = std::max(now, repeatAt + double(count) / stepTPS);
        step(count * keyDirection);
    }
    enum Tracks { P1 = 1, P2 = 2, Both = P1 | P2 };
    enum RecordMode { Fresh, Append, FromHere };
    Tracks tracks = Both;
    uint64_t recordStart = 0, furthestFrame = 0;
    bool fromCursor = false, fromPlayback = false, pausedAtStart = false, renamedTake = false;
    bool writes(int player) const { return (tracks & (1 << player)) != 0; }
    uint64_t frame() const { return uint64_t(time * rate + 1e-7); }
    double offset = 0, span = 8;
    bool follow = true, fitLive = false;
    void home() {
        fitLive = false;
        offset = 0;
        follow = true;
    }
    void changeRate(int value) {
        if (phase != Idle) {
            message("Stop playback or recording before changing TPS.", true);
            return;
        }
        time *= double(rate) / value;
        offset *= double(rate) / value;
        rate = value;
        if (auto* r = row(loaded); r && !r->canOverwriteAt(rate)) overwrite = false;
    }
    vector<Source> sources;
    vector<Row> rows;
    vector<int> visible;
    bool sessionFiles = false;
    int nextSource = 2, serial = 0, selected = 0, loaded = 0;
    int theme = 0;
    bool compactMenu = true;
    int menuScale = 100, defaultFPS = 60;
    bool lockWindow = false, autoClosePanels = true, timelineHidden = false;
    bool showTooltips = true, tooltipsBelow = true;
    static constexpr int minTooltipOpacity = 20;
    int tooltipOpacity = 100;
    bool reserveTooltipSpace() const { return showTooltips && tooltipsBelow; }
    bool transparentMenu = false;
    int menuOpacity = 78;
    void resetAppearance() {
        theme = 0;
        transparentMenu = false;
        menuOpacity = 78;
    }
    bool fastSeek = false, scanOffsets = false, logging = false;
    Profile frameProfile, updateProfile;
    string modVersion, geodeVersion, gameVersion;
    fs::path lastReport;
    string reportStatus;
    bool saveReport(const char* notes, int measuredFPS);
    fs::path directory;
    std::unordered_set<string> stars;
    string lastSettings;
    void initialize(fs::path dir, bool scan = true);
    void persist();
    struct ScanResult {
        int added = 0, hidden = 0, skipped = 0, unavailable = 0;
    };
    ScanResult refresh(const std::unordered_set<int>& drafts = {});
    int attachFile(fs::path const& path);
    void openFile(fs::path const& path);
    bool keepFile(int id);
    fs::path location(const Row& r);
    bool unchanged(const Row& r);
    bool relocate(Row& r, int src, const string& title);
    bool removeRow(int id);
    bool allows(const Source& src, string const& ext) const;
    bool writeFile(const fs::path& path, const vector<Event>& data, int tps, bool replace, string meta = {}, const cps::Warps& embedded = {});
    int saveNew(int folder, string title, string ext, const vector<Event>& data, int tps, string meta = {});
    bool updateMacro(Row& r, const vector<Event>& data, int tps);
    bool canUpdate(const Row& r, int tps) const {
        return (!r.imported() || replaceImports) && r.canOverwriteAt(tps);
    }
    bool replacesOriginal(const Row& r) const {
        return !renamedTake && r.name == name && canUpdate(r, rate) && (r.imported() || overwrite);
    }
    string copyExtension(const Row& r) const {
        return r.silicate() && canUpdate(r, r.rate) ? ".slc" : ".txt";
    }
    void setStar(Row& r, bool value);
    enum class ResetScope { All, Window, Playback, Visuals, Render, Keys, Diagnostics, Experiments };
    void resetSettings(ResetScope scope = ResetScope::All);
    bool load(int id, bool announce = true);
    bool saveCopy(string title, const vector<Event>& data, int tps, string ext = ".txt", string meta = {},
                  bool activate = true, cps::WarpTrack warps = {});
    bool convertMacro(int id, string title, const string& ext);
    string takeExtension = ".txt";
    bool save();
    bool begin(RecordMode mode = Fresh, Tracks target = Both);
    void cancel();
    bool favorites = false, resetScroll = true;
    Order order = Recent;
    char search[256]{}, name[256]{};
    string extension;
    enum Phase { Idle, Recording, Playing } phase = Idle;
    bool liveChanges = false;
    vector<Event> events;
    vector<Event> take;
    JumpPreview previewIndex;
    bool held[2]{};
    double time = 0, uiTime = 0;
    size_t cursor = 0;
    string notice;
    double until = 0;
    bool error = false;
    void message(string s, bool warn = false) {
        notice = std::move(s);
        error = warn;
        until = uiTime + (warn ? 8. : 3.8);
    }
    Source *source(int id) {
        for (auto &s : sources)
            if (s.id == id)
                return &s;
        return nullptr;
    }
    Row *row(int id) {
        for (auto &r : rows)
            if (r.id == id)
                return &r;
        return nullptr;
    }
    void filter(bool top = true) {
        auto q = fold(trim(search));
        struct Key {
            int id, inputs;
            int64_t stamp;
            string name, source;
        };
        vector<Key> matches;
        for (auto &r : rows) {
            auto s = source(r.source);
            if (!s || s->temporary != sessionFiles || !s->enabled ||
                (favorites && !r.star) || (!extension.empty() && r.ext != extension))
                continue;
            if (!q.empty() && fold(r.file() + " " + s->name).find(q) == q.npos)
                continue;
            matches.push_back({r.id, r.count, r.stamp, order == Name ? fold(r.file()) : "",
                               order == SourceName ? fold(s->name) : ""});
        }
        std::sort(matches.begin(), matches.end(), [this](auto &a, auto &b) {
            if (order == Name && a.name != b.name)
                return a.name < b.name;
            if (order == Inputs && a.inputs != b.inputs)
                return a.inputs > b.inputs;
            if (order == SourceName && a.source != b.source)
                return a.source < b.source;
            return a.stamp > b.stamp;
        });
        visible.clear();
        for (auto &m : matches)
            visible.push_back(m.id);
        if (std::find(visible.begin(), visible.end(), selected) == visible.end())
            selected = visible.empty() ? 0 : visible.front();
        resetScroll |= top;
    }
    void showFiles(bool session, int id = 0) {
        sessionFiles = session;
        favorites = false;
        search[0] = 0;
        extension.clear();
        order = Recent;
        selected = id ? id : loaded;
        filter();
    }
    void reveal(int id) {
        if (auto r = row(id)) {
            auto* src = source(r->source);
            src->enabled = true;
            showFiles(src->temporary, id);
        }
    }
    enum Request { NonePending, StartRun, Seek, ChangeInputs, StopRun, Rewind, SaveBookmark, RestoreBookmark };
    Request request = NonePending;
    Bookmarks bookmarks;
    BookmarkKey bookmarkKey() {
        auto* file = row(loaded);
        return {bookmarks.level, loaded, rate, file ? file->stamp : 0, bookmarks.practice};
    }
    bool canBookmark() const {
        return !bookmarks.level.empty() && request == NonePending && !video.busy() &&
               !recovering && !waiting && !stopAfterDeath && !retryPending &&
               (phase == Playing || (phase == Idle && !loaded && events.empty()));
    }
    bool jumpToBookmark(int id) {
        auto* mark = bookmarks.find(id);
        if (!mark || mark->key != bookmarkKey() || bookmarks.level.empty() || phase == Recording ||
            video.busy() || recovering || waiting || request != NonePending) return false;
        if (!mark->state && !mark->key.macro) return false;
        clearFrameInput();
        bookmarks.selected = id;
        request = RestoreBookmark;
        return true;
    }
    bool editorFrozen = false, capturingText = false, waiting = false, recovering = false;
    bool acceptsPlaybackClicks() const {
        return allowClicks && phase == Playing && !video.busy() && !recovering &&
               !paused && !editorFrozen && !capturingText && (speed > 0.f || frameAdvance);
    }
    bool preservePauseInput(int player) const {
        return phase == Playing || (phase == Recording && (recovering || !writes(player)));
    }
    bool stopAfterDeath = false;
    bool retryPending = false;
    uint64_t destination = 0, simulatedFrame = 0, recoveryStart = 0;
    uint64_t playheadFrame() const { return recovering ? simulatedFrame : frame(); }
    void startRecovery(uint64_t current) {
        recoveryStart = simulatedFrame = current;
        recovering = current < destination;
    }
    int recoveryPercent() const {
        if (!recovering || destination <= recoveryStart) return 0;
        return int(std::min(99., 100. * (simulatedFrame - recoveryStart) / (destination - recoveryStart)));
    }
    bool publishFrame(uint64_t next, bool p1, bool p2) {
        if (recovering) {
            simulatedFrame = next;
            if (next < destination) return false;
        }
        time = double(next) / rate;
        furthestFrame = std::max(furthestFrame, next);
        held[0] = p1;
        held[1] = p2;
        waiting = false;
        return std::exchange(recovering, false);
    }
    uint64_t pendingSteps = 0;
    void launch(uint64_t tick) {
        destination = tick;
        pendingSteps = 0;
        request = StartRun;
        waiting = true;
    }
    void changedInputs() {
        if (request == Seek) request = StartRun;
        if (request == SaveBookmark || request == RestoreBookmark) request = NonePending;
        if (phase != Idle && request == NonePending)
            request = ChangeInputs;
    }
    bool hasName(int src, const string &file, int except = 0) {
        auto key = fold(file);
        for (auto &r : rows)
            if (r.id != except && r.source == src && fold(r.file()) == key)
                return true;
        std::error_code ec;
        return !except && fs::exists(fs::path(toWide(source(src)->path)) / toWide(file), ec);
    }
    string unique(int src, const string &title, const string &ext, int first = 1) {
        for (int i = first; ; ++i) {
            auto candidate = i == 1 ? title : title + " (" + std::to_string(i) + ")";
            if (!hasName(src, candidate + ext))
                return candidate;
        }
    }
    static const vector<Event>& timeline(const Row& r) { return r.recorded; }
    void removeSource(int id) {
        if (id == local) return;
        if (auto r = row(loaded); r && r->source == id) clearLoaded();
        std::erase_if(rows, [=](auto &r) { return r.source == id; });
        std::erase_if(sources, [=](auto &s) { return s.id == id; });
        filter();
    }
    void clearLoaded() {
        if (liveChanges && loaded) bookmarks.invalidate(loaded);
        loaded = 0;
        liveChanges = false;
        overwrite = false;
        events.clear();
        stop();
        name[0] = 0;
    }
    // "frame" is the next simulation tick. Inputs at the cut belong to the new take.
    void readInputs(bool rewind = false) {
        if (rewind) {
            cursor = 0;
            held[0] = held[1] = false;
        }
        auto &seq = active();
        while (cursor < seq.size() && seq[cursor].frame < frame()) {
            auto &e = seq[cursor++];
            if (e.button == 1) held[e.p2] = e.down;
        }
    }
    void replacePlayback(vector<Event> inputs) {
        if (events != inputs) bookmarks.invalidate(loaded);
        previewIndex.invalidate();
        events = std::move(inputs);
        if (phase == Idle) {
            time = std::min(time, duration());
            furthestFrame = std::min(furthestFrame, events.empty() ? uint64_t(0) : events.back().frame + 1);
        }
        readInputs(true);
        changedInputs();
    }
    void seek(uint64_t target, bool bookmark = false) {
        if (phase == Recording)
            return;
        if (!bookmark) bookmarks.rebuild = 0;
        const auto current = request == Seek ? simulatedFrame : playheadFrame();
        const auto goal = bookmark ? target : std::min(target, events.empty() ? uint64_t(0) : events.back().frame + 1);
        if (phase == Playing && request == NonePending && !recovering && goal == current) return;
        furthestFrame = goal;
        time = double(furthestFrame) / rate;
        if (time < offset || time > offset + span)
            offset = std::max(0., time - span * .5);
        if (phase == Playing && (request == NonePending || request == Seek || request == Rewind)) {
            destination = goal;
            pendingSteps = 0;
            if (recovering && request == NonePending && goal > current) return;
            if (goal < current) readInputs(true);
            startRecovery(current);
            request = Seek;
            waiting = true;
            return;
        }
        readInputs(true);
        if (phase == Playing) launch(furthestFrame);
    }
    void play() {
        if (events.empty() || phase == Recording)
            return;
        seek(time >= duration() ? 0 : frame());
        paused = false;
        follow = true;
        phase = Playing;
        launch(frame());
        until = 0;
    }
    void stop() {
        previewIndex.invalidate();
        bookmarks.selected = bookmarks.rebuild = 0;
        if (request == SaveBookmark || request == RestoreBookmark) request = NonePending;
        stepKey = 0;
        if (phase != Idle || waiting) request = StopRun;
        pendingSteps = destination = simulatedFrame = recoveryStart = 0;
        waiting = recovering = stopAfterDeath = retryPending = false;
        phase = Idle;
        home();
        time = 0;
        cursor = recordStart = furthestFrame = 0;
        fromCursor = fromPlayback = paused = pausedAtStart = renamedTake = false;
        tracks = Both;
        held[0] = held[1] = false;
    }
    void prepareLevelEntry() {
        clearFrameInput();
        if (phase != Playing || video.busy() || request == StartRun) return;
        stop();
        if (!events.empty()) play();
    }
    bool canRender() const {
        return !video.busy() && phase != Recording && !events.empty() &&
            video.deps.ready() && video.options.valid();
    }
    bool recordAt(uint64_t tick, int player, bool down) {
        if (phase != Recording || tick < recordStart || !writes(player) || held[player] == down)
            return false;
        auto at = std::upper_bound(take.begin(), take.end(), tick,
            [](uint64_t t, const Event& e) { return t < e.frame; });
        previewIndex.invalidate(at - take.begin());
        take.insert(at, {tick, down, player == 1});
        held[player] = down;
        return true;
    }
    void trimTake(uint64_t tick) {
        auto at = std::lower_bound(take.begin(), take.end(), tick,
            [](const Event& e, uint64_t f) { return e.frame < f; });
        previewIndex.invalidate(at - take.begin());
        take.erase(std::remove_if(at, take.end(), [&](const Event& e) {
            return e.button == 1 && writes(e.p2);
        }), take.end());
    }
    void resumeAt(uint64_t next, bool retry) {
        if (phase == Recording) {
            trimTake(std::max(next, recordStart));
            while (!takeWarps.empty() && takeWarps.back().frame>=next) takeWarps.pop_back();
        }
        if (retry) furthestFrame = next;
        time = double(next) / rate;
        waiting = recovering = retryPending = stopAfterDeath = false;
        pendingSteps = 0;
        destination = next;
        readInputs(true);
        if (follow && (time < offset || time > offset + span)) offset = std::max(0., time - span * .5);
    }
    uint64_t rewindLimit() const {
        auto depth = uint64_t(savedStates);
        return std::max(recordStart, furthestFrame > depth ? furthestFrame - depth : 0);
    }
    void step(int count) {
        if (!frameAdvance || !count || stopAfterDeath || recovering || retryPending) return;
        if (phase == Idle && !events.empty()) {
            auto next = frame();
            seek(count < 0 ? next - std::min(next, uint64_t(-count)) : next + count);
            phase = Playing;
            launch(frame());
            return;
        }
        if (count > 0) {
            pendingSteps = std::min<uint64_t>(pendingSteps + count, 10000);
            return;
        }
        auto current = frame();
        auto target = std::max(current - std::min(current, uint64_t(-count)), rewindLimit());
        pendingSteps = 0;
        if (target >= current) return;
        destination = target;
        request = Rewind;
    }
    const vector<Event> &active() const { return phase == Recording ? take : events; }
    double duration() const { return active().empty() ? 0. : double(active().back().frame + 1) / rate; }
};
Studio& studio();
}
