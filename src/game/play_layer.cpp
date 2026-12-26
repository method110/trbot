#include <Geode/Geode.hpp>
#include <Geode/modify/PlayLayer.hpp>
#include <Geode/modify/PauseLayer.hpp>
#include <Geode/modify/PlayerObject.hpp>
#include <Geode/modify/LevelEditorLayer.hpp>
#include "../visuals/debug_strokes.hpp"
#include <Geode/modify/CheckpointObject.hpp>
#include <Geode/modify/GJBaseGameLayer.hpp>
#include <Geode/modify/GJGameLevel.hpp>
#include <Geode/modify/GameStatsManager.hpp>
#include <Geode/modify/GameManager.hpp>
#include <Geode/modify/AchievementManager.hpp>
#include <algorithm>
#include <chrono>
#include "../playback/replay.hpp"
#include "../playback/frame_history.hpp"
#include "../playback/music_seek.hpp"
#include "../visuals/hitbox_display.hpp"
#include "../visuals/trajectory_display.hpp"
#include "../ui/studio.hpp"
#include <fmod.hpp>

using namespace geode::prelude;
using namespace trbot;

namespace {
    using Studio = trbot::ui::Studio;
    using trbot::ui::studio;
    bool restarting = false;
    bool reconcile = false;
    bool cutHold = false;
    Timeline priorInputs;
    bool resetting = false;
    bool restoring = false;
    bool takingSnapshot = false;
    bool alignAfterRestore = false;
    bool humanHeld[2]{};
    bool replayDirections = false;
    uint64_t runId = 0;
    uint64_t runSeed = 0;
    double appliedInterval = 0;
    struct AudioControl {
        MusicSeek seek;
        FMOD::ChannelGroup* group = nullptr;
        std::vector<FMOD::DSP*> shifts;
        float original = 1.f, last = -1.f;
        bool preserve = false, pausedByUs = false;
        void clearShifts() {
            for (auto* shift : shifts) {
                group->removeDSP(shift);
                shift->release();
            }
            shifts.clear();
        }
        void restorePitch() {
            if (last < 0.f) return;
            clearShifts();
            group->setPitch(original);
            last = -1.f;
        }
        void release() {
            if (!group) return;
            restorePitch();
            if (pausedByUs && !FMODAudioEngine::sharedEngine()->m_allAudioPaused)
                group->setPaused(false);
            group = nullptr;
            pausedByUs = false;
        }
        void reset() {
            seek.cancel();
            release();
        }
        static bool alignSong(PlayLayer* layer, FMODAudioEngine* audio) {
            auto* settings = layer->m_levelSettings;
            auto& state = layer->m_gameState;
            if (!settings || (layer->m_isPracticeMode && !layer->m_practiceMusicSync) ||
                !std::isfinite(state.m_levelTime)) return true;
            const auto switched = std::ranges::any_of(state.m_songChannelStates, [](auto& entry) {
                return entry.second.m_songTriggerGameObject1 || entry.second.m_songTriggerGameObject2;
            });
            const auto edits = std::ranges::any_of(state.m_songTriggerStateVectors, [](auto& entry) {
                return !entry.second.empty();
            });
            if (switched || edits) {
                auto effects = std::exchange(state.m_sfxTriggerStates, {});
                layer->processActivatedAudioTriggers(float(state.m_levelTime));
                state.m_sfxTriggerStates = std::move(effects);
                if (studio().logging) log::info("Seek restored song triggers at {:.4f}s", state.m_levelTime);
                return true;
            }
            if (state.m_mainSongStopped || settings->m_dontReset) return true;
            if (!audio->getActiveMusicChannel(0)) return false;
            const auto length = audio->getMusicLengthMS(0);
            auto ms = MusicSeek::milliseconds(state.m_levelTime, settings->m_songOffset, length, layer->m_isPlatformer);
            if (!ms) return true;
            if (length && *ms >= length) audio->stopMusic(0);
            else audio->setMusicTimeMS(*ms, true, 0);
            if (studio().logging) log::info("Seek at frame {} levelTime {:.4f}s song {}ms", studio().frame(), state.m_levelTime, *ms);
            return true;
        }
        void sync(PlayLayer* layer, bool frozen) {
            auto& panel = studio();
            if (!panel.syncAudio && !seek.pending()) return release();
            auto* audio = FMODAudioEngine::sharedEngine();
            if (!audio || !audio->m_system || !audio->m_backgroundMusicChannel) return;
            if (group != audio->m_backgroundMusicChannel) {
                release();
                group = audio->m_backgroundMusicChannel;
                group->getPitch(&original);
            }
            if (panel.syncAudio) updateSpeed(audio, panel);
            else restorePitch();
            seek.apply(frozen, [&] { return alignSong(layer, audio); });
            if (frozen) {
                bool wasPaused = false;
                if (group->getPaused(&wasPaused) == FMOD_OK && !wasPaused)
                    pausedByUs = group->setPaused(true) == FMOD_OK;
            } else if (pausedByUs) {
                if (!audio->m_allAudioPaused) group->setPaused(false);
                pausedByUs = false;
            }
        }
        void updateSpeed(FMODAudioEngine* audio, Studio& panel) {
            auto speed = panel.speed;
            if (speed <= 0 || (last == speed && preserve == panel.keepPitch)) return;
            clearShifts();
            last = speed;
            preserve = panel.keepPitch;
            group->setPitch(original * speed);
            if (!preserve) return;
            for (float ratio = 1.f / speed; std::abs(ratio - 1.f) > .0001f && shifts.size() < 12;) {
                float part = std::clamp(ratio, .5f, 2.f);
                FMOD::DSP* dsp = nullptr;
                if (audio->m_system->createDSPByType(FMOD_DSP_TYPE_PITCHSHIFT, &dsp) != FMOD_OK ||
                    dsp->setParameterFloat(FMOD_DSP_PITCHSHIFT_PITCH, part) != FMOD_OK ||
                    group->addDSP(0, dsp) != FMOD_OK) {
                    if (dsp) dsp->release();
                    clearShifts();
                    panel.message("Pitch correction is unavailable.", true);
                    break;
                }
                shifts.push_back(dsp);
                ratio /= part;
            }
        }
    } music;

    PlayLayer* protectedAttempt = nullptr;
    // GD also calls onExit during pauseGame. Keep the attempt alive.
    struct PauseTransition {
        inline static PlayLayer* current = nullptr;
        PlayLayer* previous;
        explicit PauseTransition(PlayLayer* layer) : previous(std::exchange(current, layer)) {}
        ~PauseTransition() { current = previous; }
    };
    bool priorTestMode = false;
    double priorInterval = 0;
    bool dispatching = false;
    bool flippedButtons = false;
    struct PhysicsStep {
        GJBaseGameLayer* owner = nullptr;
        float delta = 0.f;
        bool delivered = false;
        PresentationBatch* presentation = nullptr;
    } currentStep;
    constexpr int jump = static_cast<int>(PlayerButton::Jump);

    struct PlayerMoment {
        std::map<int, bool> buttons;
        bool jumpBuffered, ringJump, preJump, wasBuffered, wasRobotJump, ringJumped;
        unsigned char buffered;
        double velocity, lastJump, lastFlip, lastLand, totalTime;
        std::unordered_set<int> rings;

