#include "../src/ui/studio.hpp"
#include "../src/playback/timeline.hpp"
#include "../src/playback/playback_clock.hpp"
#include "../src/playback/frame_history.hpp"
#include <cstdlib>
#include <fstream>
#include <iostream>

using namespace trbot;
using namespace trbot::ui;
namespace trbot { struct BookmarkState {}; }

static void check(bool valid, const char* text) {
    if (!valid) {
        std::cerr << "FAIL " << text << '\n';
        std::exit(1);
    }
}

static void checkConversions(const fs::path& input, const fs::path& scratch) {
    size_t pairs = 0, jumps = 0, movementOnly = 0, skipped = 0;
    for (auto& f : fs::directory_iterator(input)) {
        if (fold(utf8(f.path().extension())) != ".slc" || !f.is_regular_file()) continue;
        auto result = loadMacro(f.path());
        auto* macro = std::get_if<Macro>(&result);
        if (!macro) { ++skipped; continue; }
        auto work = scratch / std::to_string(pairs + movementOnly);
        Studio test;
        test.initialize(work);
        auto src = work / "macros" / "Source.slc";
        fs::copy_file(f.path(), src);
        check(test.refresh().added == 1, "read copied SLC");
        std::erase_if(macro->events, [](auto& e) { return e.button != 1; });
        if (macro->events.empty()) {
            check(!test.convertMacro(test.selected, "Jump", ".txt") && test.rows.size() == 1, "skip movement only");
            ++movementOnly;
            continue;
        }
        check(test.convertMacro(test.selected, "Jump", ".txt"), "convert SLC corpus");
        check(test.convertMacro(test.selected, "Return", ".slc"), "convert TXT corpus");
        for (auto file : {"Jump.txt", "Return.slc"}) {
            auto roundTrip = std::get<Macro>(loadMacro(src.parent_path() / file));
            check(roundTrip.events == macro->events && roundTrip.fps == macro->fps, "TPS and exact jump order");
        }
        ++pairs;
        jumps += macro->events.size();
    }
    std::cout << "SLC -> TXT -> SLC passed for " << pairs << " files, " << jumps << " jump edges, "
              << movementOnly << " without jumps, " << skipped << " invalid/empty\n";
}

static void checkHitboxes(const fs::path& dir) {
    fs::create_directory(dir);
    std::ofstream(dir / "studio.ini") << "hitboxes 1 1 1 0\nframeKeys 86 67 66\n";
    Studio previous;
    previous.initialize(dir, false);
    check(previous.compactMenu && previous.hitboxes.enabled && previous.hitboxes.trail && !previous.hitboxes.triggers &&
          !previous.hitboxes.rotated && previous.hitboxes.length == 60, "previous preferences, upright by default");
    std::ofstream(dir / "studio.ini") << "hitboxes 1 0 1 0 1 1 0 2000\nframeKeys 86 69 66\n";
    Studio limited;
    limited.initialize(dir, false);
    check(limited.hitboxes.length == HitboxOptions::maxLength && limited.hitboxes.rotated &&
          limited.hitboxes.triggers && limited.frameKeys.codes[1] == 'E',
          "bounded trail length and following preferences");
    std::ofstream(dir / "studio.ini") << "hitboxes 1 1 1 0 1 0 1 45 1 2.5 1\ntrajectory 1 0 0 12 -1\n";
    Studio migrated;
    migrated.initialize(dir, false);
    check(migrated.hitboxes.length == 45 && migrated.hitboxes.inEditor && migrated.hitboxes.physics &&
          migrated.hitboxes.lineWidth == 2.5f, "ignore retired setting without shifting trail options");
    migrated.persist();
    Studio reloaded;
    reloaded.initialize(dir, false);
    check(reloaded.hitboxes == migrated.hitboxes, "save migrated hitbox settings");
    check(reloaded.trajectory.enabled && reloaded.trajectory.hold && reloaded.trajectory.release &&
          reloaded.trajectory.seconds == TrajectoryOptions::maxSeconds &&
          reloaded.trajectory.lineWidth == TrajectoryOptions::minWidth, "bounded trajectory preferences");
    reloaded.resetSettings(Studio::ResetScope::Visuals);
    check(reloaded.trajectory == TrajectoryOptions{} && reloaded.hitboxes == HitboxOptions{}, "reset both overlays");
    PlayerBox box{20, 10, 8, 4, 90};
    auto axis = box.corners(false), turned = box.corners(true);
    check(axis[0].x == 16 && axis[0].y == 8 &&
          std::abs(turned[0].x - 18) < .001f && std::abs(turned[0].y - 14) < .001f,
          "rotate around the player center only when enabled");
    HitboxTrail trail;
    for (int i = 0; i < 10; ++i) trail.observe({double(i), {box, box}}, 3);
    check(trail.samples.size() == 4 && trail.samples.front().time == 6, "three previous frames");
    trail.observe({9., {box, {}}}, 3);
    check(trail.samples.size() == 4 && !trail.samples.back().players[1].valid() &&
          trail.samples.front().players[1].valid(), "repaint and dual transition");
    trail.observe({7., {box, {}}}, 3);
    check(trail.samples.size() == 2 && trail.samples.back().time == 7, "discard future boxes on rewind");
    trail.observe({8.,{box,{}},1},3,true);
    trail.observe({8.,{box,{}},2},3,true);
    check(trail.samples.size()==2 && trail.samples.front().time==8,"two ticks within one display interval");
    trail.observe({8.,{box,{}},2},3,true);
    check(trail.samples.size()==2,"duplicate tick ignored");
    trail.observe({9.,{box,{}}},3);
    check(trail.samples.size()==1,"sampling change clears old units");
}

