#include <Geode/Geode.hpp>
#include <Geode/modify/CCScheduler.hpp>
#include <Geode/utils/file.hpp>
#include "render.hpp"
#include "../render/capture.hpp"
#include "../ui/studio.hpp"
#include "../playback/replay.hpp"
#include <chrono>

using namespace geode::prelude;

namespace trbot::video {
namespace {
using Clock = std::chrono::steady_clock;
AudioSource localTrack(PlayLayer* layer, const fs::path& game, const Options& options) {
    if (!options.audio) return {};
    if (!options.audioFile.empty()) return {fs::path(ui::toWide(options.audioFile)),0};
    if (!layer->m_level) return {};
    auto name = layer->m_level->getAudioFileName();
    const auto song = layer->m_level->m_songID;
    if (name.empty() && song<=0) return {};
    auto local = song>0 ? MusicDownloadManager::sharedState()->pathForSong(song) : std::string{};
    auto resolved = CCFileUtils::sharedFileUtils()->fullPathForFilename(name.c_str(),false);
    auto path = fs::path(ui::toWide(name));
    for (auto& candidate : {fs::path(ui::toWide(resolved)),path,game/"Resources"/path,game/path,fs::path(ui::toWide(local))}) {
        std::error_code ec;
        if (fs::is_regular_file(candidate,ec))
            return {fs::absolute(candidate),layer->m_levelSettings ? layer->m_levelSettings->m_songOffset : 0.};
    }
    return {};
}
struct Export {
    Capture capture;
    std::unique_ptr<Encoder> encoder;
    Clock::time_point started;
    std::string failure;
    bool closed = false;

    void finish(ui::Studio& p) {
        auto& v = p.video;
        const bool running = v.capturing();
        v.phase = Phase::Finishing;
        v.stop = false;
        if (running && p.phase == ui::Studio::Playing) trbot::stop();
        if (!encoder) {
            v.phase = Phase::Idle;
            v.detail = "Render canceled.";
        }
    }