        explicit PlayerMoment(PlayerObject* p) :
            buttons(p->m_holdingButtons),
            jumpBuffered(p->m_jumpBuffered), ringJump(p->m_stateRingJump),
            preJump(p->m_statePreJump), wasBuffered(p->m_wasJumpBuffered),
            wasRobotJump(p->m_wasRobotJump), ringJumped(p->m_ringJumpedSincePress),
            buffered(p->m_stateJumpBuffered), velocity(p->m_yVelocity),
            lastJump(p->m_lastJumpTime), lastFlip(p->m_lastFlipTime), lastLand(p->m_lastLandTime),
            totalTime(p->m_totalTime), rings(p->m_usedRings) {}
        void apply(PlayerObject* p) const {
            if (!p) return;
            p->m_holdingButtons = buttons;
            p->m_jumpBuffered = jumpBuffered;
            p->m_stateRingJump = ringJump;
            p->m_statePreJump = preJump;
            p->m_wasJumpBuffered = wasBuffered;
            p->m_wasRobotJump = wasRobotJump;
            p->m_ringJumpedSincePress = ringJumped;
            p->m_stateJumpBuffered = buffered;
            p->m_yVelocity = velocity;
            p->m_lastJumpTime = lastJump;
            p->m_lastFlipTime = lastFlip;
            p->m_lastLandTime = lastLand;
            p->m_totalTime = totalTime;
            p->m_usedRings = rings;
        }
    };

    struct Moment {
        uint64_t run = runId;
        uint64_t steps = session.clock.steps;
        PlaybackClicks clicks = session.clicks;
        uint64_t seed;
        int gameStep, tickIndex;
        std::optional<PlayerMoment> players[2];
        explicit Moment(PlayLayer* layer) :
            seed(layer->m_randomSeed), gameStep(layer->m_currentStep), tickIndex(layer->m_tickIndex) {
            if (layer->m_player1) players[0].emplace(layer->m_player1);
            if (layer->m_player2) players[1].emplace(layer->m_player2);
        }
        void apply(PlayLayer* layer) const {
            layer->m_randomSeed = seed;
            layer->m_currentStep = gameStep;
            layer->m_tickIndex = tickIndex;
            if (players[0]) players[0]->apply(layer->m_player1);
            if (players[1]) players[1]->apply(layer->m_player2);
        }
    };
    struct FrameView {
        CCPoint camera, lastCamera;
        float unzoomedX;
        unsigned progress;
        std::array<std::optional<CCPoint>, 6> positions;
        static std::array<CCNode*, 6> nodes(PlayLayer* layer) {
            return {layer->m_objectParent, layer->m_inShaderParent, layer->m_aboveShaderParent,
                    layer->m_objectLayer, layer->m_inShaderObjectLayer, layer->m_aboveShaderObjectLayer};
        }
        explicit FrameView(PlayLayer* layer) :
            camera(layer->m_gameState.m_cameraPosition), lastCamera(layer->m_gameState.m_cameraLastPosition),
            unzoomedX(layer->m_cameraUnzoomedX), progress(layer->m_gameState.m_currentProgress) {
            auto view = nodes(layer);
            for (size_t i = 0; i < view.size(); ++i)
                if (view[i]) positions[i] = view[i]->getPosition();
        }
        void apply(PlayLayer* layer) const {
            layer->m_gameState.m_cameraPosition = camera;
            layer->m_gameState.m_cameraLastPosition = lastCamera;
            layer->m_cameraUnzoomedX = unzoomedX;
            layer->m_gameState.m_currentProgress = progress;
            auto view = nodes(layer);
            for (size_t i = 0; i < view.size(); ++i)
                if (view[i] && positions[i]) view[i]->setPosition(*positions[i]);
        }
    };
    struct SavedFrame {
        Ref<CheckpointObject> point;
        Moment moment;
        FrameView view;
    };
    FrameHistory<SavedFrame> history;
    std::optional<Moment> loadedPoint;
    PlayLayer* bookmarkLayer = nullptr;
}

namespace trbot {
    struct BookmarkState {
        PlayLayer* owner;
        SavedFrame saved;
        Timeline inputs;
        uint64_t initialSeed;
        double levelTime;
    };
}

class $modify(TRBotCheckpoint, CheckpointObject) {
    struct Fields {
        std::optional<Moment> moment;
    };
};

namespace {
    std::optional<Moment>& checkpointData(CheckpointObject* point) {
        return static_cast<TRBotCheckpoint*>(point)->m_fields->moment;
    }

    struct JumpTrace {
        std::size_t count = 0;
        std::uint64_t lastStep = 0;
        bool down[2]{};
    } jumpTrace;
    struct WarpSampler {
        uint64_t next=0;
        float last=1;
        Studio::Phase phase=Studio::Idle;
        void sample(Studio& p, uint64_t tick, float value) {
            if (!tick || next!=tick || phase!=p.phase || value!=last)
                p.observeWarp(tick,value);
            next=tick+1;
            phase=p.phase;
            last=value;
        }
    } warpSampler;

    void clearJumpQueue(GJBaseGameLayer* layer, bool trackHeld = false) {
        auto& p = studio();
        if (trackHeld && p.phase == Studio::Recording && !p.capturingText && !dispatching) {
            for (auto const& c : layer->m_queuedButtons)
                if (c.m_button == PlayerButton::Jump)
                    humanHeld[int(c.m_isPlayer2 != flippedButtons)] = c.m_isPush;
        }
        std::erase_if(layer->m_queuedButtons, [](PlayerButtonCommand const& c) {
            return c.m_button == PlayerButton::Jump || (replayDirections &&
                (c.m_button == PlayerButton::Left || c.m_button == PlayerButton::Right));
        });
    }

    bool manualPlayback(PlayLayer* layer, const Studio& p) {
        return p.acceptsPlaybackClicks() && !layer->m_isPaused && !layer->m_playerDied &&
               !layer->m_levelEndAnimationStarted && layer->m_resumeTimer <= 0 &&
               PauseTransition::current != layer;
    }

    void releaseClicks(PlayLayer* layer) {
        const bool previous = std::exchange(dispatching, true);
        session.clicks.release(session.timeline, [layer](int player) {
            if (layer && layer == protectedAttempt)
                layer->handleButton(false, jump, bool(player) == flippedButtons);
        });
        dispatching = previous;
    }

    void releaseReplayInput(PlayLayer* layer) {
        if (layer && layer == protectedAttempt) clearJumpQueue(layer, true);
        releaseClicks(layer);
        bool const wasDispatching = dispatching;
        dispatching = true;
        session.timeline.release([layer](bool p2, int button = jump) {
            if (layer && layer == protectedAttempt) layer->handleButton(false, button, p2 == flippedButtons);
        });
        dispatching = wasDispatching;
    }

    void restoreInterval() {
        if (priorInterval > 0) CCDirector::sharedDirector()->setAnimationInterval(priorInterval);
        priorInterval = appliedInterval = 0;
    }

    void updateInterval() {
        session.fps = std::clamp(studio().fps, 30, 10000);
        const bool exporting = studio().video.capturing();
        if (!exporting && !studio().timingOptions.lockFPS) {
            if (priorInterval > 0) restoreInterval();
            return;
        }
        auto* director = CCDirector::sharedDirector();
        if (priorInterval <= 0) priorInterval = director->getAnimationInterval();
        double value = 1. / (exporting ? 10000 : session.fps);
        if (value != appliedInterval) {
            director->setAnimationInterval(value);
            appliedInterval = value;
        }
    }

    void finish(PlayLayer* layer, Mode result, std::string message = {}) {
        auto& video = studio().video;
        if (video.capturing()) {
            video.stop = true;
            if (!message.empty()) video.reason = message;
            else if (result == Mode::Completed) {
                video.reason = "Level complete";
                video.completed = true;
            }
        }
        if (session.active()) releaseReplayInput(layer);
        session.mode = result;
        session.error = std::move(message);
        music.reset();
        restoreInterval();
        reconcile = cutHold = alignAfterRestore = replayDirections = false;
        history.clear();
        loadedPoint.reset();
        studio().waiting = studio().recovering = studio().retryPending = false;
        if (!session.error.empty()) {
            session.menu = true;
            auto& panel = studio();
            if (panel.phase == Studio::Recording && !panel.take.empty()) {
                panel.paused = panel.stopAfterDeath = true;
            } else {
                panel.stop();
                panel.request = Studio::NonePending;
            }
            if (panel.logging) log::warn("Replay stopped: {}", session.error);
        }
    }