static void checkSessionFiles(const fs::path& dir) {
    const auto a = dir / "alpha";
    const auto b = dir / "бета";
    const auto library = dir / "library";
    fs::create_directories(a);
    fs::create_directories(b);
    const auto first = a / "Shared.slc", other = b / "Shared.slc";
    vector<Event> input{{4,true,false},{7,false,false},{15,true,true},{16,false,true}};
    auto metadata = slcMetadata(240);
    metadata[33] = 98;
    const auto bytes = encodeSlc(input, 240, metadata);
    std::ofstream(first, std::ios::binary) << bytes;
    std::ofstream(other, std::ios::binary) << encodeSlc(input, 360, {});
    std::ofstream(b / "Unselected.txt") << "240\n1 1 0\n";
    std::ofstream(a / "Broken.txt") << "invalid file\n";
    auto fileBytes = [](const fs::path& path) {
        std::ifstream in(path, std::ios::binary);
        return string(std::istreambuf_iterator<char>(in), {});
    };
    Studio s;
    s.initialize(library);
    const int id1 = s.attachFile(first), id2 = s.attachFile(other);
    check(id1 && id2 && id1 != id2 && s.attachFile(a / "." / "Shared.slc") == id1 &&
          !s.attachFile(a / "Broken.txt") && s.rows.size() == 2, "deduplicate by full path, validate inputs");
    s.openFile(other);
    check(s.sessionFiles && s.loaded == id2 && s.rate == 360 && s.visible.size() == 2,
          "Ctrl+O reuses the requested session entry");
    s.setStar(*s.row(id2), true);
    s.persist();
    check(s.stars.empty() && fileBytes(library / "studio.ini").find("shared.slc") == string::npos,
          "manual files and stars do not persist");
    check(!s.refresh().added && s.rows.size() == 2 && s.visible.size() == 2,
          "do not scan other files in a temporary folder");
    check(!s.relocate(*s.row(id2), Studio::local, "Moved") && fs::exists(other), "do not move a session file");
    check(s.keepFile(id1) && !s.sessionFiles && s.loaded == id2 &&
          fileBytes(library / "macros" / "Shared.slc") == bytes, "byte-exact session copy with SLC metadata");
    check(s.keepFile(id2) && s.row(s.selected)->file() == "Shared (2).slc" &&
          fileBytes(library / "macros" / "Shared.slc") == bytes, "copies never overwrite an existing name");
    s.showFiles(true);
    check(s.convertMacro(id2, "Converted", ".txt") && !s.sessionFiles && s.visible.size() == 3 &&
          s.row(s.selected)->recorded == input, "converted macro is permanent");
    s.persist();
    Studio restarted;
    restarted.initialize(library);
    check(restarted.sources.size() == 1 && restarted.rows.size() == 3 && !restarted.sessionFiles,
          "manual folders are not scanned on restart");
    s.showFiles(true);
    s.sources.push_back({s.nextSource++, "Registered", utf8(b), ".slc"});
    s.refresh();
    check(s.loaded == id2 && !s.source(s.row(id2)->source)->temporary && s.visible.size() == 4 &&
          s.rows.size() == 5 && s.attachFile(other) == id2, "register same folder without duplicate rows");
    s.showFiles(true);
    check(s.visible.size() == 1 && s.visible.front() == id1 && s.removeRow(id1) &&
          fs::exists(first) && s.visible.empty(), "detach a file without deleting it");
}

