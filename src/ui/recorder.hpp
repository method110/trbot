#pragma once
#include "studio.hpp"
#include "widgets.hpp"
#include <unordered_map>
#include <utility>

namespace trbot::ui {
struct Recorder : Studio {
    enum class Picker { None, Folder, OpenMacro, AddFiles, Audio };
    Picker requestedPicker = Picker::None, activePicker = Picker::None;
    bool restoreFolderForm = false;
    bool expanded = false, closeRequested = false, maximize = false, collapsed = false;
    ImVec2 origin{}, drag{};
    bool dragging = false;
    float visibleHeight = 0;
    int stepDirection = 0;
    int previewTracks = 0;
    double nextStep = 0;
    float width = 0, height = 0, split = 0, bottom = 0;

    enum class EditMode { Table, CPS };
    struct CpsPoint {
        int clicks[3]{};
        double bursts[2]{};
    };
    bool burstChart = false;
    uint64_t warpFrame = 0;
    double warpFactor = 1.;
    string warpError;
    bool cpsLines[3]{true,true,false}, cpsShowLimit = true;
    struct Draft : cps::Report {
        EditMode mode = EditMode::Table;
        string text, textError;
        bool textSelection = false;
        vector<CpsPoint> graph;
        double graphStart = 0, graphSpan = 1;
        double cachedStart = -1, cachedSpan = 0;
        bool panning = false;
        void sampleGraph();
        void zoomGraph(double factor, double focus);
        int shift = 0, shiftPlayer = 0;
        string shiftError;
        void countClicks(int rate, cps::Limits rules = {}, const cps::Warps& warps = {}) {
            analyze(inputs,rate,rules,warps);
            sampleGraph();
        }
        bool offsetInputs();
        void buildText(int rate);
        bool readText(int rate, bool slc);
        vector<Event> inputs;
        JumpPreview previewIndex;
        int index = 0, anchor = -1;
        bool selected(int i) const {
            return anchor < 0 ? i == index : i >= std::min(index,anchor) && i <= std::max(index,anchor);
        }
        int selectionSize() const { return anchor < 0 ? 1 : std::abs(index-anchor)+1; }
        bool dirty = false, reveal = true;
        double offset = 0, span = 8;
        bool follow = true, fit = false;
        void select(int next, bool extend = false) {
            if (textSelection && textError.empty()) text.clear();
            if (!extend) anchor = -1;
            else if (anchor < 0) anchor = index;
            index = next;
            reveal = true;
        }
    };
    std::unordered_map<int, Draft> editorDrafts;
    int editorId = 0, loadedOnEdit = 0, contextId = 0;
    enum class Page { Recorder, Editor, Visuals, Render, Keybinds, Tools, Settings };
    Page page = Page::Recorder;
    bool diagnosticTab = false, diagnostics = false, centerRequested = false;
    bool openLogs = false, showReport = false;
    char reportNotes[1536]{};
    ResetScope resetScope = ResetScope::All;
    static constexpr const char* resetLabels[] = {
        "All settings", "Window", "Playback", "Visuals", "Render", "Keybinds", "Diagnostics", "Experiments"
    };
    void settingsPage();
    void resetSection();
    enum class VisualPanel { Hitboxes, Trajectory };
    VisualPanel visualPanel = VisualPanel::Hitboxes;
    bool editorOpen() const { return page == Page::Editor; }
    int binding = -1;
    string bindError;
    bool popupOpen = false;
    bool saveAsNew = true;
    char copyName[256]{};
    string saveError;
    enum Dialog { Closed, Rename, Delete, Move, ResetAll, Convert } dialog = Closed;
    struct OutputFormat { const char *label, *ext; };
    static constexpr OutputFormat outputs[] = {{ "TRBot (.txt)", ".txt" }, { "Silicate (.slc)", ".slc" }};
    int outputFormat = 0;
    bool dialogShown = false;
    char title[256]{};
    string dialogError;
    enum SourceView { Overview, Form, Remove } sourceView = Overview;
    int editingSource = 0;
    char alias[96]{}, path[2048]{}, formats[128]{};
    string sourceError;
    string scanStatus;
    double scanStatusUntil = 0;

    bool requestPicker(Picker picker) {
        if (phase == Recording || video.busy() || activePicker != Picker::None || requestedPicker != Picker::None)
            return false;
        requestedPicker = picker;
        return true;
    }
    Picker takePicker() {
        const auto request = std::exchange(requestedPicker, Picker::None);
        if (activePicker != Picker::None || phase == Recording) return Picker::None;
        return activePicker = request;
    }
    void finishPicker(Picker picker, const vector<fs::path>& paths, bool failed = false) {
        if (activePicker != picker || picker == Picker::None) return;
        activePicker = Picker::None;
        if (picker == Picker::Audio) {
            if (failed) audioError = "Could not open the file picker.";
            else if (!paths.empty()) {
                video.options.audioFile = utf8(paths.front());
                video.options.audio = true;
                audioError.clear();
                persist();
            }
            return;
        }
        if (picker == Picker::Folder) {
            if (sourceView != Form) return;
            restoreFolderForm = true;
            if (failed) sourceError = "Could not open the folder picker.";
            else if (!paths.empty()) {
                const auto folder = utf8(paths.front());
                if (folder.size() >= sizeof path) sourceError = "Folder path is too long.";
                else {
                    snprintf(path, sizeof path, "%s", folder.c_str());
                    sourceError.clear();
                }
            }
            return;
        }
        if (failed) return message("Could not open the file picker.", true);
        if (paths.empty() || phase == Recording) return;
        if (picker == Picker::OpenMacro) {
            openFile(paths.front());
            return;
        }
        int manual = 0, existing = 0, skipped = 0;
        const auto before = rows.size();
        for (auto& picked : paths) {
            auto id = attachFile(picked);
            if (!id) { ++skipped; continue; }
            if (source(row(id)->source)->temporary) manual = id;
            else existing = id;
        }
        if (!manual && !existing) return;
        reveal(manual ? manual : existing);
        auto added = int(rows.size() - before);
        string info = added ? number(added) + (added == 1 ? " macro added" : " macros added")
                            : "Already in " + string(manual ? "Session" : "Macros");
        if (skipped) info += "  ·  " + number(skipped) + " skipped";
        message(info, skipped != 0);
    }