    bool begin(PlayLayer* layer) {
        if (!layer->m_level || layer->m_startPosObject) {
            finish(layer, Mode::Stopped, "Start Pos is not supported. Use Practice checkpoints.");
            return false;
        }
        if (!session.validFPS() || !session.tps()) {
            finish(layer, Mode::Stopped, "Choose an FPS between 30 and 10000.");
            return false;
        }
        if (protectedAttempt != layer) priorTestMode = layer->m_isTestMode;
        protectedAttempt = layer;
        ++runId;
        history.clear();
        humanHeld[0] = humanHeld[1] = false;
        layer->m_isTestMode = true;
        flippedButtons = layer->m_levelSettings && layer->m_levelSettings->m_twoPlayerMode &&
            !layer->m_isPlatformer && GameManager::sharedState()->getGameVariable("0010");
        session.restart();
        session.levelID = layer->m_level->m_levelID.value();
        return true;
    }

    void endRecording(PlayLayer* layer, const char* reason) {
        auto& p = studio();
        finish(layer, Mode::Stopped);
        p.stopAfterDeath = p.paused = true;
        p.pendingSteps = 0;
        p.message(reason);
        session.menu = true;
    }

    void snapshot() {
        auto& p = studio();
        session.speed = p.speed;
        session.fps = p.fps;
        session.macro.fps = p.rate;
        session.macro.events = p.active();
        replayDirections = std::any_of(session.macro.events.begin(), session.macro.events.end(),
            [](auto& e) { return e.button != jump; });
        session.macro.slcMeta = p.row(p.loaded) ? p.row(p.loaded)->slcMeta : std::string{};
        session.filename = p.row(p.loaded) ? p.row(p.loaded)->file() : p.name;
    }

    std::optional<SavedFrame> captureFrame(PlayLayer* layer) {
        const bool previous = std::exchange(takingSnapshot, true);
        auto* point = layer->createCheckpoint();
        takingSnapshot = previous;
        if (!point || !point->m_player1Checkpoint) return std::nullopt;
        return SavedFrame{point, Moment(layer), FrameView(layer)};
    }

    void rememberFrame(PlayLayer* layer, uint64_t frame, bool idle = false) {
        auto& p = studio();
        if (!p.frameAdvance || !layer->m_started || !layer->m_player1 || layer->m_playerDied ||
            layer->m_isPaused || layer->m_levelEndAnimationStarted || resetting || restoring ||
            (!idle && (!session.clock.tickStart() || session.mode != Mode::Running)) ||
            (p.recovering && frame + p.savedStates < p.destination) ||
            !history.due(frame, p.savedStates, idle)) return;
        if (auto state = captureFrame(layer)) {
            if (idle) state->moment.steps = frame;
            history.push(frame, std::move(*state));
        }
    }

    void resumePoint(PlayLayer* layer, Moment const& saved, uint64_t target, bool retry,
                     const Timeline* inputs = nullptr) {
        auto& p = studio();
        ++session.generation;
        session.clock.restore(saved.steps);
        const auto next = session.clock.nextInput();
        p.resumeAt(retry ? next : target, retry);
        if (p.phase == Studio::Recording) snapshot();
        if (inputs) session.timeline = *inputs;
        else session.timeline.restore(session.macro, next);
        session.mode = Mode::Running;
        saved.apply(layer);
        session.clicks = saved.clicks;
        releaseClicks(layer);
        clearJumpQueue(layer);
        history.discardAfter(session.clock.tick());
        layer->m_isTestMode = true;
        if (!retry) {
            p.startRecovery(session.clock.tick());
            music.seek.arm();
        } else music.seek.cancel();
        reconcile = false;
        cutHold = p.phase == Studio::Recording && p.fromCursor && target <= p.recordStart;
        alignAfterRestore = p.phase == Studio::Recording;
        if (retry) {
            ++session.attempt;
            if (p.logging) log::info("Practice resume at physics step {}, next input {}, attempt {}", saved.steps, next, session.attempt);
        }
    }

    void leaveBookmarks(PlayLayer* layer) {
        if (bookmarkLayer != layer) return;
        auto& p = studio();
        if (p.request == Studio::SaveBookmark || p.request == Studio::RestoreBookmark)
            p.request = Studio::NonePending;
        p.bookmarks.leaveLevel();
        bookmarkLayer = nullptr;
    }

    void saveBookmark(PlayLayer* layer) {
        auto& p = studio();
        const bool replay = p.phase == Studio::Playing;
        if (!p.canBookmark() || layer != bookmarkLayer || !layer->m_started ||
            layer->m_playerDied || !layer->m_player1 || layer->m_startPosObject || resetting || restoring ||
            (replay && (session.mode != Mode::Running || protectedAttempt != layer))) {
            p.message("Wait for a live attempt to add a bookmark.", true);
            return;
        }
        auto saved = captureFrame(layer);
        if (!saved) {
            p.message("Could not capture this frame.", true);
            return;
        }
        auto frame = replay ? session.clock.tick() : p.bookmarks.manualFrame;
        auto state = std::make_shared<BookmarkState>(layer, std::move(*saved), session.timeline,
                                                     runSeed, layer->m_gameState.m_levelTime);
        p.bookmarks.save(p.bookmarkKey(), frame, layer->getCurrentPercent(), std::move(state));
        p.message("Bookmark saved at frame " + std::to_string(frame) + ".");
    }

    bool handleBookmarks(PlayLayer* layer) {
        auto& p = studio();
        if (p.request == Studio::SaveBookmark) {
            p.request = Studio::NonePending;
            saveBookmark(layer);
            return false;
        }
        if (p.request != Studio::RestoreBookmark) return false;
        p.request = Studio::NonePending;
        auto* mark = p.bookmarks.find(std::exchange(p.bookmarks.selected, 0));
        if (!mark || layer != bookmarkLayer || mark->key != p.bookmarkKey() ||
            p.phase == Studio::Recording || p.video.busy() || layer->m_playerDied ||
            layer->m_startPosObject || !layer->m_started || !layer->m_player1 || resetting || restoring) {
            p.message("This bookmark needs its original level and a live attempt.", true);
            return false;
        }
        auto state = mark->state;
        const bool replay = mark->key.macro != 0;
        if (!state || state->owner != layer || !state->saved.point->m_player1Checkpoint) {
            if (!replay || p.events.empty()) return false;
            p.seek(mark->frame, true);
            if (p.phase == Studio::Idle) {
                p.phase = Studio::Playing;
                p.launch(mark->frame);
            }
            if (p.request == Studio::NonePending) saveBookmark(layer);
            else p.bookmarks.rebuild = mark->id;
            return false;
        }
        if (replay && p.phase == Studio::Idle) {
            if (p.events.empty()) return false;
            p.phase = Studio::Playing;
            snapshot();
            session.resetResults();
            if (!begin(layer)) return false;
        }
        if (replay && (protectedAttempt != layer || !session.active())) return false;
        if (protectedAttempt != layer) {
            priorTestMode = layer->m_isTestMode;
            protectedAttempt = layer;
        }
        layer->m_isTestMode = true;
        if (replay) releaseReplayInput(layer);
        history.clear();
        loadedPoint.reset();
        const auto& saved = state->saved;
        restoring = true;
        layer->loadFromCheckpoint(saved.point.data());
        restoring = false;
        saved.view.apply(layer);
        layer->m_gameState.m_levelTime = state->levelTime;
        if (replay) {
            runSeed = state->initialSeed;
            resumePoint(layer, saved.moment, mark->frame, false, &state->inputs);
            p.furthestFrame = mark->frame;
            p.publishFrame(mark->frame, session.timeline.held[0], session.timeline.held[1]);
        } else {
            saved.moment.apply(layer);
            layer->m_queuedButtons.clear();
            p.bookmarks.manualFrame = mark->frame;
            if (p.frameAdvance) p.time = double(mark->frame) / p.rate;
            music.seek.arm();
        }
        music.sync(layer, p.paused || p.frameAdvance || p.editorFrozen || p.speed <= 0.f);
        return true;
    }