static void checkWarpTracking(const fs::path& dir) {
    Studio s;
    s.initialize(dir);
    auto src=dir/"macros"/"Level.txt";
    std::ofstream(src) << "240\n0 1 0\n30 0 0\n5 T=2\n25 T=1\n";
    check(s.refresh().added==1 && s.load(s.selected),"annotated TXT loads");
    auto& file=*s.row(s.loaded);
    const cps::Warps imported{{5,2},{25,1}};
    check(file.warps.active()==imported,"load embedded timing");
    s.play();
    s.observeWarp(5,1.1);
    check(file.warps.active()==imported,"file markers override automatic observations");
    s.stop();
    file.warps.edited=cps::Warps{{10,1.5}};
    s.storeWarps(file);
    auto events=s.events;
    events.back().frame=40;
    check(s.updateMacro(file,events,240),"save annotation-preserving edit");
    check(std::get<Macro>(loadMacro(src)).warps==imported && file.warps.active()==cps::Warps{{10,1.5}},
          "manual overrides do not replace embedded timing in the source");
    check(s.relocate(file,s.local,"Edited"),"rename annotated macro");
    s.persist();
    Studio checked;
    checked.initialize(dir);
    check(checked.row(checked.selected)->warps.active()==cps::Warps{{10,1.5}},"manual markers follow rename");
    auto id=s.saveNew(s.local,"No markers",".txt",events,240);
    check(id && s.load(id),"unannotated macro");
    s.play();
    s.observeWarp(0,1.); s.observeWarp(5,2.); s.observeWarp(7,2.); s.observeWarp(25,1.);
    check(s.row(id)->warps.active()==imported,"automatic timewarps store changes only");
    s.time=20./240;
    check(s.begin(Studio::FromHere) && s.takeWarps==cps::Warps{{5,2}},"punch-in preserves earlier timewarps");
    s.cancel();
    s.stop();
    check(s.begin() && s.recordAt(0,0,true) && s.recordAt(40,0,false),"fresh recording");
    s.observeWarp(10,1.5); s.observeWarp(32,1.);
    s.resumeAt(31,true);
    s.observeWarp(31,1.5); s.observeWarp(35,1.);
    check(s.takeWarps==cps::Warps{{10,1.5},{35,1.}},"discard stale markers after retry");
    check(s.save() && s.row(s.loaded)->warps.active()==cps::Warps{{10,1.5},{35,1.}},
          "recorded timewarps follow the new file");
}

static void checkBookmarks(const fs::path& dir) {
    Studio p;
    p.initialize(dir);
    p.bookmarks.level = "level A";
    auto& list = p.bookmarks;
    auto manual = list.save(p.bookmarkKey(),22,9.f,std::make_shared<BookmarkState>());
    check(p.canBookmark() && p.jumpToBookmark(manual), "manual testing supports level-local snapshots");
    p.request = Studio::NonePending;
    const vector<Event> data{{5,true,false}, {865,false,false}, {866,true,true}, {1300,false,true}};
    auto id = p.saveNew(Studio::local,"Replay",".txt",data,240);
    check(id && p.load(id) && !p.canBookmark() && !p.jumpToBookmark(manual), "manual and replay scopes");
    const auto path = p.location(*p.row(id));
    p.play();
    p.request = Studio::NonePending;
    p.publishFrame(800,true,false);
    p.paused = true;
    const auto key = p.bookmarkKey();
    auto first = list.save(key,800,33.f,std::make_shared<BookmarkState>());
    auto second = list.save(key,30,1.f,std::make_shared<BookmarkState>());
    check(list.save(key,800,33.f,std::make_shared<BookmarkState>()) == first && list.entries.size()==3 &&
          list.entries[1].id == second && p.canBookmark(), "replace a duplicate and sort by frame");
    p.video.phase = video::Phase::Rendering;
    check(!p.canBookmark() && !p.jumpToBookmark(first), "bookmarks cannot affect export");
    p.video.phase = video::Phase::Idle;
    p.phase = Studio::Recording;
    check(!p.canBookmark() && !p.jumpToBookmark(first), "bookmarks cannot edit a take");
    p.phase = Studio::Playing;
    p.stop();
    check(p.request == Studio::StopRun && !p.jumpToBookmark(first), "finish stopping before a bookmark jump");
    p.request = Studio::NonePending;
    check(p.jumpToBookmark(first), "restore after stopping playback");
    p.request = Studio::NonePending;
    std::weak_ptr<const BookmarkState> state = list.find(first)->state;
    list.leaveLevel();
    check(state.expired() && !list.find(manual) && list.find(first) && !list.find(first)->state,
          "unload native references and retain replay positions");
    list.level = "level B";
    check(!p.jumpToBookmark(first), "different level cannot reuse marker");
    list.level = "level A";
    list.practice = true;
    check(!p.jumpToBookmark(first), "separate practice and normal mode");
    list.practice = false;
    check(p.jumpToBookmark(first), "re-entered level can rebuild a snapshot");
    p.request = Studio::NonePending;
    list.remove(first);
    check(!list.find(first) && !list.selected && p.events == data, "delete marker alone");
    p.persist();
    Studio again;
    again.initialize(dir);
    check(again.bookmarks.entries.empty() && std::get<Macro>(loadMacro(path)).events == data,
          "session-only bookmarks, unchanged replay file");
}

