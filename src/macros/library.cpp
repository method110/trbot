#include "../ui/studio.hpp"
#include <charconv>
#include <fstream>
#include <iomanip>
#include <sstream>
#include <unordered_map>

namespace trbot::ui {
namespace {
    using Error = std::error_code;
    bool validTitle(const string &name) {
        if (name.empty() || name.size() > 255 || name.back() == '.' || name.back() == ' ' ||
            name.find_first_of("\\/:*?\"<>|") != string::npos ||
            std::any_of(name.begin(), name.end(), [](unsigned char ch) { return ch < 32; })) return false;
        auto base = fold(trim(name.substr(0, name.find('.'))));
        if (base == "con" || base == "prn" || base == "aux" || base == "nul" ||
            (base.size() == 4 && (base.starts_with("lpt") || base.starts_with("com")) &&
                base[3] >= '0' && base[3] <= '9')) return false;
        return utf8(fs::path(toWide(name))) == name;
    }
    int64_t stampOf(const fs::path& path) {
        Error ec;
        auto stamp = fs::last_write_time(path, ec);
        return ec ? 0 : stamp.time_since_epoch().count();
    }
    bool regular(const fs::path& path) {
        auto attr = GetFileAttributesW(path.c_str());
        return attr != INVALID_FILE_ATTRIBUTES && !(attr & (FILE_ATTRIBUTE_REPARSE_POINT | FILE_ATTRIBUTE_DIRECTORY));
    }
    bool commit(const fs::path& path, const string& bytes, bool replace) {
        auto temp = path.parent_path() / (L".trbot-" + std::to_wstring(GetCurrentProcessId()) +
            L"-" + std::to_wstring(GetTickCount64()) + L".tmp");
        HANDLE h = CreateFileW(temp.c_str(), GENERIC_WRITE, 0, nullptr, CREATE_NEW, FILE_ATTRIBUTE_NORMAL, nullptr);
        if (h == INVALID_HANDLE_VALUE) return false;
        DWORD n = 0;
        bool ok = bytes.size() <= MAXDWORD && WriteFile(h, bytes.data(), DWORD(bytes.size()), &n, nullptr) &&
                  n == bytes.size() && FlushFileBuffers(h);
        CloseHandle(h);
        if (ok) ok = MoveFileExW(temp.c_str(), path.c_str(),
            MOVEFILE_WRITE_THROUGH | (replace ? MOVEFILE_REPLACE_EXISTING : 0));
        if (!ok) DeleteFileW(temp.c_str());
        return ok;
    }
}

void Studio::initialize(fs::path dir, bool scan) {
    directory = std::move(dir);
    defaultFPS = fps;
    replaceImports = false;
    compactMenu = true;
    Error ec;
    fs::create_directories(directory / "macros", ec);
    if (ec) message("Could not create the TRBot macros folder.", true);
    sources = {{local, "TRBot", utf8(directory / "macros"), ".txt, .slc"}};
    video.profiles.clear();
    cpsLimits = {};
    warpPreferences.clear();
    std::ifstream input(directory / "studio.ini", std::ios::binary);
    string key, file;
    while (input >> key) {
        if (key == "settings") {
            input >> theme >> syncAudio >> keepPitch >> holdDelay >> stepTPS >> savedStates >> fps;
            if (theme < 0 || theme >= themeCount) theme = 0;
            holdDelay = std::clamp(holdDelay, 0, 5000);
            stepTPS = std::clamp(stepTPS, 1, 1000);
            savedStates = std::clamp(savedStates, 1, 10000);
            fps = std::clamp(fps, 30, 10000);
        } else if (key == "cps" || key == "cpsWarps") {
            std::getline(input,file);
            std::istringstream values(file);
            if (key=="cps") {
                cps::Limits limits;
                if (values>>limits.second>>limits.frame>>limits.burst>>limits.clicks && limits.valid())
                    cpsLimits=limits;
            } else {
                string path;
                WarpPreference pref;
                if (!(values>>std::quoted(path)>>pref.stamp)) continue;
                Timewarp w{};
                while (values>>w.frame>>w.factor && w.frame!=UINT64_MAX && std::isfinite(w.factor) && w.factor>0 &&
                       (pref.points.empty() || w.frame>pref.points.back().frame)) pref.points.push_back(w);
                if (values.eof()) warpPreferences[path]=std::move(pref);
            }
        } else if (key == "window" || key == "tooltips" || key == "appearance" ||
                   key == "experiments" || key == "diagnostics") {
            std::getline(input, file);
            std::istringstream values(file);
            bool a, b, c;
            int scale;
            if (key == "window" && values >> scale >> a >> b && scale >= 75 && scale <= 200) {
                menuScale = scale;
                lockWindow = a;
                autoClosePanels = b;
                if (values >> c) timelineHidden = c;
            } else if (key == "tooltips" && values >> a >> b >> scale) {
                showTooltips = a;
                tooltipsBelow = b;
                tooltipOpacity = std::clamp(scale, minTooltipOpacity, 100);
            } else if (key == "appearance" && values >> a >> scale) {
                transparentMenu = a;
                menuOpacity = std::clamp(scale,30,95);
            } else if (key == "experiments" && values >> a >> b) {
                fastSeek = a;
                scanOffsets = b;
            } else if (key == "diagnostics" && values >> a >> b >> c) {
                logging = a;
                frameProfile.enabled = b;
                updateProfile.enabled = c;
            }
        } else if (key == "trajectory") {
            std::getline(input, file);
            std::istringstream values(file);
            TrajectoryOptions t;
            if (values >> t.enabled >> t.hold >> t.release >> t.seconds >> t.lineWidth) {
                t.normalize();
                trajectory = t;
            }
        } else if (key == "timing" || key == "hitboxes" || key == "frameKeys" || key == "video" || key == "videoProfile") {
            std::getline(input, file);
            std::istringstream values(file);
            if (key == "timing") {
                TimingOptions t;
                if (values >> t.lockFPS >> t.realTime >> t.trueRealTime >> t.lowestFPS) {
                    if (t.lockFPS) t.realTime = false;
                    t.lowestFPS = std::clamp(t.lowestFPS, 0, 10000);
                    timingOptions = t;
                }
            } else if (key == "hitboxes") {
                HitboxOptions h;
                if (values >> h.enabled >> h.player >> h.trail >> h.onDeath) {
                    hitboxes = h;
                    bool legacyFade;
                    if (values >> h.triggers >> h.rotated >> legacyFade >> h.length) {
                        h.length = std::clamp(h.length, 1, HitboxOptions::maxLength);
                        if (values >> h.inEditor >> h.lineWidth) {
                            h.lineWidth = std::clamp(h.lineWidth,HitboxOptions::minWidth,HitboxOptions::maxWidth);
                            values >> h.physics;
                        } else h.lineWidth = 1.5f;
                        hitboxes = h;
                    }
                }
            } else if (key == "video" || key == "videoProfile") {
                video::Options opt;
                string name;
                if (key == "videoProfile" && (!(values >> std::quoted(name)) || name.empty() || name.size() > 80)) continue;
                if (!video::readOptions(values,opt)) continue;
                if (name.empty()) video.options = opt;
                else video.profiles.push_back({name,opt});
            } else {
                FrameKeys keys;
                if (values >> keys.codes[0] >> keys.codes[1] >> keys.codes[2]) {
                    int menuKey;
                    if (values >> menuKey) keys.codes[FrameKeys::Menu] = menuKey;
                    if (keys.valid()) frameKeys = keys;
                }
            }
        } else if (key == "replaceImports" || key == "compactMenu" || key == "allowClicks") {
            string value;
            std::getline(input, value);
            if (key == "compactMenu") compactMenu = trim(value) != "0";
            else if (key == "allowClicks") allowClicks = trim(value) == "1";
            else replaceImports = trim(value) == "1";
        } else if (key == "star" && input >> std::quoted(file)) {
            stars.insert(file);
        } else if (key == "source") {
            Source s{};
            if (!(input >> s.enabled >> std::quoted(s.name) >> std::quoted(s.path) >> std::quoted(s.formats))) break;
            if (s.path.empty() || s.name.empty()) continue;
            if (fold(s.path) == fold(sources.front().path)) {
                sources.front().enabled = s.enabled;
            } else {
                s.id = nextSource++;
                sources.push_back(std::move(s));
            }
        } else {
            std::getline(input, file);
        }
    }
    if (scan) refresh();
}

void Studio::persist() {
    if (directory.empty()) return;
    std::ostringstream out;
    out << "settings " << theme << ' ' << syncAudio << ' ' << keepPitch << ' ' << holdDelay
        << ' ' << stepTPS << ' ' << savedStates << ' ' << fps << '\n';
    out << "replaceImports " << replaceImports << '\n';
    out << "allowClicks " << allowClicks << '\n';
    out << "compactMenu " << compactMenu << '\n';
    out << "window " << menuScale << ' ' << lockWindow << ' ' << autoClosePanels << ' ' << timelineHidden << '\n';
    out << "tooltips " << showTooltips << ' ' << tooltipsBelow << ' ' << tooltipOpacity << '\n';
    out << "appearance " << transparentMenu << ' ' << menuOpacity << '\n';
    out << "experiments " << fastSeek << ' ' << scanOffsets << '\n';
    out << "diagnostics " << logging << ' ' << frameProfile.enabled << ' ' << updateProfile.enabled << '\n';
    out << "timing " << timingOptions.lockFPS << ' ' << timingOptions.realTime << ' '
        << timingOptions.trueRealTime << ' ' << timingOptions.lowestFPS << '\n';
    out << "hitboxes " << hitboxes.enabled << ' ' << hitboxes.player << ' '
        << hitboxes.trail << ' ' << hitboxes.onDeath << ' ' << hitboxes.triggers << ' '
        << hitboxes.rotated << " 0 " << hitboxes.length
        << ' ' << hitboxes.inEditor << ' ' << hitboxes.lineWidth << ' ' << hitboxes.physics << '\n';
    out << "trajectory " << trajectory.enabled << ' ' << trajectory.hold << ' ' << trajectory.release
        << ' ' << trajectory.seconds << ' ' << trajectory.lineWidth << '\n';
    out << "cps " << cpsLimits.second << ' ' << cpsLimits.frame << ' ' << cpsLimits.burst << ' ' << cpsLimits.clicks << '\n';
    for (auto& [path,pref] : warpPreferences) {
        out << "cpsWarps " << std::quoted(path) << ' ' << pref.stamp << std::setprecision(17);
        for (auto w : pref.points) out << ' ' << w.frame << ' ' << w.factor;
        out << '\n' << std::setprecision(6);
    }
    out << "frameKeys";
    for (int code : frameKeys.codes) out << ' ' << code;
    out << "\nvideo ";
    video::writeOptions(out,video.options);
    for (auto& profile : video.profiles) {
        out << "videoProfile " << std::quoted(profile.name) << ' ';
        video::writeOptions(out,profile.options);
    }
    for (auto& s : sources) if (!s.temporary)
        out << "source " << s.enabled << ' ' << std::quoted(s.name) << ' ' << std::quoted(s.path)
            << ' ' << std::quoted(s.formats) << '\n';
    for (auto& fav : stars) out << "star " << std::quoted(fav) << '\n';
    auto data = out.str();
    if (data != lastSettings) {
        Error ec;
        fs::create_directories(directory,ec);
        if (!ec && commit(directory / "studio.ini", data, true)) lastSettings = std::move(data);
        else message("Could not save TRBot preferences.", true);
    }
}

void Studio::resetSettings(ResetScope scope) {
    auto resetting = [scope](ResetScope section) { return scope == ResetScope::All || scope == section; };
    if (resetting(ResetScope::Window)) {
        resetAppearance();
        compactMenu = true;
        lockWindow = timelineHidden = false;
        autoClosePanels = true;
        showTooltips = true;
        tooltipsBelow = true;
        tooltipOpacity = 100;
        menuScale = 100;
    }
    if (resetting(ResetScope::Playback)) {
        speed = 1.f;
        fps = defaultFPS;
        syncAudio = frameAdvance = overwrite = replaceImports = allowClicks = false;
        keepPitch = true;
        savedStates = 240;
        timingOptions = {};
        holdDelay = 300;
        stepTPS = 30;
        home();
        span = 8;
        clearFrameInput();
    }
    if (resetting(ResetScope::Visuals)) {
        hitboxes = {};
        trajectory = {};
    }
    if (resetting(ResetScope::Keys)) { frameKeys = {}; clearFrameInput(); }
    if (resetting(ResetScope::Render)) video.options = {};
    if (resetting(ResetScope::Experiments)) fastSeek = scanOffsets = false;
    if (resetting(ResetScope::Diagnostics)) {
        logging = false;
        frameProfile = {};
        updateProfile = {};
    }
    if (scope == ResetScope::All) {
        cpsLimits = {};
        favorites = false;
        search[0] = 0;
        order = Recent;
        extension.clear();
        sessionFiles = false;
        for (auto &s : sources) s.enabled = true;
        filter();
    }
    persist();
}

bool Studio::saveReport(const char* notes, int measuredFPS) {
    std::ostringstream data;
    data << "TRBot " << modVersion << " | GD " << gameVersion << " | Geode " << geodeVersion << " | Windows x64\n"
         << "FPS " << measuredFPS << " | Target " << fps << " | TPS " << rate << " | Speed " << speed << '\n'
         << "Inputs " << active().size() << " | Tick " << frame() << " | Frame Advance " << frameAdvance << '\n'
         << "Lock FPS " << timingOptions.lockFPS << " | Real Time " << timingOptions.realTime
         << " | True Real Time " << timingOptions.trueRealTime << '\n'
         << "Theme " << theme << " | Compact " << compactMenu << " | Scale " << menuScale << "%\n"
         << "Fast seek " << fastSeek << " | Offset scan " << scanOffsets << " | Hitboxes " << hitboxes.enabled << '\n'
         << "Allow clicks " << allowClicks << '\n'
         << "Export " << video.status() << " | " << video.options.width() << 'x' << video.options.height
         << " | " << video.options.fps << " FPS | " << video.codec << " | Frames " << video.frames << '\n';
    for (auto& f : video.deps.files) data << f.name << (f.present ? " OK\n" : " missing\n");
    auto stats = [&](const char* name, const Profile& p) {
        data << name << " samples " << p.count << " | Mean " << p.average() << " ms | Max " << p.peak() << " ms\n";
    };
    stats("Frame", frameProfile);
    stats("Update", updateProfile);
    data << "\nUser notes\n" << notes << '\n';
    SYSTEMTIME now{};
    GetLocalTime(&now);
    wchar_t file[92];
    swprintf_s(file, L"TRBot-report-%04d%02d%02d-%02d%02d%02d-%03d.txt", now.wYear, now.wMonth, now.wDay,
               now.wHour, now.wMinute, now.wSecond, now.wMilliseconds);
    auto folder = directory / "reports";
    Error ec;
    if (!directory.empty()) fs::create_directories(folder, ec);
    if (directory.empty() || ec || !commit(folder / file, data.str(), false)) {
        reportStatus = "Cannot save the report.";
        return false;
    }
    lastReport = folder / file;
    reportStatus = "Saved locally.";
    return true;
}

fs::path Studio::location(const Row& r) {
    return fs::path(toWide(source(r.source)->path)) / toWide(r.file());
}

bool Studio::allows(const Source& src, string const& ext) const {
    auto list = fold(src.formats);
    size_t i = 0;
    while (i < list.size()) {
        auto end = list.find(',', i);
        if (trim(list.substr(i, end - i)) == fold(ext)) return true;
        if (end == string::npos) break;
        i = end + 1;
    }
    return false;
}

void Studio::readWarps(Row& r, cps::Warps embedded) {
    r.warps.embedded=std::move(embedded);
    if (source(r.source)->temporary) return;
    auto it=warpPreferences.find(fold(utf8(location(r))));
    if (it!=warpPreferences.end() && it->second.stamp==r.stamp) r.warps.edited=it->second.points;
}

void Studio::storeWarps(Row& r) {
    if (source(r.source)->temporary) return;
    auto path=fold(utf8(location(r)));
    if (r.warps.edited) warpPreferences[path]={r.stamp,*r.warps.edited};
    else warpPreferences.erase(path);
}

void Studio::observeWarp(uint64_t tick,double factor) {
    if (phase==Recording) cps::WarpTrack::observe(takeWarps,tick,factor);
    else if (phase==Playing) {
        if (auto* r=row(loaded); r && r->warps.embedded.empty())
            cps::WarpTrack::observe(r->warps.observed,tick,factor);
    }
}

Studio::ScanResult Studio::refresh(const std::unordered_set<int>& drafts) {
    ScanResult result;
    if (phase == Recording) return result;
    const int lastId = serial;
    auto pinned = [&](const Row& r) {
        return drafts.contains(r.id) || (r.id == loaded && (phase == Playing || liveChanges));
    };
    vector<Row> current;
    std::unordered_map<string, size_t> previous;
    std::unordered_set<int> unavailable;
    for (const auto& imported : sources) {
        if (!imported.temporary) continue;
        const auto key = fold(imported.path);
        for (auto& folder : sources) {
            if (folder.temporary || fold(folder.path) != key) continue;
            for (auto& r : rows) {
                if (r.source != imported.id || !allows(folder, r.ext)) continue;
                r.source = folder.id;
                if (r.id == selected) sessionFiles = false;
            }
        }
    }
    for (size_t i = 0; i < rows.size(); ++i)
        previous[std::to_string(rows[i].source) + "/" + fold(rows[i].file())] = i;
    for (auto& s : sources) {
        if (s.temporary) continue;
        Error ec;
        fs::path folder(toWide(s.path));
        for (fs::directory_iterator it(folder, ec), end; !ec && it != end; it.increment(ec)) {
            auto path = it->path();
            auto ext = utf8(path.extension());
            if (!allows(s, ext) || !regular(path)) continue;
            auto filename = utf8(path.filename());
            auto title = utf8(path.stem());
            if (!validTitle(title)) {
                if (s.enabled) ++result.skipped;
                continue;
            }
            auto stamp = stampOf(path);
            auto found = previous.find(std::to_string(s.id) + "/" + fold(filename));
            if (found != previous.end()) {
                auto& old = rows[found->second];
                previous.erase(found);
                if (stamp == old.stamp || pinned(old)) {
                    current.push_back(std::move(old));
                    continue;
                }
            }
            auto data = loadMacro(path);
            auto* macro = std::get_if<Macro>(&data);
            if (!macro) {
                if (s.enabled) ++result.skipped;
                continue;
            }
            current.push_back({++serial, s.id, title, ext, int(macro->events.size()),
                stars.contains(fold(utf8(path))), stamp, int(macro->fps), std::move(macro->events),
                std::move(macro->slcMeta), macro->canRewrite});
            readWarps(current.back(),std::move(macro->warps));
        }
        if (ec) {
            unavailable.insert(s.id);
            if (s.enabled) ++result.unavailable;
        }
    }
    for (const auto& entry : previous) {
        auto& r = rows[entry.second];
        if (pinned(r) || unavailable.contains(r.source) || source(r.source)->temporary)
            current.push_back(std::move(r));
    }
    rows = std::move(current);
    if (loaded && !row(loaded) && phase == Idle) clearLoaded();
    filter(false);
    result.added = serial - lastId;
    result.hidden = result.added - int(std::count_if(visible.begin(), visible.end(),
        [lastId](int id) { return id > lastId; }));
    return result;
}

int Studio::attachFile(fs::path const& input) {
    if (phase == Recording) return 0;
    Error ec;
    auto path = fs::canonical(input, ec);
    if (ec || !regular(input) || !validTitle(utf8(path.stem()))) {
        message("Choose a TXT or Silicate macro.", true);
        return 0;
    }
    const auto folder = utf8(path.parent_path()), key = fold(folder);
    const auto filename = fold(utf8(path.filename())), ext = utf8(path.extension());
    int id = 0;
    for (auto& s : sources) {
        if (fold(s.path) != key) continue;
        for (auto& r : rows)
            if (r.source == s.id && fold(r.file()) == filename) return r.id;
        if (!s.temporary && allows(s, ext)) id = s.id;
        else if (s.temporary && !id) id = s.id;
    }
    auto file = loadMacro(path);
    if (auto* problem = std::get_if<string>(&file)) {
        message(*problem, true);
        return 0;
    }
    if (!id) {
        id = nextSource++;
        auto parent = utf8(path.parent_path().filename());
        sources.push_back({id, parent.empty() ? folder : parent, folder, ".txt, .slc", true, true});
    }
    auto& macro = std::get<Macro>(file);
    rows.push_back({++serial, id, utf8(path.stem()), ext, int(macro.events.size()),
        !source(id)->temporary && stars.contains(fold(utf8(path))), stampOf(path), int(macro.fps), std::move(macro.events),
        std::move(macro.slcMeta), macro.canRewrite});
    readWarps(rows.back(),std::move(macro.warps));
    return serial;
}

void Studio::openFile(fs::path const& path) {
    if (const auto id = attachFile(path); id && load(id)) reveal(id);
}

bool Studio::keepFile(int id) {
    auto* r = row(id);
    if (phase == Recording || !r || !source(r->source)->temporary || !unchanged(*r)) return false;
    const auto filename = unique(local, r->name, r->ext) + r->ext;
    const auto dest = directory / "macros" / toWide(filename);
    Error ec;
    if (!fs::copy_file(location(*r), dest, fs::copy_options::none, ec)) {
        message("Could not copy this macro to TRBot.", true);
        return false;
    }
    auto timing=r->warps;
    auto added = attachFile(dest);
    if (!added) return false;
    row(added)->warps=std::move(timing);
    storeWarps(*row(added));
    reveal(added);
    message("Saved " + filename + " in TRBot");
    return true;
}

bool Studio::unchanged(const Row& r) {
    auto path = location(r);
    if (regular(path) && stampOf(path) == r.stamp) {
        auto read = loadMacro(path);
        if (auto* m = std::get_if<Macro>(&read); m && int(m->fps) == r.rate && m->slcMeta == r.slcMeta &&
            m->canRewrite == r.canRewrite && m->events == r.recorded && m->warps == r.warps.embedded)
            return true;
    }
    message("File changed or unavailable. Save as a new macro.", true);
    return false;
}

void Studio::setStar(Row& r, bool value) {
    r.star = value;
    if (source(r.source)->temporary) return;
    auto key = fold(utf8(location(r)));
    if (value) stars.insert(key);
    else stars.erase(key);
}

bool Studio::relocate(Row& r, int src, const string& title) {
    auto* dest = source(src);
    if (!dest || dest->temporary || source(r.source)->temporary || !validTitle(title) || !allows(*dest, r.ext)) {
        message("Check the name and destination format.", true);
        return false;
    }
    if (!unchanged(r)) return false;
    auto old = location(r);
    auto path = fs::path(toWide(dest->path)) / toWide(title + r.ext);
    if (old != path && !MoveFileExW(old.c_str(), path.c_str(), MOVEFILE_COPY_ALLOWED | MOVEFILE_WRITE_THROUGH)) {
        message("Cannot move file. Check permissions and name.", true);
        return false;
    }
    if (r.star) stars.erase(fold(utf8(old)));
    r.name = title;
    r.source = src;
    r.stamp = stampOf(path);
    if (r.star) setStar(r, true);
    warpPreferences.erase(fold(utf8(old)));
    storeWarps(r);
    if (r.id == loaded) snprintf(name, sizeof name, "%s", title.c_str());
    reveal(r.id);
    return true;
}

bool Studio::removeRow(int id) {
    auto* r = row(id);
    if (!r || phase == Recording) return false;
    if (source(r->source)->temporary) {
        const int folder = r->source;
        if (loaded == id) clearLoaded();
        std::erase_if(rows, [id](auto const& entry){ return entry.id == id; });
        if (std::none_of(rows.begin(), rows.end(), [folder](const Row& item){ return item.source == folder; }))
            std::erase_if(sources, [folder](const Source& item){ return item.id == folder; });
        filter(false);
        return true;
    }
    if (!unchanged(*r)) return false;
    Error ec;
    fs::create_directories(directory / "trash", ec);
    auto path = location(*r);
    auto backup = directory / "trash" / (std::to_wstring(GetTickCount64()) + L"-" + path.filename().wstring());
    if (ec || !MoveFileExW(path.c_str(), backup.c_str(), MOVEFILE_COPY_ALLOWED | MOVEFILE_WRITE_THROUGH)) {
        message("Could not move this file to TRBot trash.", true);
        return false;
    }
    setStar(*r, false);
    warpPreferences.erase(fold(utf8(path)));
    if (loaded == id) clearLoaded();
    std::erase_if(rows, [id](auto const& entry){ return entry.id == id; });
    filter(false);
    return true;
}

bool Studio::writeFile(const fs::path& path, const vector<Event>& data, int tps, bool replace, string meta, const cps::Warps& embedded) {
    if (data.empty()) {
        message("Record at least one input before saving.", true);
        return false;
    }
    if (fold(utf8(path.extension())) == ".slc") {
        auto bytes = encodeSlc(data, tps, meta);
        if (bytes.empty() || !commit(path, bytes, replace)) {
            message("Could not save this Silicate replay.", true);
            return false;
        }
        return true;
    }
    if (tps < 1 || tps > int(maxMacroRate) || Row::hasMovement(data)) {
        message("Invalid TPS or unsupported input for TRBot TXT.", true);
        return false;
    }
    string text = std::to_string(tps) + '\n';
    text.reserve(data.size() * 14 + text.size());
    uint64_t last = 0;
    for (const auto& e : data) {
        if (e.frame < last || e.frame == UINT64_MAX) {
            message("Inputs must be ordered by frame.", true);
            return false;
        }
        char digits[24];
        auto result = std::to_chars(digits, digits + sizeof digits, e.frame);
        text.append(digits, result.ptr);
        text += e.down ? " 1 " : " 0 ";
        text += e.p2 ? "1\n" : "0\n";
        last = e.frame;
    }
    if (!embedded.empty()) {
        std::ostringstream markers;
        markers << std::setprecision(17);
        for (auto warp : embedded) markers << warp.frame << " T=" << warp.factor << '\n';
        text += markers.str();
    }
    if (!commit(path, text, replace)) {
        message("Save failed. Check the name and folder permissions.", true);
        return false;
    }
    return true;
}

int Studio::saveNew(int folder, string title, string ext, const vector<Event>& data, int tps, string meta) {
    if (!source(folder) || source(folder)->temporary) {
        message("Choose a permanent macro folder.", true);
        return 0;
    }
    if (!validTitle(title)) {
        message("Enter a valid macro name.", true);
        return 0;
    }
    auto path = fs::path(toWide(source(folder)->path)) / toWide(title + ext);
    if (!writeFile(path, data, tps, false, meta)) return 0;
    int id = ++serial;
    Row added{id, folder, title, ext, int(data.size()), false, stampOf(path), tps, data};
    if (fold(ext) == ".slc") added.slcMeta = slcMetadata(tps, meta);
    rows.push_back(std::move(added));
    reveal(id);
    return id;
}

bool Studio::updateMacro(Row& r, const vector<Event>& data, int tps) {
    if (!canUpdate(r, tps)) {
        message("Original protected. Save a new TRBot TXT instead.", true);
        return false;
    }
    if (!unchanged(r) || !writeFile(location(r), data, tps, true, r.slcMeta, r.warps.embedded)) return false;
    r.recorded = data;
    r.movement = Row::hasMovement(data);
    r.count = int(data.size());
    r.rate = tps;
    if (r.silicate()) r.slcMeta = slcMetadata(tps, r.slcMeta);
    r.stamp = stampOf(location(r));
    if (phase==Recording) {
        r.warps.observed.clear();
        if (!takeWarps.empty()) r.warps.edited=takeWarps;
        else if (!fromCursor) r.warps.edited.reset();
    }
    storeWarps(r);
    if (r.id == loaded) {
        liveChanges = false;
        if (phase == Recording) {
            events = r.recorded;
            stop();
        } else replacePlayback(r.recorded);
    }
    reveal(r.id);
    return true;
}

bool Studio::load(int id, bool announce) {
    auto r = row(id);
    if (!r || phase == Recording) return false;
    if (!unchanged(*r)) return false;
    if (liveChanges && loaded && loaded != id) bookmarks.invalidate(loaded);
    stop();
    overwrite = false;
    liveChanges = liveChanges && loaded == id;
    loaded = selected = id;
    rate = r->rate;
    if (!liveChanges) events = r->recorded;
    snprintf(name, sizeof name, "%s", r->name.c_str());
    if (announce) message("Loaded " + r->file());
    return true;
}

bool Studio::saveCopy(string title, const vector<Event>& data, int tps, string ext, string meta, bool activate, cps::WarpTrack warps) {
    const bool jumpsOnly = fold(ext) == ".txt" && Row::hasMovement(data);
    vector<Event> jumps;
    if (jumpsOnly) {
        for (auto& event : data) if (event.button == 1) jumps.push_back(event);
        if (jumps.empty()) {
            message("No jumps to convert. The original is unchanged.", true);
            return false;
        }
    }
    auto id = saveNew(local, unique(local, title, ext), ext, jumpsOnly ? jumps : data, tps, meta);
    if (!id) return false;
    if (warps.edited || !warps.active().empty()) {
        auto& copy=*row(id);
        copy.warps.edited=warps.active();
        storeWarps(copy);
    }
    if (activate) {
        stop();
        if (!load(id, false)) return false;
    }
    message((jumpsOnly ? "Saved jumps only in " : "Saved ") + row(id)->file());
    return true;
}

bool Studio::convertMacro(int id, string title, const string& ext) {
    auto* original = row(id);
    if (phase == Recording || !original || (ext != ".txt" && ext != ".slc")) {
        message("This conversion is unavailable.", true);
        return false;
    }
    if (!validTitle(title)) {
        message("Enter a valid file name.", true);
        return false;
    }
    if (hasName(local, title + ext)) {
        message("This file name is already in use.", true);
        return false;
    }
    if (!unchanged(*original)) return false;
    return saveCopy(title, original->recorded, original->rate, ext, original->slcMeta, false, original->warps);
}

bool Studio::begin(RecordMode mode, Tracks target) {
    if (recovering || phase == Recording) return false;
    auto original = row(loaded);
    const bool sameName = original && original->name == name;
    overwrite = overwrite && sameName && !original->imported() && original->canOverwriteAt(rate) && mode != Append;
    if (original && original->imported()) takeExtension = copyExtension(*original);
    else takeExtension = (!sameName && fold(name).ends_with(".slc")) ||
                         (rate > 10000 && (!original || original->rate <= 10000)) ? ".slc" : ".txt";
    auto title = sameName ? original->name : cleanName(name);
    if (!name[0]) title = "Untitled";
    if (!validTitle(title)) {
        message("Enter a valid macro name.", true);
        return false;
    }
    renamedTake = original && !sameName;
    snprintf(name, sizeof name, "%s", title.c_str());
    fromCursor = mode != Fresh;
    fromPlayback = mode == FromHere && phase == Playing;
    pausedAtStart = fromPlayback && paused;
    paused = pausedAtStart;
    tracks = mode == FromHere ? target : Both;
    recordStart = mode == FromHere ? frame() : 0;
    if (mode == Append && !events.empty()) recordStart = events.back().frame + 1;
    previewIndex.invalidate();
    take.clear();
    takeWarps.clear();
    if (fromPlayback && original) {
        for (auto w:original->warps.active()) {
            if (w.frame>=recordStart) break;
            takeWarps.push_back(w);
        }
    }
    if (fromCursor)
        for (const auto& e : events)
            if (e.frame < recordStart || e.button != 1 || !writes(e.p2)) take.push_back(e);
    time = double(recordStart) / rate;
    furthestFrame = recordStart;
    if (mode != FromHere) home();
    phase = Recording;
    readInputs(true);
    until = 0;
    if (fromPlayback) changedInputs();
    else launch(recordStart);
    return true;
}

void Studio::cancel() {
    bool resume = fromPlayback && !stopAfterDeath, wasPaused = pausedAtStart;
    auto cut = recordStart;
    bool restore = fromCursor;
    take.clear();
    stop();
    if (restore) seek(cut);
    if (resume) {
        phase = Playing;
        paused = wasPaused;
        launch(cut);
    }
    if (auto r = row(loaded)) snprintf(name, sizeof name, "%s", r->name.c_str());
}

bool Studio::save() {
    if (phase != Recording) return false;
    auto data = take;
    for (int p : {0, 1}) {
        if (!writes(p) || !held[p]) continue;
        auto t = std::max(frame(), recordStart);
        auto at = std::upper_bound(data.begin(), data.end(), t, [](uint64_t f, const Event& e) { return f < e.frame; });
        data.insert(at, {t, false, bool(p)});
    }
    auto original = row(loaded);
    if (original && replacesOriginal(*original)) {
        if (!updateMacro(*original, data, rate)) return false;
        message("Updated " + original->file());
    } else {
        auto ext = original && original->imported() ? copyExtension(*original) : takeExtension;
        cps::WarpTrack timing;
        if (fromCursor && original) timing=original->warps;
        if (!takeWarps.empty()) timing.edited=takeWarps;
        int start = original && fold(original->name) == fold(name) && fold(original->ext) == fold(ext) ? 2 : 1;
        if (!saveCopy(unique(local, name, ext, start), data, rate, ext, original ? original->slcMeta : string{},true,std::move(timing)))
            return false;
    }
    take.clear();
    return true;
}
}