    void rewindRun(PlayLayer* layer) {
        auto& p = studio();
        const auto target = p.destination;
        bool idle = p.phase == Studio::Idle;
        if (protectedAttempt != layer || !p.frameAdvance || layer->m_playerDied ||
            (!idle && session.mode != Mode::Running)) return;
        auto* candidate = history.closest(target, idle);
        CheckpointObject* point = candidate ? candidate->point.data() : nullptr;
        auto* saved = candidate ? &candidate->moment : nullptr;
        if (layer->m_isPracticeMode && layer->m_checkpointArray) {
            if (auto* cp = layer->getLastCheckpoint()) {
                auto& at = checkpointData(cp);
                if (!idle && at && at->run == runId) {
                    if (at->steps > target * session.clock.subdivision) {
                        p.message("Remove the last practice checkpoint to step past it.");
                        return;
                    }
                    if (!saved || saved->steps < at->steps) {
                        saved = &*at;
                        point = cp;
                    }
                } else if (!point) {
                    p.message("No earlier state for this checkpoint.");
                    return;
                }
            }
        }
        if (saved && saved->run == runId && point && point->m_player1Checkpoint) {
            const auto state = *saved;
            const auto view = candidate && saved == &candidate->moment ?
                std::optional(candidate->view) : std::nullopt;
            Ref<CheckpointObject> keep(point);
            restoring = true;
            layer->loadFromCheckpoint(point);
            restoring = false;
            if (view) view->apply(layer);
            if (idle) {
                state.apply(layer);
                clearJumpQueue(layer);
                p.time = double(target) / p.rate;
                history.discardAfter(target);
            } else resumePoint(layer, state, target, false);
            return;
        }
        if (idle) {
            p.message("No earlier manual frame saved.");
            return;
        }
        p.resumeAt(target, false);
        releaseReplayInput(layer);
        if (p.phase == Studio::Recording) snapshot();
        history.clear();
        p.startRecovery(0);
        music.seek.arm();
        reconcile = false;
        cutHold = p.phase == Studio::Recording && p.fromCursor && target <= p.recordStart;
        alignAfterRestore = p.phase == Studio::Recording;
        restarting = true;
        layer->resetLevelFromStart();
        restarting = false;
        layer->m_randomSeed = runSeed;
    }

    void applyRequest(PlayLayer* layer, bool entering = false) {
        auto& p = studio();
        auto request = std::exchange(p.request, Studio::NonePending);
        if (request == Studio::NonePending) return;
        if (request == Studio::Rewind) {
            rewindRun(layer);
            return;
        }
        if (request == Studio::StopRun || p.phase == Studio::Idle) {
            finish(layer, Mode::Stopped);
            return;
        }
        if (request == Studio::Seek && !entering && layer == protectedAttempt &&
            p.phase == Studio::Playing && !p.video.busy() && !layer->m_playerDied &&
            (session.mode == Mode::Running || session.mode == Mode::Starting) &&
            session.tps() == p.rate && p.destination >= session.clock.tick()) {
            const auto current = session.clock.tick();
            p.startRecovery(current);
            if (!p.recovering) {
                p.publishFrame(current, session.timeline.held[0], session.timeline.held[1]);
                return;
            }
            releaseClicks(layer);
            clearJumpQueue(layer);
            session.clock.suspend();
            music.seek.arm();
            if (p.logging) log::info("Seek forward from frame {} to {} on attempt {}",
                                     current, p.destination, session.attempt);
            return;
        }
        if (request == Studio::ChangeInputs && session.active() && protectedAttempt == layer) {
            releaseClicks(layer);
            priorInputs = session.timeline;
            history.clear();
            snapshot();
            auto next = session.clock.nextInput();
            session.timeline.restore(session.macro, next);
            reconcile = true;
            cutHold = p.phase == Studio::Recording;
            p.held[0] = session.timeline.held[0];
            p.held[1] = session.timeline.held[1];
            return;
        }
        const bool reposition = session.active() && protectedAttempt == layer;
        if (session.active()) finish(layer, Mode::Stopped);
        snapshot();
        session.resetResults();
        if (!begin(layer)) return;
        cutHold = p.phase == Studio::Recording && p.fromCursor;
        p.startRecovery(0);
        if (!p.video.capturing() && (p.recovering || reposition)) music.seek.arm();
        p.waiting = true;
        if (!entering) {
            restarting = true;
            if (layer->m_isPracticeMode && layer->m_checkpointArray && layer->getLastCheckpoint() &&
                !p.fromCursor && !p.destination) {
                layer->resetLevel();
            } else layer->resetLevelFromStart();
            restarting = false;
        }
        runSeed = slcSeed(session.macro.slcMeta);
        if (runSeed) layer->m_randomSeed = runSeed;
        else runSeed = layer->m_randomSeed;
    }
}

bool trbot::inPreview() { return protectedAttempt && PlayLayer::get() == protectedAttempt; }

void trbot::stop() {
    auto& p = studio();
    if (p.video.busy() && p.video.phase != video::Phase::Finishing) p.video.stop = true;
    if (p.phase == Studio::Recording) {
        if (!p.save()) {
            p.paused = true;
            session.menu = true;
            return;
        }
    } else p.stop();
    p.request = Studio::NonePending;
    finish(PlayLayer::get(), Mode::Stopped);
}

class $modify(TRBotPlay, PlayLayer) {
    struct Fields {
        std::optional<HitboxDisplay> display;
        TrajectoryDisplay trajectory;
    };

    bool init(GJGameLevel* level, bool dontCreateObjects) {
        if (bookmarkLayer) leaveBookmarks(bookmarkLayer);
        if (session.active()) finish(nullptr, Mode::Stopped);
        history.clear();
        loadedPoint.reset();
        protectedAttempt = nullptr;
        studio().stepKey = 0;
        if (!PlayLayer::init(level, dontCreateObjects)) return false;
        if (level && !m_startPosObject) {
            bookmarkLayer = this;
            studio().bookmarks.level = fmt::format("{}:{}:{}:{}", level->m_levelID.value(),
                level->m_levelVersion, level->m_levelName, std::hash<std::string>{}(level->m_levelString));
            studio().bookmarks.practice = m_isPracticeMode;
        }
        studio().prepareLevelEntry();
        applyRequest(this, true);
        return true;
    }

    void postUpdate(float dt) {
        auto* batch = currentStep.presentation;
        if (batch && currentStep.owner == this && currentStep.delivered &&
            !resetting && !restoring && session.mode == Mode::Running) {
            bool more = !m_spawnAbuse && !m_playerDied && !m_isPaused &&
                        !m_levelEndAnimationStarted && session.clock.due(m_gameState.m_timeWarp);
            if (batch->defer(dt, more)) return;
            dt = batch->flush();
        }
        PlayLayer::postUpdate(dt);
    }