static void checkPlaybackSeek() {
    Studio p;
    p.events = {{5,true,false}, {865,false,false}, {866,true,true}, {1300,false,true}};
    p.play();
    p.seek(10);
    check(p.request == Studio::StartRun && p.destination == 10, "new playback still needs an attempt");
    p.request = Studio::NonePending;
    p.publishFrame(800,true,false);
    p.seek(800);
    check(p.request == Studio::NonePending && !p.waiting, "same-frame click leaves the replay alone");
    p.paused = true;
    p.frameAdvance = true;
    p.pendingSteps = 2;
    p.seek(1000);
    check(p.request == Studio::Seek && p.recovering && p.waiting && p.playheadFrame() == 800 &&
          p.recoveryPercent() == 0 && p.held[0] && !p.held[1] && !p.pendingSteps,
          "seek from live playhead preserves actual holds and clears old step requests");
    p.seek(1100);
    check(p.request == Studio::Seek && p.playheadFrame() == 800 && p.destination == 1100,
          "multiple clicks before the next game update keep the live origin");
    p.request = Studio::NonePending;
    p.startRecovery(800);
    check(!p.publishFrame(875,false,true) && p.recoveryPercent() == 25,
          "seek progress is relative to the selected interval");
    p.seek(950);
    check(p.request == Studio::NonePending && p.playheadFrame() == 875 && p.recoveryPercent() == 50,
          "dragging the goal closer but still ahead keeps progress");
    check(p.publishFrame(950,false,true) && p.frame() == 950 && !p.waiting && !p.recovering &&
          p.paused && p.frameAdvance && !p.held[0] && p.held[1], "finish at the paused target");
    p.seek(1200);
    p.replacePlayback({{2,true,false},{1250,false,false}});
    check(p.request == Studio::StartRun, "a pending seek cannot reuse a replaced input stream");
    p.stop();
    p.seek(450);
    p.play();
    check(p.request == Studio::StartRun && p.destination == 450, "stop and play create a new run");
}