    void update(ui::Studio& p, bool visible) {
        auto& v = p.video;
        if (!visible && !v.busy() && !v.start && !v.openFolder && !v.revealFile) return;
        static const fs::path game(dirs::getGameDir().native());
        const auto output = p.directory / "renders";
        auto* layer = PlayLayer::get();
        v.inLevel = layer != nullptr;
        v.paused = layer && layer->m_isPaused;
        if (std::exchange(v.openFolder, false)) {
            std::error_code ec;
            fs::create_directories(output, ec);
            if (ec || !geode::utils::file::openFolder(ui::utf8(output)))
                v.detail = "Cannot open the renders folder.";
        }
        if (std::exchange(v.revealFile, false) && !v.filename.empty()) {
            std::error_code ec;
            auto path = output / ui::toWide(v.filename);
            if (!fs::is_regular_file(path, ec)) v.detail = "The video was moved or deleted.";
            else if (!geode::utils::file::openFolder(ui::utf8(path))) v.detail = "Cannot show the video in Explorer.";
            else v.detail = v.reason;
        }
        if (v.rescan || v.start) {
            v.deps = inspect(game);
            v.rescan = false;
        }
        if (std::exchange(v.start, false) && p.canRender()) {
            if (p.phase == ui::Studio::Playing || p.request == ui::Studio::StopRun ||
                session.active()) trbot::stop();
            v.phase = Phase::Armed;
            v.stop = false;
            v.frames = v.lastInput = 0;
            v.frame = {};
            v.work = {};
            v.outputFPS = v.options.fps;
            v.speed = v.progress = 0;
            v.completed = false;
            v.detail.clear();
            v.reason.clear();
            v.filename.clear();
            v.codec.clear();
            failure.clear();
            closed = false;
        }
        if (!v.busy()) return;
        if (v.phase == Phase::Armed) {
            if (v.stop) return finish(p);
            if (!layer || !layer->isRunning() || layer->m_isPaused || layer->m_levelEndAnimationStarted) return;
            if (p.events.empty() || p.phase != ui::Studio::Idle) {
                v.phase = Phase::Failed;
                v.detail = "Check the loaded macro or finish recording first.";
                return;
            }
            if (layer->m_isPracticeMode || layer->m_startPosObject) {
                v.phase = Phase::Failed;
                v.detail = "Use normal mode without a Start Pos.";
                return;
            }
            try { encoder = std::make_unique<Encoder>(game, output, v.options, localTrack(layer,game,v.options)); }
            catch (...) {
                v.phase = Phase::Failed;
                v.detail = "Could not start the encoding thread.";
                return;
            }
            v.phase = Phase::Preparing;
        }
        const auto status = encoder->status();
        if (status == Encoder::Failed) {
            failure = encoder->error();
            v.stop = true;
        }
        if (!layer || layer->m_isPracticeMode) v.stop = true;
        if (v.phase == Phase::Preparing && !v.stop && status == Encoder::Ready && !v.paused) {
            if (!capture.open(v.options)) {
                failure = "Could not allocate OpenGL buffers. Try 720p.";
                v.stop = true;
            } else {
                v.codec = encoder->codec() == Nvidia ? "NVENC" : "CPU";
                v.phase = Phase::Rendering;
                started = Clock::now();
                p.seek(0);
                p.play();
            }
        }
        if (v.capturing()) {
            if (!capture.drain(*encoder, false)) failure = "GPU readback failed.";
            if (v.frame.ready && !v.paused && capture.full()) ++v.work.blockedCaptures;
            if (v.frame.ready && !v.paused && !capture.full() && failure.empty() && layer) {
                if (!capture.enqueue()) failure = "Could not capture the game framebuffer.";
                else {
                    ++v.frames;
                    v.frame = {};
                    if (v.reachedEnd(session.timeline.cursor >= session.macro.events.size())) {
                        v.stop = true;
                        v.completed = true;
                        v.reason = v.options.end == Duration ? "Duration reached" : "End of macro";
                    }
                    double lastTick = session.macro.events.empty() ? 0. :
                        double(session.timeline.scheduledStep(session.macro.events.back())) + 1.;
                    v.updateProgress(v.options.end == Level ? layer->getCurrentPercent() : 0.f,
                                     double(session.clock.tick()), lastTick, session.tps());
                    double seconds = std::chrono::duration<double>(Clock::now() - started).count();
                    if (seconds > 0) v.speed = v.frames / (v.outputFPS * seconds);
                }
            }
            if (!failure.empty()) v.stop = true;
        }
        if (v.stop && v.phase != Phase::Finishing) finish(p);
        if (v.phase != Phase::Finishing) return;
        if (!closed) {
            if (failure.empty() && !capture.drain(*encoder, true)) failure = "GPU readback failed.";
            if (failure.empty() && !capture.empty()) return;
            capture.close();
            encoder->finish();
            closed = true;
        }
        if (status != Encoder::Done && status != Encoder::Failed) return;
        if (!failure.empty()) {
            v.phase = Phase::Failed;
            v.detail = failure;
        } else if (v.frames) {
            v.phase = Phase::Saved;
            if (v.completed) v.progress = 1.;
            else if (v.reason.empty()) v.reason = "Stopped early";
            v.filename = ui::utf8(encoder->output().filename());
            v.detail = v.reason;
            if (p.logging) {
                log::info("Saved {} frames with {} at {} FPS | capture {:.2f}x | {} ticks, {} visual passes, "
                          "{} partial updates, {} waits for the encoder",
                          v.frames, v.codec, v.outputFPS, v.speed, v.work.ticks, v.work.visualPasses,
                          v.work.partialUpdates, v.work.blockedCaptures);
            }
        } else {
            v.phase = Phase::Idle;
            v.detail = "Stopped before the first frame.";
        }
        encoder.reset();
    }
};
}
void present(ui::Studio& panel, bool visible) {
    static Export job;
    job.update(panel, visible);
}
}

class $modify(TRBotVideoScheduler, CCScheduler) {
    void update(float dt) {
        auto& v = trbot::ui::studio().video;
        if (v.capturing() && !v.stop) {
            auto* layer = PlayLayer::get();
            if (layer && !layer->m_isPaused && !layer->m_playerDied)
                dt = (v.frame.ready || v.frame.advancing) ? 0.f : 1.f / v.outputFPS;
        }
        CCScheduler::update(dt);
    }
};