    bool shouldDrawHitboxTrail() {
        return !studio().hitboxes.enabled && PlayLayer::shouldDrawHitboxTrail();
    }
    bool shouldDrawDebugHitboxes() {
        return studio().hitboxes.visible(m_playerDied) || PlayLayer::shouldDrawDebugHitboxes();
    }
    void sampleHitboxes(const HitboxOptions& h) {
        if (!m_started || m_isPaused) return;
        auto& display = m_fields->display;
        if (!display) display.emplace();
        display->tick(this,h);
    }
    void drawOverlays() {
        m_fields->trajectory.draw(this,studio().trajectory,studio().hitboxes,m_started);
        const auto& h = studio().hitboxes;
        auto& display = m_fields->display;
        if (h.enabled && !display) display.emplace();
        if (display) {
            display->draw(this, h);
            if (!h.enabled) display.reset();
        }
    }
    void pauseGame(bool unfocused) {
        PauseTransition transition(this);
        const bool pausing = protectedAttempt == this && !m_isPaused;
        if (pausing) {
            studio().clearFrameInput();
            session.clock.pause();
            releaseClicks(this);
            if (session.active() && studio().phase == Studio::Playing) clearJumpQueue(this);
        }
        PlayLayer::pauseGame(unfocused);
        if (pausing && m_isPaused && session.mode == Mode::Running) {
            auto& p = studio();
            if (p.phase == Studio::Recording && !p.recovering) {
                for (int i : {0, 1}) if (p.writes(i)) humanHeld[i] = false;
                alignAfterRestore = true;
            }
        }
    }
    void resume() {
        PauseTransition transition(this);
        if (protectedAttempt == this) session.clock.pause();
        studio().stepKey = 0;
        PlayLayer::resume();
    }

    CheckpointObject* createCheckpoint() {
        auto* point = PlayLayer::createCheckpoint();
        if (point && !takingSnapshot && !restoring && !resetting && protectedAttempt == this &&
            m_isPracticeMode && session.mode == Mode::Running) {
            checkpointData(point).emplace(this);
        }
        return point;
    }

    void storeCheckpoint(CheckpointObject* point) {
        if (point && !takingSnapshot && !restoring && protectedAttempt == this &&
            m_isPracticeMode && session.mode == Mode::Running) {
            auto& data = checkpointData(point);
            if (!data || data->run != runId) data.emplace(this);
            if (studio().logging) log::info("Practice checkpoint at step {}", data->steps);
        }
        PlayLayer::storeCheckpoint(point);
    }

    void loadFromCheckpoint(CheckpointObject* point) {
        if (auto& display = m_fields->display) display->rewound();
        bool track = point && !restoring && protectedAttempt == this && session.active() && m_isPracticeMode;
        const bool wasRestoring = std::exchange(restoring, true);
        PlayLayer::loadFromCheckpoint(point);
        restoring = wasRestoring;
        if (!track) return;
        auto& data = checkpointData(point);
        if (!data || data->run != runId) {
            data.emplace(this);
            data->steps = 0;
            studio().message("This take starts at the practice checkpoint.");
        }
        if (resetting) loadedPoint = *data;
        else resumePoint(this, *data, data->steps / session.clock.subdivision, true);
    }

    void resetLevel() {
        if (auto& display = m_fields->display) display->reset();
        m_fields->trajectory.reset();
        const bool guarded = protectedAttempt == this;
        auto& p = studio();
        if (guarded && !restarting && p.video.capturing()) {
            p.video.reason = "Level restarted";
            trbot::stop();
        }
        if (guarded && !restarting && p.request == Studio::StopRun) {
            p.request = Studio::NonePending;
            finish(this, Mode::Stopped);
        }
        bool retry = guarded && session.active();
        if (retry) {
            releaseReplayInput(this);
            loadedPoint.reset();
        }
        bool wasResetting = std::exchange(resetting, true);
        PlayLayer::resetLevel();
        resetting = wasResetting;
        if (!guarded) return;
        if (retry && session.active()) {
            m_isTestMode = true;
            clearJumpQueue(this);
            if (loadedPoint && loadedPoint->run == runId) {
                auto restored = *loadedPoint;
                loadedPoint.reset();
                resumePoint(this, restored, restored.steps / session.clock.subdivision, true);
                return;
            }
            if (!restarting) {
                ++runId;
                music.seek.cancel();
                p.resumeAt(0, true);
                if (p.phase == Studio::Recording) snapshot();
                cutHold = p.phase == Studio::Recording && p.fromCursor;
                alignAfterRestore = p.phase == Studio::Recording;
                runSeed = slcSeed(session.macro.slcMeta);
                if (runSeed) m_randomSeed = runSeed;
                else runSeed = m_randomSeed;
            }
            reconcile = false;
            history.clear();
            session.restart();
            if (p.phase == Studio::Recording) session.timeline.offset = 0;
        } else {
            history.clear();
            if (p.phase == Studio::Idle && p.events.empty()) p.time = 0;
            m_isTestMode = priorTestMode;
            protectedAttempt = nullptr;
        }
    }

    void destroyPlayer(PlayerObject* player, GameObject* cause) {
        if (prediction::simulating(this)) {
            prediction::interceptDeath(player);
            return;
        }
        bool const watching = protectedAttempt == this && session.mode == Mode::Running;
        auto const percent = watching ? getCurrentPercent() : 0.f;
        const auto position = watching && studio().logging && player ? player->getPosition() : cocos2d::CCPoint{};
        PlayLayer::destroyPlayer(player, cause);
        if (watching && session.mode == Mode::Running &&
            (m_playerDied || (player && player->m_isDead))) {
            if (studio().recovering) {
                finish(this, Mode::Stopped, "Player died before the requested frame.");
                return;
            }
            if (studio().phase == Studio::Recording) {
                studio().retryPending = true;
                studio().pendingSteps = 0;
                session.mode = Mode::Died;
                releaseReplayInput(this);
                return;
            }
            session.died(player == m_player2 ? 2 : 1, percent);
            if (studio().video.capturing()) {
                studio().video.reason = "Player died";
                studio().video.frame.complete();
                studio().video.stop = true;
            }
            auto const& d = *session.lastDeath;
            if (studio().logging && (session.scanOffsets || session.attempt <= 3 || session.attempt % 20 == 0)) {
                log::info("Replay {} P{} died at {:.2f}% step {} input {} offset {} levelTime {:.4f} "
                          "handleButton count {} lastStep {} P1={} P2={}",
                    session.attempt, d.player, d.percent, d.step, d.cursor, d.offset, m_gameState.m_levelTime,
                    jumpTrace.count, jumpTrace.lastStep, jumpTrace.down[0], jumpTrace.down[1]);
                std::string recent;
                auto& events=session.macro.events;
                for (auto k=d.cursor>6 ? d.cursor-6 : 0; k<d.cursor && k<events.size(); ++k) {
                    const auto& e=events[k];
                    recent+=fmt::format(" {}:P{}:b{}{}",session.timeline.scheduledStep(e),1+int(e.p2),
                                        int(e.button),e.down ? "+" : "-");
                }
                log::info("Replay file {} | level {} | {} TPS | {}/{} events | seed {} | x {:.4f} y {:.4f} | warp {:.6f} | recent{}",
                    session.filename,session.levelID,session.tps(),d.cursor,events.size(),runSeed,
                    position.x,position.y,m_gameState.m_timeWarp,recent);
            }
            releaseReplayInput(this);
        }
    }

    void showRetryLayer() {
        if (protectedAttempt == this && session.mode == Mode::Died && studio().phase == Studio::Playing && !m_isPracticeMode) {
            Loader::get()->queueInMainThread([layer = static_cast<PlayLayer*>(this)] {
                if (PlayLayer::get() != layer) return;
                if (protectedAttempt == layer && session.mode == Mode::Died)
                    layer->resetLevelFromStart();
                else if (layer->m_playerDied) layer->showRetryLayer();
            });
            return;
        }
        PlayLayer::showRetryLayer();
    }