    void openEditor(int id) {
        if (phase == Recording)
            return;
        auto r = row(id);
        editorId = r ? id : 0;
        loadedOnEdit = loaded;
        page = Page::Editor;
        binding = -1;
        expanded = false;
        if (r) {
            auto [it, fresh] = editorDrafts.try_emplace(id);
            if (fresh)
                it->second.inputs = timeline(*r);
            it->second.reveal = true;
        }
    }
    bool editingLive() const { return liveChanges && editorId == loaded; }
    bool hasUnsavedEdits(int id) const {
        auto it = editorDrafts.find(id);
        return it != editorDrafts.end() && (it->second.dirty || !it->second.textError.empty());
    }
    void toggleLive(const Draft &draft) {
        if (editorId != loaded) {
            if (!load(editorId, false)) return;
            loadedOnEdit = loaded;
        }
        liveChanges = !liveChanges;
        if (draft.dirty)
            replacePlayback(liveChanges ? draft.inputs : timeline(*row(editorId)));
    }
    void forgetDraft(int id) {
        editorDrafts.erase(id);
        if (editorId == id)
            editorId = 0;
    }
    void releaseMenuInput() {
        editorFrozen = capturingText = popupOpen = false;
        binding = -1;
    }
    void showRecorder(bool closeDraft = false) {
        releaseMenuInput();
        if (editorId && (closeDraft || !hasUnsavedEdits(editorId)))
            forgetDraft(editorId);
        page = Page::Recorder;
        binding = -1;
        expanded = false;
    }

    int measuredFPS = 0, renderFrames = 0;
    double fpsStart = -1., lastPresented = -1.;
    void presented(double now) {
        if (frameProfile.enabled && lastPresented >= 0 && now > lastPresented && now-lastPresented <= 2.)
            frameProfile.add(float((now-lastPresented)*1000.));
        lastPresented = now;
        if (fpsStart < 0. || now - fpsStart > 2.) {
            fpsStart = now;
            renderFrames = measuredFPS = 0;
            return;
        }
        ++renderFrames;
        if (now - fpsStart >= .4) {
            measuredFPS = int(std::round(renderFrames / (now - fpsStart)));
            fpsStart = now;
            renderFrames = 0;
        }
    }
    const char* status() const {
        if (video.busy()) return video.status();
        if (recovering) return "Seeking";
        if (waiting) return "Ready";
        if (paused || retryPending) return "Paused";
        if (editorOpen() && !editingLive()) return "Editing";
        if (frameAdvance) return "Stepping";
        if (phase == Recording) return tracks == P1 ? "Recording P1" : tracks == P2 ? "Recording P2" : "Recording";
        if (phase == Playing) return "Playing";
        return editorOpen() ? "Editing" : "Idle";
    }
    void header();
    void nav();
    void pageHeading(const char* title);

    void visualFeature(VisualPanel target, const char* id, const char* name, Icon glyph,
                       float x, float y, float w, float height, bool* enabled);

    void visualsPage();

    void assignKey(int key);

    void keybindsPage();

    bool importSwitch(float right, float cy);
    void recordPanel();

    bool settings(const char *id, const char *title, float right, float y, float popupHeight);

    void frameControls(float x, float y, float right);

    char lowestDraft[10]{};
    void timingSettings(float right, float yy);

    char drafts[2][12] = {"240", "60"};
    void timing(float x, float y, float w, float pitch);

    static constexpr float laneTop = 49, laneGap = 25, laneHeight = 20;
    float timelineProgress = -1;
    void timelineToggle();
    void trackButtons(float y);

    double grab = 0;
    void footer(Draft *draft = nullptr);
    void rescanFolders(bool announce = false);
    void libraryPanel();
    void editSource(Source *s);
    void applySource();

    void sourcesPopup(float x, float y);
    void actions();
    void eventList(Draft &draft, float x, float y, float w);

    void eventControls(Draft &draft, float x, float y, float w);

    void prepareEditorSave(const Row& r, const Draft& draft);

    bool saveEditorPopup(const Row &r, const Draft &draft, float right, float top);

    void editor();
    void changeDraft(Draft& draft, bool fromText = false);
    void offsetPopup(Draft& draft, float x, float y);
    void textEditor(Draft& draft, float x, float top, float w, float h);
    void timewarpPopup(Draft& draft, Row& file, float x, float y);
    void cpsPage(Draft& draft, float x, float right, float top);
    void convertFields(const Row& r, float x, float y, float inner);
    void dialogs();
    char renderDraft[2][12]{};
    char argumentDraft[1024]{}, profileName[81]{};
    string audioError, argumentError, lastArguments;
    bool deleteProfile = false;
    void renderExtras(float x, float end, float l, float right, float y, float pitch);
    void renderProfiles(float x, float y);
    void renderPage();
    void draw(ImVec2 menuSize = {});
};
}