int main(int argc, char** argv) {
    checkPlaybackSeek();
    auto root = fs::temp_directory_path() / ("TRBot-Studio-" + std::to_string(GetCurrentProcessId()));
    check(fs::create_directory(root), "test directory");
    checkBookmarks(root / "bookmark-tests");
    checkHitboxes(root / "hitbox-tests");
    checkWarpTracking(root / "cps-tests");
    checkSessionFiles(root / "session-tests");
    Studio s;
    s.initialize(root);
    check(s.rows.empty() && s.loaded == 0, "no samples");
    check(!s.pressFrameKey('C', 0.) && s.pressFrameKey('V', 0.) && s.frameAdvance, "toggle V");
    check(s.pressFrameKey('C', 1.) && s.pendingSteps == 1, "C requests one frame");
    s.repeatFrameKey(1.21);
    check(s.pendingSteps == 1, "key hold delay");
    s.repeatFrameKey(1.31);
    check(s.pendingSteps == 2, "step repeat");
    s.time = 10. / s.rate;
    check(s.pressFrameKey('B', 2.) && s.request == Studio::Rewind && s.destination == 9 &&
          !s.pendingSteps, "B requests one rewind");
    check(s.pressFrameKey('V', 3.) && !s.frameAdvance && !s.stepKey && s.request == Studio::NonePending,
          "V releases step mode");
    s.toggleFrameAdvance();
    s.pressFrameKey('C', 4.);
    s.leaveLevel();
    check(s.frame() == 0 && !s.pendingSteps && !s.stepKey && s.frameAdvance,
          "exit clears manual step count and pending input, preserving the toggle");
    s.events.push_back({10, false, true});
    s.time = 3. / s.rate;
    s.pressFrameKey('V', 5.);
    s.leaveLevel();
    check(s.frame() == 3 && !s.frameAdvance, "exit keeps a loaded macro's preview position");
    s.events.clear();
    s.time = 0;
    s.rate = 120;
    strcpy_s(s.name, "Дуэт");
    check(s.begin(), "fresh");
    s.request = Studio::NonePending;
    check(!s.save() && s.phase == Studio::Recording && s.rows.empty(), "empty take stays in memory");
    s.recordAt(10, 0, true);
    s.recordAt(12, 1, true);
    s.recordAt(20, 0, false);
    s.recordAt(20, 0, true);
    s.recordAt(23, 1, false);
    s.time = 25. / s.rate;
    check(s.save(), "save recording");
    auto original = s.loaded;
    auto first = s.events;
    auto originalPath = s.location(*s.row(original));
    auto fromDisk = [&](fs::path const& path) { return std::get<Macro>(loadMacro(path)); };
    check(fromDisk(originalPath).events == first && first.size() == 6 &&
        first.back() == Event{25, false, false} && fromDisk(originalPath).fps == 120,
        "roundtrip including same tick and closing release");
    s.setStar(*s.row(original), true);
    s.theme = 3;
    s.persist();

    s.seek(16);
    s.play();
    s.request = Studio::NonePending;
    s.startRecovery(0);
    check(s.recovering && s.playheadFrame() == 0 && s.frame() == 16 && s.destination == 16,
          "keep the target separate from the cursor");
    check(!s.publishFrame(9,false,false) && s.playheadFrame() == 9 && s.waiting &&
          s.held[0] && s.held[1] && !s.begin(Studio::FromHere), "partial seek keeps the original cut intact");
    s.seek(22);
    check(s.request == Studio::NonePending && s.destination == 22 && s.playheadFrame() == 9,
          "a moving target still ahead reuses simulated steps");
    s.seek(6);
    check(s.request == Studio::Seek && s.destination == 6 && !s.recovering,
          "a target behind the player requires the engine to restore an earlier position");
    s.seek(16);
    s.request = Studio::NonePending;
    s.startRecovery(5);
    check(s.playheadFrame() == 5 && s.publishFrame(16,true,true) &&
          !s.waiting && !s.recovering && s.playheadFrame() == 16, "reach goal from checkpoint");
    s.paused = true;
    check(s.begin(Studio::FromHere, Studio::P1) && s.request == Studio::ChangeInputs &&
          s.paused && s.recordStart == 16 && s.held[0] && s.held[1], "punch in without restart");
    check(!s.recordAt(16, 1, false), "other player protected");
    s.recordAt(16, 0, false);
    s.recordAt(18, 0, true);
    s.recordAt(19, 0, false);
    check(s.take == vector<Event>{{10,true,false},{12,true,true},{16,false,false},
        {18,true,false},{19,false,false},{23,false,true}}, "other player plays through");
    s.time = 20. / s.rate;
    s.furthestFrame = 20;
    s.frameAdvance = true;
    s.savedStates = 2;
    s.step(-10);
    check(s.request == Studio::Rewind && s.destination == 18 && s.frame() == 20 && s.take.size() == 6,
          "backstep does not cut the recording before restore");
    s.resumeAt(s.destination, false);
    check(s.frame() == 18 && s.destination == 18 && s.take.back() == Event{23,false,true} &&
          s.take.size() == 4, "rewind cuts only armed player");
    s.cancel();
    check(s.paused && s.phase == Studio::Playing && s.frame() == 16 && s.events == first, "cancel restores");
    s.request = Studio::NonePending;
    check(s.begin(Studio::FromHere, Studio::P2), "punch P2");
    s.recordAt(16, 1, false);
    s.time = 17. / s.rate;
    check(s.save() && s.loaded != original && s.row(s.loaded)->name == "Дуэт (2)", "versioning");
    check(fromDisk(originalPath).events == first && s.events[2] == Event{16,false,true} &&
        s.events.back() == first.back(), "P1 retained and original intact");

    check(s.load(original), "reload");
    s.overwrite = true;
    s.seek(12);
    check(s.begin(Studio::FromHere), "both");
    s.recordAt(12,0,false);
    s.time = 13. / s.rate;
    check(s.save() && s.loaded == original && s.row(original)->star && s.events.size() == 2,
          "replace current, keep favorite");
    auto edited = s.events;
    edited[0].p2 = true;
    s.liveChanges = true;
    s.replacePlayback(edited);
    check(fromDisk(originalPath).events != edited && s.events == edited, "live changes isolated");
    check(s.updateMacro(*s.row(original), edited, 120) && fromDisk(originalPath).events == edited, "commit");
    check(s.saveCopy("Дуэт", edited, 120) && s.row(s.loaded)->name == "Дуэт (3)", "save as new");

    Timeline sync;
    sync.restore({120,first}, 20);
    check(sync.held[0] && sync.held[1] && sync.cursor == 2, "holds restored strictly before cut");
    int n = 0;
    check(sync.advance({120,first}, 20, [&](const Event&){ ++n; }) && n == 2, "deliver cut edges once");
    check(s.relocate(*s.row(s.loaded), Studio::local, "Rename"), "rename");
    auto renamed = s.location(*s.row(s.loaded));
    check(fs::exists(renamed), "renamed on disk");
    check(s.removeRow(s.loaded) && !fs::exists(renamed) && !fs::is_empty(root / "trash"), "trash");
    check(!s.saveNew(Studio::local, "../test", ".txt", first, 120), "invalid filename");
    std::ofstream(root / "macros" / "note.txt") << "hello";
    Studio checkAgain;
    checkAgain.initialize(root);
    check(checkAgain.theme == 3 && checkAgain.rows.size() == 2, "only valid TXT macros after restart");
    for (auto& r : checkAgain.rows)
        if (checkAgain.location(r) == originalPath) check(r.star, "persistent favorite");
    auto before = fromDisk(originalPath);
    check(s.load(original), "load saved");
    std::ofstream(originalPath) << "240\n32 1 0\n";
    check(!s.updateMacro(*s.row(original), before.events, 120) && fromDisk(originalPath).fps == 240,
          "do not clobber external changes");

    Studio library;
    auto dir = root / "rescan";
    library.initialize(dir);
    auto firstFile = dir / "macros" / "Original.txt";
    auto secondFile = dir / "macros" / "New.2.2.txt";
    std::ofstream(firstFile) << "240\n10 1 0\n";
    check(library.refresh().added == 1 && library.visible.size() == 1, "find external file");
    const auto selected = library.selected;
    check(library.load(selected), "load external file");
    strcpy_s(library.search, "original");
    library.filter();
    std::ofstream(secondFile) << "3333\n273 1 0\n273 0 0\n";
    auto scan = library.refresh();
    check(scan.added == 1 && scan.hidden == 1 && library.rows.size() == 2 &&
          library.visible.size() == 1 && library.selected == selected && library.loaded == selected,
          "refresh preserves selection, loaded macro and filter");
    library.search[0] = 0;
    check(!library.refresh().added && library.visible.size() == 2, "repeat scan without duplicates");
    fs::remove(firstFile);
    check(!library.refresh({selected}).added && library.row(selected) && library.loaded == selected,
          "draft survives missing original");
    library.play();
    library.refresh();
    check(library.phase == Studio::Playing && library.row(selected), "rescan keeps playback intact");
    library.stop();
    library.refresh();
    check(!library.loaded && library.rows.size() == 1 && library.rows.front().rate == 3333,
          "deleted files disappear when no longer active");
    std::ofstream(firstFile) << "not a macro\n";
    check(library.refresh().skipped == 1 && library.rows.size() == 1, "report invalid files");
    check(library.begin(), "start recording during scan test");
    std::ofstream(firstFile) << "1038\n64 1 1\n";
    check(!library.refresh().added && library.rows.size() == 1, "no rescan during a take");
    library.cancel();
    check(library.refresh().added == 1 && library.rows.size() == 2, "rescan after a take");
    const vector<Event> silicate{{10,true,false},{14,true,true},{16,false,true},
                                 {16,true,false,2},{19,false,false,2},{21,false,false}};
    int sid = library.saveNew(Studio::local, "Practice", ".slc", silicate, 52860);
    check(sid && library.load(sid) && library.events == silicate && library.rate == 52860 &&
          library.row(sid)->movement, "SLC high TPS and directional events");
    auto silicatePath = library.location(*library.row(sid));
    check(library.row(sid)->silicate() && !library.refresh().added, "SLC found during refresh");
    check(!library.replaceImports && !library.canUpdate(*library.row(sid), library.rate) &&
          !library.updateMacro(*library.row(sid), first, 720), "import overwrite is opt-in in editor too");
    library.seek(13);
    check(library.begin(Studio::FromHere, Studio::P1), "take over from SLC");
    library.recordAt(15, 0, false);
    library.recordAt(20, 0, true);
    library.recordAt(25, 0, false);
    library.furthestFrame = 26;
    library.retryPending = true;
    library.pendingSteps = 3;
    library.resumeAt(15, true);
    check(library.held[0] && library.held[1] && library.frame() == 15 && !library.pendingSteps &&
          !library.retryPending && library.furthestFrame == 15 &&
          library.take == vector<Event>{silicate[0], silicate[1], silicate[2], silicate[3], silicate[4]},
          "practice rollback restores prior holds, directions, and other lane");
    check(library.recordAt(15, 0, false) && !library.recordAt(15, 0, false), "one release after checkpoint");
    library.resumeAt(0, true);
    check(library.phase == Studio::Recording && library.frame() == 0 && !library.held[0] && !library.held[1] &&
          !library.recordAt(12, 0, true) && library.take.size() == 5, "restart preserves pre-roll and P2");
    library.resumeAt(13, true);
    check(library.recordAt(13,0,false) && library.save() && library.loaded != sid &&
          library.row(library.loaded)->file() == "Practice.txt" && library.rate == 52860 &&
          library.events == vector<Event>{silicate[0],{13,false,false},silicate[1],silicate[2]} &&
          fromDisk(silicatePath).events == silicate, "SLC punch-in creates a jump-only TXT with intact source");
    library.replaceImports = true;
    check(library.load(sid) && library.updateMacro(*library.row(sid), first, 720) &&
          fromDisk(silicatePath).fps == 720 && library.load(sid), "SLC rewrite is valid and reloadable");
    library.begin();
    library.recordAt(0,0,true);
    library.recordAt(9,1,true);
    library.resumeAt(0,true);
    check(library.take.empty() && library.phase == Studio::Recording, "auto-retry on both lanes");
    library.cancel();
    library.openFile(firstFile);
    check(library.row(library.loaded) && !library.row(library.loaded)->silicate(), "open TXT for high TPS");
    library.overwrite = true;
    library.changeRate(52860);
    check(!library.overwrite && library.begin() && library.takeExtension == ".slc", "no high TPS TXT overwrite");
    library.recordAt(1,0,true);
    library.recordAt(8,0,false);
    check(library.save() && fromDisk(firstFile).fps == 1038 && library.row(library.loaded)->silicate() &&
          fromDisk(library.location(*library.row(library.loaded))).fps == 52860, "high TPS saves as SLC");
    library.play();
    check(library.begin(Studio::FromHere), "record while playing");
    library.stopAfterDeath = true;
    library.cancel();
    check(library.phase == Studio::Idle && !library.waiting, "cancel after level exit cannot arm the next level");
    library.clearLoaded();
    library.changeRate(240);
    strcpy_s(library.name, "Take.slc");
    check(library.begin() && library.recordAt(2,1,true) && library.recordAt(3,1,false) &&
          library.save() && library.row(library.loaded)->file() == "Take.slc", "explicit SLC name");

    Studio imports;
    const auto files = root / "foreign";
    fs::create_directories(files);
    auto other = files / "Track.SLC";
    auto metadata = slcMetadata(638115);
    metadata[10] = 76;
    metadata[33] = 91;
    const vector<Event> foreign{{0,true,true},{0,false,true},{1,true,false},{4,false,false}};
    auto content = encodeSlc(foreign, 638115, metadata);
    std::ofstream(other, std::ios::binary) << content;
    auto readBytes = [](const fs::path& path) {
        std::ifstream input(path, std::ios::binary);
        return string(std::istreambuf_iterator<char>(input), {});
    };
    auto workspace = root / "imports";
    imports.initialize(workspace);
    imports.openFile(other);
    const auto ref = imports.loaded;
    check(ref && imports.row(ref)->imported() && imports.row(ref)->source != Studio::local, "open external SLC");
    imports.overwrite = true;
    check(imports.begin(Studio::Append) && !imports.replacesOriginal(*imports.row(ref)) &&
          imports.recordAt(6,0,true) && imports.recordAt(7,0,false) && imports.save(), "protected append");
    const auto output = workspace / "macros";
    auto txt = output / "Track.txt";
    check(readBytes(other) == content && readBytes(txt) == "638115\n0 1 1\n0 0 1\n1 1 0\n4 0 0\n6 1 0\n7 0 0\n",
          "plain TXT, full TPS, ordered P1/P2 and intact original");
    check(imports.load(ref) && imports.begin() && imports.recordAt(0,0,true) && imports.recordAt(3,0,false) &&
          imports.save() && imports.row(imports.loaded)->file() == "Track (2).txt" && readBytes(other) == content,
          "fresh recording with a collision keeps both originals");
    const auto nativeId = imports.loaded;
    imports.replaceImports = true;
    imports.allowClicks = true;
    imports.compactMenu = false;
    imports.persist();
    Studio next;
    next.initialize(workspace);
    check(next.replaceImports && !next.compactMenu && next.allowClicks, "playback and size preferences persist");
    next.resetSettings();
    check(!next.replaceImports && next.compactMenu && !next.allowClicks, "reset restores protected playback");
    next.phase = Studio::Recording;
    next.allowClicks = true;
    next.tracks = Studio::P1;
    check(!next.acceptsPlaybackClicks() && !next.preservePauseInput(0) && next.preservePauseInput(1),
          "recording P1 keeps native pause releases for P1 only");
    next.recovering = true;
    check(next.preservePauseInput(0) && next.preservePauseInput(1), "seek protects both tracks");
    check(imports.load(ref) && imports.begin(Studio::Append) && imports.replacesOriginal(*imports.row(ref)) &&
          imports.recordAt(5,1,true) && imports.recordAt(6,1,false) && imports.save() && imports.loaded == ref,
          "enabled append updates the actual file");
    auto appended = fromDisk(other);
    check(appended.slcMeta == metadata && appended.fps == 638115 && appended.events.size() == 6 &&
          appended.events.back() == Event{6,false,true} && imports.row(ref)->file() == "Track.SLC",
          "original format, extension, seed and metadata");
    const auto prior = readBytes(other);
    imports.play();
    check(imports.acceptsPlaybackClicks() && imports.preservePauseInput(0) && imports.preservePauseInput(1),
          "both macro tracks protected across native pause");
    imports.video.phase = video::Phase::Rendering;
    check(!imports.acceptsPlaybackClicks(), "exports exclude manual input");
    imports.video.phase = video::Phase::Idle;
    imports.paused = true;
    check(!imports.acceptsPlaybackClicks(), "TRBot pause excludes manual input");
    imports.paused = false;
    imports.capturingText = true;
    check(!imports.acceptsPlaybackClicks(), "typing excludes manual input");
    imports.capturingText = false;
    check(!imports.recordAt(1,0,true) && imports.events == appended.events && readBytes(other) == prior,
          "overlay cannot enter the take or original file");
    check(imports.convertMacro(ref, "Roundtrip", ".txt") && imports.loaded == ref &&
          imports.phase == Studio::Playing && readBytes(other) == prior, "explicit TXT conversion does not stop or replace");
    const auto converted = imports.selected;
    check(!imports.convertMacro(ref, "Roundtrip", ".txt") && !imports.convertMacro(ref, "../x", ".txt") &&
          !imports.convertMacro(ref, "Other", ".bin"), "conversion refuses collisions, invalid names and types");
    check(imports.convertMacro(converted, "Reverse", ".slc") && fromDisk(output / "Reverse.slc").events == appended.events &&
          fromDisk(output / "Reverse.slc").fps == appended.fps && readBytes(other) == prior, "TXT back to Silicate");
    check(imports.load(ref) && imports.begin() && imports.recordAt(1,0,true) &&
          imports.recordAt(2,0,false) && imports.save() && imports.loaded == ref &&
          fromDisk(other).events == vector<Event>{{1,true,false},{2,false,false}}, "fresh overwrite of original SLC");
    strcpy_s(imports.name, "Track.slc");
    check(imports.begin() && !imports.replacesOriginal(*imports.row(ref)), "normalizing a new name cannot enable replacement");
    imports.cancel();
    check(imports.load(nativeId) && imports.begin() && !imports.replacesOriginal(*imports.row(nativeId)),
          "import option is independent of the native overwrite switch");
    imports.cancel();
    check(imports.load(ref) && imports.begin(Studio::Append) && imports.recordAt(5,0,true) &&
          imports.recordAt(6,0,false), "prepare concurrent file change");
    std::ofstream(other, std::ios::binary) << content;
    check(!imports.save() && imports.phase == Studio::Recording && readBytes(other) == content,
          "do not replace externally changed SLC");
    imports.replaceImports = false;
    check(imports.save() && imports.row(imports.loaded)->file() == "Track (3).txt" && readBytes(other) == content,
          "disable replacement and save the take as TXT without losing edits");
    PlaybackClock clock;
    clock.reset(120);
    clock.budget = 9;
    clock.restore(21);
    check(clock.tick() == 10 && clock.nextInput() == 11 && !clock.tickStart() && clock.budget == 0,
          "subdivided practice checkpoint never replays half-processed tick");
    FrameHistory<uint64_t> frames;
    for (uint64_t t = 0; t < 1000; ++t)
        if (frames.due(t, 240)) frames.push(t, t);
    check(frames.size() <= 32 && frames.closest(759) && *frames.closest(759) <= 759 &&
          *frames.closest(999) == 992, "bounded sparse history covers full rewind window");
    frames.discardAfter(790);
    check(*frames.closest(999) == 784 && !frames.closest(789,true), "abandoned branch invalidated");
    frames.clear();
    for (uint64_t t = 0; t < 40; ++t)
        if (frames.due(t, 240, true)) frames.push(t, t);
    check(!frames.closest(7,true) && *frames.closest(39,true) == 39, "manual frame cache");
    JumpPreview preview;
    vector<Event> dense{{0, true, true}};
    for (unsigned f = 1; f < 500000; ++f) {
        dense.push_back({f, true, false});
        dense.push_back({f, false, false});
    }
    dense.push_back({500000, false, true});
    int boxes[2]{};
    preview.render(dense, 0, 500000, 900, 900, 900, [&](int p, float a, float b) {
        check(a < 1 && b == 900, "dense holds fit both lanes");
        ++boxes[p];
    });
    check(boxes[0] == 1 && boxes[1] == 1, "million edges coalesced without dropping P2");
    boxes[0] = boxes[1] = 0;
    auto draw = [&](int p, float a, float b) {
        if (p) check(a == 0 && b == 500, "hold enters from outside the viewport");
        ++boxes[p];
    };
    preview.render(dense, 320000, 9.5, 500, 500, 500, draw);
    check(boxes[0] == 10 && boxes[1] == 1, "zoom restores individual taps");
    dense[0].button = 2;
    preview.invalidate(0);
    boxes[0] = boxes[1] = 0;
    preview.render(dense, 320000, 9.5, 500, 500, 500, draw);
    check(boxes[0] == 10 && boxes[1] == 0, "direction is not drawn as a jump");
    if (argc > 1) checkConversions(argv[1], root / "conversion");
    fs::remove_all(root);
    std::cout << "Studio tests passed\n";
}