    void levelComplete() {
        if (prediction::simulating(this)) return;
        if (protectedAttempt == this) {
            m_isTestMode = true;
            if (session.active()) {
                session.bestPercent = 100.f;
                session.bestOffset = session.timeline.offset;
                if (studio().logging) log::info("Replay COMPLETE level {} attempt {} tick {} events {}/{} offset {} TPS {} levelTime {:.6f}",
                    session.levelID, session.attempt, session.timeline.step, session.timeline.cursor,
                    session.macro.events.size(), session.timeline.offset, session.tps(), m_gameState.m_levelTime);
                if (studio().phase == Studio::Recording)
                    endRecording(this, "Level complete. Save or cancel the take.");
                else {
                    finish(this, Mode::Completed);
                    studio().stop();
                }
            }
        }
        PlayLayer::levelComplete();
    }

    void leaveScene() {
        leaveBookmarks(this);
        if (protectedAttempt == this) {
            auto& p = studio();
            if (session.active()) {
                if (p.phase == Studio::Recording) endRecording(this, "Level closed. Save or cancel the take.");
                else {
                    finish(this,Mode::Stopped);
                    if (p.video.busy()) p.stop();
                    else p.prepareLevelEntry();
                }
            }
            protectedAttempt = nullptr;
            music.reset();
            restoreInterval();
        }
    }

    void onExit() {
        if (PauseTransition::current != this) leaveScene();
        PlayLayer::onExit();
    }

    void onQuit() {
        leaveBookmarks(this);
        if (studio().video.busy()) {
            studio().video.stop = true;
            studio().video.reason = "Level closed";
        }
        studio().leaveLevel();
        if (protectedAttempt == this && session.active() && studio().phase == Studio::Recording)
            endRecording(this, "Level closed. Save or cancel the take.");
        else if (session.active() || studio().phase == Studio::Playing) {
            finish(this, Mode::Stopped);
            studio().stop();
            studio().request = Studio::NonePending;
        }
        music.reset();
        restoreInterval();
        history.clear();
        loadedPoint.reset();
        studio().persist();
        PlayLayer::onQuit();
        if (protectedAttempt == this) protectedAttempt = nullptr;
    }

    void updateAttempts() {
        if (protectedAttempt != this || !m_level) return PlayLayer::updateAttempts();
        auto const before = m_level->m_attempts;
        PlayLayer::updateAttempts();
        m_level->m_attempts = before;
    }

    void dtCommitPlaytime() {
        if (protectedAttempt != this) PlayLayer::dtCommitPlaytime();
    }

    int dtBumpCell(int x, int y, int count) {
        return protectedAttempt == this ? 0 : PlayLayer::dtBumpCell(x, y, count);
    }
};

class $modify(TRBotPause, PauseLayer) {
    void goEdit() {
        if (auto* layer = PlayLayer::get(); layer && (layer == protectedAttempt || layer == bookmarkLayer))
            static_cast<TRBotPlay*>(layer)->leaveScene();
        PauseLayer::goEdit();
    }
};

class $modify(TRBotPausePlayer, PlayerObject) {
    void releaseAllButtons() {
        auto* layer = PauseTransition::current;
        if (layer && layer == protectedAttempt && session.mode == Mode::Running && !resetting && !restoring) {
            if ((this == layer->m_player1 && studio().preservePauseInput(0)) ||
                (this == layer->m_player2 && studio().preservePauseInput(1))) return;
        }
        PlayerObject::releaseAllButtons();
    }
};

class $modify(TRBotEditor, LevelEditorLayer) {
    struct Fields {
        std::optional<HitboxDisplay> display;
        TrajectoryDisplay trajectory;
        bool testing = false;
    };
    void playerTookDamage(PlayerObject* player) {
        if (prediction::simulating(this)) prediction::interceptDeath(player);
        else LevelEditorLayer::playerTookDamage(player);
    }
    void onPlaytest() {
        m_fields->testing = true;
        if (m_fields->display) m_fields->display->reset();
        m_fields->trajectory.reset();
        LevelEditorLayer::onPlaytest();
    }
    void onStopPlaytest() {
        m_fields->testing = false;
        LevelEditorLayer::onStopPlaytest();
    }
    bool shouldDrawDebugHitboxes() {
        auto& h = studio().hitboxes;
        return h.visible(m_playerDied) || LevelEditorLayer::shouldDrawDebugHitboxes();
    }
    bool shouldDrawHitboxTrail() {
        return !studio().hitboxes.enabled && LevelEditorLayer::shouldDrawHitboxTrail();
    }
    void updateDebugDraw() {
        auto& h = studio().hitboxes;
        if (!h.enabled) return LevelEditorLayer::updateDebugDraw();
        DebugStrokes scope(this,h.lineWidth);
        auto old = std::exchange(m_disablePlayerHitbox,true);
        LevelEditorLayer::updateDebugDraw();
        m_disablePlayerHitbox = old;
    }
    void sampleHitboxes(const HitboxOptions& h) {
        if (!m_fields->testing) return;
        auto& display = m_fields->display;
        if (!display) display.emplace();
        display->tick(this,h);
    }
    void drawOverlays() {
        m_fields->trajectory.draw(this,studio().trajectory,studio().hitboxes,m_fields->testing);
        auto& h = studio().hitboxes;
        auto& display = m_fields->display;
        if (h.enabled && !display) display.emplace();
        if (display) {
            display->drawEditor(this,h,m_fields->testing);
            if (!h.enabled) display.reset();
        }
    }
};

class $modify(TRBotInput, GJBaseGameLayer) {
    void visit() {
        auto* layer = PlayLayer::get();
        if (layer && this == static_cast<GJBaseGameLayer*>(layer))
            static_cast<TRBotPlay*>(layer)->drawOverlays();
        else if (auto* editor = LevelEditorLayer::get(); editor && this == static_cast<GJBaseGameLayer*>(editor))
            static_cast<TRBotEditor*>(editor)->drawOverlays();
        GJBaseGameLayer::visit();
    }

    void updateDebugDraw() {
        auto& h = studio().hitboxes;
        if (!h.visible(m_playerDied) || this != static_cast<GJBaseGameLayer*>(PlayLayer::get()))
            return GJBaseGameLayer::updateDebugDraw();
        DebugStrokes scope(this,h.lineWidth);
        const bool disabled = std::exchange(m_disablePlayerHitbox, true);
        GJBaseGameLayer::updateDebugDraw();
        m_disablePlayerHitbox = disabled;
    }

    void sampleTick() {
        const auto& h = studio().hitboxes;
        if (!h.enabled || !h.trail || !h.physics || restoring || resetting) return;
        if (auto* layer=PlayLayer::get(); layer && this==static_cast<GJBaseGameLayer*>(layer))
            static_cast<TRBotPlay*>(layer)->sampleHitboxes(h);
        else if (auto* editor=LevelEditorLayer::get(); editor && this==static_cast<GJBaseGameLayer*>(editor))
            static_cast<TRBotEditor*>(editor)->sampleHitboxes(h);
    }

    void processCommands(float dt, bool half, bool last) {
        GJBaseGameLayer::processCommands(dt,half,last);
        if (dt>0 && !half && currentStep.owner!=this) sampleTick();
    }

    double getModifiedDelta(float dt) {
        if (currentStep.owner != this) return GJBaseGameLayer::getModifiedDelta(dt);
        auto const savedRemainder = m_extraDelta;
        m_extraDelta = 0.;
        GJBaseGameLayer::getModifiedDelta(dt);
        m_extraDelta = savedRemainder;
        return currentStep.delta;
    }

