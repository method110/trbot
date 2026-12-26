#pragma once
#include <algorithm>
#include <cmath>
#include <cstdint>
#include <filesystem>
#include <string>
#include <vector>
#include "arguments.hpp"

namespace trbot::video {
namespace fs = std::filesystem;
enum EncoderType { Auto, Nvidia, Cpu };
enum EndPoint { Level, LastInput, Tail, Duration };
enum ScaleMode { Fit, Crop, Stretch };
enum Preset { Fastest, Balanced, Quality };
enum RateControl { ConstantQuality, TargetBitrate };
struct Options {
    int height = 1080, fps = 60, encoder = Auto, qp = 20, end = Level;
    int customWidth = 0, scale = Fit, preset = Fastest, control = ConstantQuality;
    int mbps = 24, keyframeSeconds = 0, tailSeconds = 2, durationSeconds = 60;
    bool fastStart = false;
    int maxMbps = 0, bufferMb = 0;
    bool audio = false;
    int audioKbps = 192, volume = 100, delayMs = 0;
    std::string arguments, audioFile;
    bool operator==(const Options&) const = default;
    std::string error() const {
        if (control == TargetBitrate && maxMbps && maxMbps < mbps) return "Max bitrate must be at least the target.";
        return argumentsError(arguments);
    }
    int width() const { return customWidth ? customWidth : height * 16 / 9; }
    static bool validSize(int w, int h) {
        return w >= 128 && w <= 4096 && h >= 128 && h <= 4096 &&
               w % 2 == 0 && h % 2 == 0 && w * h <= 4096 * 2160;
    }
    bool valid() const {
        return height >= 128 && height <= 4096 && validSize(width(), height) &&
            fps >= 1 && fps <= 480 && encoder >= Auto && encoder <= Cpu && qp >= 1 && qp <= 51 &&
            end >= Level && end <= Duration && scale >= Fit && scale <= Stretch &&
            preset >= Fastest && preset <= Quality && control >= ConstantQuality && control <= TargetBitrate &&
            mbps >= 1 && mbps <= 500 && keyframeSeconds >= 0 && keyframeSeconds <= 60 &&
            tailSeconds >= 1 && tailSeconds <= 600 && durationSeconds >= 1 && durationSeconds <= 86400 &&
            maxMbps >= 0 && maxMbps <= 1000 && bufferMb >= 0 && bufferMb <= 2000 &&
            audioKbps >= 32 && audioKbps <= 512 && volume >= 0 && volume <= 200 &&
            delayMs >= -600000 && delayMs <= 600000 && audioFile.size() <= 4096 &&
            audioFile.find_first_of("\r\n\"") == audioFile.npos && error().empty();
    }
};

struct AudioSource {
    fs::path file;
    double startSeconds = 0;
};
struct Profile {
    std::string name;
    Options options;
};

inline void writeOptions(std::ostream& out, const Options& v) {
    out << v.height << ' ' << v.fps << ' ' << v.encoder << ' ' << v.qp << ' ' << v.end
        << ' ' << v.customWidth << ' ' << v.scale << ' ' << v.preset << ' ' << v.control << ' ' << v.mbps
        << ' ' << v.keyframeSeconds << ' ' << v.tailSeconds << ' ' << v.durationSeconds << ' ' << v.fastStart
        << ' ' << v.maxMbps << ' ' << v.bufferMb << ' ' << v.audio << ' ' << v.audioKbps << ' ' << v.volume
        << ' ' << v.delayMs << ' ' << std::quoted(v.arguments) << ' ' << std::quoted(v.audioFile) << '\n';
}
inline bool readOptions(std::istream& in, Options& v) {
    v = {};
    if (!(in >> v.height >> v.fps >> v.encoder >> v.qp >> v.end)) return false;
    in >> std::ws;
    if (in.eof()) return v.valid();
    if (!(in >> v.customWidth >> v.scale >> v.preset >> v.control >> v.mbps >> v.keyframeSeconds
          >> v.tailSeconds >> v.durationSeconds >> v.fastStart)) return false;
    in >> std::ws;
    if (in.eof()) return v.valid();
    return (in >> v.maxMbps >> v.bufferMb >> v.audio >> v.audioKbps >> v.volume >> v.delayMs
            >> std::quoted(v.arguments) >> std::quoted(v.audioFile)) && v.valid();
}

struct BlitArea {
    int sx = 0, sy = 0, dx = 0, dy = 0;
};
inline BlitArea blitArea(int sw, int sh, int w, int h, int mode) {
    if (mode == Stretch) return {};
    if (mode == Crop) {
        const double factor = std::min(double(sw) / w, double(sh) / h);
        return {(sw - int(std::round(w * factor))) / 2, (sh - int(std::round(h * factor))) / 2};
    }
    const double factor = std::min(double(w) / sw, double(h) / sh);
    return {0, 0, (w - int(std::round(sw * factor))) / 2, (h - int(std::round(sh * factor))) / 2};
}

struct File { std::string name; bool present; };
struct Dependencies {
    std::vector<File> files;
    std::string error;
    bool ready() const {
        return !files.empty() && error.empty() &&
            std::all_of(files.begin(), files.end(), [](const File& f) { return f.present; });
    }
};
Dependencies inspect(const fs::path& gameDir);

struct Frame {
    bool advancing = false, ready = false;
    void begin(double& budget, unsigned rate, int fps) {
        if (!advancing && !ready) {
            budget += double(rate) / fps;
            advancing = true;
        }
    }
    void complete() { advancing = false; ready = true; }
    bool finishIfSpent(bool anotherTickDue) {
        if (!anotherTickDue) complete();
        return ready;
    }
};

enum class Phase { Idle, Armed, Preparing, Rendering, Finishing, Saved, Failed };
struct State {
    Options options;
    std::vector<Profile> profiles;
    Dependencies deps;
    Phase phase = Phase::Idle;
    bool rescan = true, openFolder = false, revealFile = false, start = false, stop = false;
    bool completed = false;
    bool inLevel = false, paused = false;
    std::uint64_t frames = 0, lastInput = 0;
    struct {
        std::uint64_t ticks = 0, visualPasses = 0, partialUpdates = 0, blockedCaptures = 0;
    } work;
    double speed = 0, progress = 0;
    Frame frame;
    std::string codec, detail, filename, reason;
    int outputFPS = 60;
    bool busy() const { return phase >= Phase::Armed && phase <= Phase::Finishing; }
    bool capturing() const { return phase == Phase::Rendering; }
    const char* status() const {
        switch (phase) {
            case Phase::Armed: return "Waiting";
            case Phase::Preparing: return "Preparing";
            case Phase::Rendering: return paused ? "Paused" : "Rendering";
            case Phase::Finishing: return "Finishing";
            case Phase::Saved: return "Saved";
            case Phase::Failed: return "Failed";
            default: return "Ready";
        }
    }
    bool reachedEnd(bool inputsDone) {
        if (options.end == Duration) return frames >= std::uint64_t(outputFPS) * options.durationSeconds;
        if (!inputsDone || options.end == Level) return false;
        if (!lastInput) lastInput = frames;
        return options.end == LastInput || frames >= lastInput + options.tailSeconds * outputFPS;
    }
    void updateProgress(float levelPercent, double ticks, double lastTick, unsigned rate) {
        double fraction = levelPercent / 100.;
        if (options.end == Duration) fraction = double(frames) / (outputFPS * options.durationSeconds);
        if ((options.end == LastInput || options.end == Tail) && lastTick > 0 && rate) {
            double tail = options.end == Tail ? options.tailSeconds * outputFPS : 0.;
            fraction = lastInput ? double(frames) / (lastInput + tail)
                                 : ticks / (lastTick + tail * rate / outputFPS);
        }
        if (std::isfinite(fraction)) progress = std::max(progress, std::min(.99, fraction));
    }
};
}