    void update(float elapsed) {
        auto* layer = PlayLayer::get();
        if (!layer || static_cast<GJBaseGameLayer*>(layer) != this)
            return GJBaseGameLayer::update(elapsed);
        auto& p = studio();
        MeasureUpdate measure(p.updateProfile);
        if (layer == bookmarkLayer) {
            p.bookmarks.practice = layer->m_isPracticeMode;
            if (p.phase == Studio::Idle && !p.loaded)
                p.bookmarks.manualFrame = uint64_t(std::max(0., m_gameState.m_levelTime) * p.rate + .5);
        }
        if (!layer->m_isPaused && !currentStep.owner && !restarting && !m_levelEndAnimationStarted) {
            if (handleBookmarks(layer)) return;
            applyRequest(layer);
        }
        auto& video = p.video;
        const bool exporting = video.capturing();
        if (exporting && (video.frame.ready || video.stop)) return;
        if (!session.active() || protectedAttempt != layer) {
            bool stepping = p.phase == Studio::Idle && p.frameAdvance && !m_playerDied &&
                            !m_levelEndAnimationStarted && !layer->m_isPaused;
            if (stepping || (p.phase == Studio::Idle && p.speed != 1.f && !m_playerDied && !m_levelEndAnimationStarted)) {
                if (protectedAttempt != layer) {
                    priorTestMode = layer->m_isTestMode;
                    protectedAttempt = layer;
                }
                m_isTestMode = true;
                music.sync(layer, stepping || p.speed == 0.f);
                if (stepping) {
                    if (!p.pendingSteps) return;
                    if (p.events.empty()) rememberFrame(layer, p.frame(), true);
                    --p.pendingSteps;
                    currentStep = {this, 1.f / std::max(p.rate, 240), false};
                    GJBaseGameLayer::update(currentStep.delta);
                    sampleTick();
                    currentStep = {};
                    if (p.events.empty()) p.time += 1. / p.rate;
                    return;
                }
                if (!p.speed) return;
                return GJBaseGameLayer::update(elapsed * p.speed);
            }
            if (music.seek.pending()) music.sync(layer, false);
            else music.reset();
            return GJBaseGameLayer::update(elapsed);
        }
        if (exporting && m_levelEndAnimationStarted && !layer->m_isPaused) {
            GJBaseGameLayer::update(1.f / video.outputFPS);
            video.frame.complete();
            return;
        }
        if ((session.clicks.held[0] || session.clicks.held[1]) && !manualPlayback(layer, p))
            releaseClicks(layer);
        if (layer->m_isPaused || m_resumeTimer > 0) {
            session.clock.pause();
            return GJBaseGameLayer::update(elapsed);
        }
        if (session.mode == Mode::Died || m_playerDied || m_levelEndAnimationStarted) {
            session.clock.suspend();
            if (exporting) video.frame = {};
            return GJBaseGameLayer::update(elapsed);
        }
        if (currentStep.owner || (!exporting && !(elapsed > 0.f))) return;
        auto& clock = session.clock;
        auto const generation = session.generation;
        bool const freeze = !exporting && (p.paused || p.frameAdvance || p.editorFrozen || p.speed <= 0.f);
        bool const frameMode = !exporting && p.frameAdvance && !p.editorFrozen;
        session.speed = exporting ? 1.f : p.speed;
        updateInterval();
        if (frameMode && p.pendingSteps) music.seek.arm();
        if (!exporting) music.sync(layer, freeze || p.recovering);
        using WallClock = std::chrono::steady_clock;
        const auto start = WallClock::now();
        const double now = std::chrono::duration<double>(start.time_since_epoch()).count();
        const bool realPlayback = p.phase == Studio::Playing && p.timingOptions.realtime() &&
                                  !exporting && !freeze && !p.recovering;
        const auto previous = clock.lastTime;
        const auto firstStep = clock.steps;
        if (exporting) video.frame.begin(clock.budget, clock.rate, video.outputFPS);
        else if (freeze || p.recovering) clock.suspend();
        else clock.addFrame(elapsed, p.speed, p.timingOptions, now, realPlayback && session.mode == Mode::Starting);
        PresentationBatch presentation;
        auto* visuals = (exporting || realPlayback) ? &presentation : nullptr;
        const bool exhaustive = !exporting && p.timingOptions.exhaustive() && !freeze && !p.recovering;
        const bool fastSeek = p.recovering && p.fastSeek;
        const int sliceMs = exporting ? 40 : realPlayback ? (exhaustive ? 40 : 12) :
                            exhaustive ? 125 : fastSeek ? 50 : 20;
        const auto deadline = start + std::chrono::milliseconds(sliceMs);
        for (int i = 0; exporting || exhaustive || i < (fastSeek ? 8192 : 1024); ++i) {
            bool const catchingUp = p.recovering;
            if (freeze && !catchingUp && (!frameMode || !p.pendingSteps)) break;
            if (catchingUp || freeze) clock.budget = 1.;
            float const delta = clock.takeStep(m_gameState.m_timeWarp);
            if (!delta) {
                if (exporting) video.frame.complete();
                break;
            }
            if (frameMode) rememberFrame(layer, clock.tick());
            auto const oldCBS = m_clickBetweenSteps;
            auto const oldCOS = m_clickOnSteps;
            m_clickBetweenSteps = m_clickOnSteps = false;
            currentStep = {this, delta, false, visuals};
            GJBaseGameLayer::update(delta);
            bool delivered = currentStep.delivered;
            if (delivered) sampleTick();
            currentStep = {};
            m_clickBetweenSteps = oldCBS;
            m_clickOnSteps = oldCOS;
            if (exporting && !delivered) {
                clock.suspend();
                video.frame = {};
            }
            if (realPlayback && !delivered && session.mode == Mode::Starting) clock.suspend();
            if (protectedAttempt != layer || session.generation != generation ||
                session.mode != Mode::Running || m_playerDied || layer->m_isPaused ||
                m_levelEndAnimationStarted || m_resumeTimer > 0 || !delivered) break;
            if (p.publishFrame(clock.tick(), session.timeline.held[0], session.timeline.held[1])) {
                clock.suspend();
                if (auto* mark = p.bookmarks.find(std::exchange(p.bookmarks.rebuild, 0));
                    mark && mark->frame == clock.tick() && mark->key == p.bookmarkKey()) saveBookmark(layer);
                if (!exporting) music.sync(layer, freeze);
                if (!freeze && !exporting && p.timingOptions.realtime())
                    clock.lastTime = std::chrono::duration<double>(WallClock::now().time_since_epoch()).count();
                break;
            }
            if (frameMode && !catchingUp && clock.tickStart() && p.pendingSteps) --p.pendingSteps;
            if (exporting && video.frame.finishIfSpent(clock.due(m_gameState.m_timeWarp))) break;
            if ((realPlayback || (i & 15) == 15) && WallClock::now() >= deadline) break;
        }
        if (visuals && protectedAttempt == layer && session.generation == generation &&
            session.mode == Mode::Running && !m_playerDied && !m_levelEndAnimationStarted) {
            if (presentation.pending > 0) layer->postUpdate(presentation.flush());
            if (exporting) {
                video.work.ticks += clock.steps - firstStep;
                video.work.visualPasses += presentation.passes;
                if (video.frame.advancing) ++video.work.partialUpdates;
            }
            if (realPlayback && p.logging && clock.steps > firstStep) {
                const double ms = std::chrono::duration<double, std::milli>(WallClock::now()-start).count();
                const double gap = previous >= 0. ? 1000.*(now-previous) : 0.;
                static double lastLag = -1.;
                if ((ms >= 12. || gap >= 20. || clock.due(m_gameState.m_timeWarp)) && now-lastLag >= .5) {
                    lastLag = now;
                    log::info("Real Time level {} at {:.2f}% frame {} | gap {:.2f}ms update {:.2f}ms | "
                              "{} ticks {} visual passes | pending {:.2f}ms | true={} lowestFPS={}",
                        session.levelID, layer->getCurrentPercent(), clock.tick(), gap, ms,
                        clock.steps-firstStep, presentation.passes, 1000.*std::max(0.,clock.budget)/clock.rate,
                        exhaustive, p.timingOptions.lowestFPS);
                }
            }
        }
    }

    void handleButton(bool down, int button, bool p1) {
        if (prediction::simulating(this)) return;
        if (resetting || restoring) return GJBaseGameLayer::handleButton(down, button, p1);
        if (static_cast<GJBaseGameLayer*>(this) == protectedAttempt && session.active() && button == jump) {
            if (!dispatching) {
                auto& p = studio();
                int player = int(p1 == flippedButtons);
                if (p.phase == Studio::Playing) {
                    if (session.mode != Mode::Running || !manualPlayback(protectedAttempt, p) ||
                        !session.clicks.update(player, down, session.timeline)) return;
                } else {
                    if (!p.recovering && !p.capturingText) humanHeld[player] = down;
                    if (session.mode != Mode::Running || p.paused || p.recovering || p.editorFrozen || p.capturingText ||
                        !p.recordAt(session.clock.tick(), player, down)) return;
                    session.timeline.held[player] = down;
                }
            }
            if (session.mode == Mode::Running) {
                ++jumpTrace.count;
                jumpTrace.lastStep = session.timeline.step;
                jumpTrace.down[p1 ? 0 : 1] = down;
            }
        }
        GJBaseGameLayer::handleButton(down, button, p1);
    }

    void processQueuedButtons(float dt, bool clear) {
        auto* layer = protectedAttempt;
        if (resetting || restoring || static_cast<GJBaseGameLayer*>(this) != layer || !session.active())
            return GJBaseGameLayer::processQueuedButtons(dt, clear);

        if (m_startPosObject) {
            finish(layer, Mode::Stopped, "Start Pos is not supported. Use Practice checkpoints.");
            return GJBaseGameLayer::processQueuedButtons(dt, clear);
        }
        m_isTestMode = true;
        auto& p = studio();
        std::vector<std::pair<int, bool>> edges;
        const bool manual = manualPlayback(layer, p);
        const bool recording = p.phase == Studio::Recording && !p.recovering &&
                               !p.capturingText && session.clock.tick() >= p.recordStart;
        if (currentStep.owner == this && !currentStep.delivered && (manual || recording)) {
            for (auto const& c : m_queuedButtons) {
                int player = int(c.m_isPlayer2 != flippedButtons);
                if (c.m_button == PlayerButton::Jump && (manual || p.writes(player)))
                    edges.emplace_back(player, c.m_isPush);
            }
        }
        clearJumpQueue(this, session.mode == Mode::Died || p.recovering || m_playerDied);
        if (currentStep.owner != this || currentStep.delivered || session.mode == Mode::Died ||
            layer->m_isPaused || !m_started || m_playerDied ||
            m_levelEndAnimationStarted || dt <= 0.f)
            return GJBaseGameLayer::processQueuedButtons(dt, clear);

        currentStep.delivered = true;
        if (std::abs(dt - currentStep.delta) > currentStep.delta * 0.001f) {
            if (p.logging) log::warn("Physics dt mismatch: requested {:.9f}, received {:.9f}", currentStep.delta, dt);
            finish(layer, Mode::Stopped, "Physics step mismatch. Check other timing mods.");
            return GJBaseGameLayer::processQueuedButtons(dt, clear);
        }
        if (session.mode == Mode::Starting) {
            jumpTrace = {};
            session.mode = Mode::Running;
            ++session.attempt;
            updateInterval();
            if (p.logging && session.attempt == 1)
                log::info("Replay level {} at {} TPS, target {} FPS, origin {} dt {:.9f} flipped={} speed={} "
                          "file {} events {} seed {} lockFPS={} offset={}",
                    session.levelID, session.tps(), session.fps, m_gameState.m_currentProgress,
                    dt, flippedButtons, session.speed, session.filename, session.macro.events.size(),
                    runSeed, p.timingOptions.lockFPS, session.timeline.offset);
        }

        session.lastInputDt = dt;
        // queueButton takes isPlayer2, while handleButton takes isPlayer1.
        auto& clock = session.clock;
        if (reconcile) {
            reconcile = false;
            for (int i : {0, 1})
                for (int b : {1, 2, 3})
                    if (priorInputs.state(i, b) != session.timeline.state(i, b))
                        queueButton(b, session.timeline.state(i, b), bool(i) != flippedButtons, 0.);
        }
        if (clock.tickStart()) warpSampler.sample(p,clock.tick(),m_gameState.m_timeWarp);
        if (clock.tickStart() && !session.timeline.advance(session.macro, clock.tick(),
            [this](trbot::Event const& event) {
                if (!session.clicks.masks(event))
                    queueButton(event.button, event.down, event.p2 != flippedButtons, 0.0);
            })) {
            finish(layer, Mode::Stopped, "Playback lost sync with the game step.");
            return GJBaseGameLayer::processQueuedButtons(dt, clear);
        }
        if (manual) {
            for (auto [player, down] : edges)
                if (session.clicks.update(player, down, session.timeline))
                    queueButton(jump, down, bool(player) != flippedButtons, 0.);
        }
        if (p.phase == Studio::Recording && !p.recovering && clock.tick() >= p.recordStart) {
            auto record = [&](int player, bool down) {
                if (!p.recordAt(clock.tick(), player, down)) return;
                session.timeline.held[player] = down;
                queueButton(jump, down, bool(player) != flippedButtons, 0.);
            };
            if (cutHold || alignAfterRestore) {
                for (int i : {0, 1}) {
                    if (!p.writes(i)) continue;
                    bool requested = !cutHold && humanHeld[i];
                    if (p.held[i] != requested) record(i, requested);
                }
                cutHold = alignAfterRestore = false;
            }
            for (auto [player, down] : edges) {
                humanHeld[player] = down;
                record(player, down);
            }
        }
        ++clock.steps;
        if (p.logging && session.attempt == 1 && clock.steps % clock.rate == 0 && clock.steps / clock.rate <= 2)
            log::info("Replay check: {} steps in {:.6f} level seconds, {} events, {} handled",
                clock.steps, m_gameState.m_levelTime, session.timeline.cursor, jumpTrace.count);
        dispatching = true;
        GJBaseGameLayer::processQueuedButtons(dt, clear);
        dispatching = false;
    }
};

class $modify(TRBotProgress, GJGameLevel) {
    bool guarded() { return inPreview() && protectedAttempt->m_level == this; }

    void savePercentage(int percent, bool practice, int clicks, int attempts, bool valid) {
        if (!guarded()) GJGameLevel::savePercentage(percent, practice, clicks, attempts, valid);
    }

    void saveNewScore(int value, int type, int ticks, int clicks, int coins, std::string inputs, bool save) {
        if (!guarded()) GJGameLevel::saveNewScore(value, type, ticks, clicks, coins, inputs, save);
    }

    void dtBumpRun(std::string& run, int a, int b) {
        if (!guarded()) GJGameLevel::dtBumpRun(run, a, b);
    }

    void dtBumpBucket(std::string& bucket, int n) {
        if (!guarded()) GJGameLevel::dtBumpBucket(bucket, n);
    }

    void dtAppendOrder(std::string& order, int n, bool flag) {
        if (!guarded()) GJGameLevel::dtAppendOrder(order, n, flag);
    }
};

class $modify(TRBotStats, GameStatsManager) {
    void incrementStat(char const* key, int amount) {
        if (!prediction::simulating() && !inPreview()) GameStatsManager::incrementStat(key, amount);
    }
};

class $modify(TRBotAchievements, GameManager) {
    void reportAchievementWithID(char const* key, int percent, bool quiet) {
        if (!prediction::simulating() && !inPreview()) GameManager::reportAchievementWithID(key, percent, quiet);
    }
};

class $modify(TRBotAwards, AchievementManager) {
    void reportAchievementWithID(char const* key, int percent, bool quiet) {
        if (!prediction::simulating() && !inPreview()) AchievementManager::reportAchievementWithID(key, percent, quiet);
    }
};

$on_mod(Loaded) { setupUI(); }
