#include "../src/render/encoder.hpp"
#include "../src/render/pixels.hpp"
#include "../src/playback/playback_clock.hpp"
#include "../src/playback/timeline.hpp"
#include <chrono>
#include <cstdlib>
#include <iostream>
#include <cstring>

using namespace trbot;
using namespace video;
using namespace std::chrono;
static void check(bool valid, const char* text) {
    if (!valid) { std::cerr << "FAIL " << text << '\n'; std::exit(1); }
}
static void packing() {
    if (!supportsNV12Packing()) return;
    constexpr int w=16, h=4;
    std::uint8_t input[w*h*4], out[w*h*3/2];
    unsigned seed = 193;
    for (auto& channel : input) {
        seed = 1664525u * seed + 1013904223u;
        channel = std::uint8_t(seed >> 24);
    }
    for (int i=0; i<w; ++i) {
        for (int c=0; c<4; ++c)
            input[4*i+c] = input[4*(i+w)+c] = ((i/2) & (1<<c)) ? 255 : 0;
    }
    packNV12(input,out,w,h);
    for (int i=0; i<w*h; ++i) {
        const auto* p = input+4*i;
        check(out[i] == 16 + ((25*p[0]+129*p[1]+66*p[2]+128)>>8), "NV12 luma and row order");
        if ((i%w)%2 || (i/w)%2) continue;
        auto avg = [&](int c) {
            int left = (p[c]+p[c+4*w]+1)/2;
            int right = (p[c+4]+p[c+4*w+4]+1)/2;
            return (left+right+1)/2;
        };
        const int b=avg(0), g=avg(1), r=avg(2), j=w*h+i/w/2*w+i%w;
        check(out[j] == (112*b-74*g-38*r+32896)/256 &&
              out[j+1] == (-18*b-94*g+112*r+32896)/256, "NV12 chroma and channel order");
    }
}
static void simulateExport(const Macro& macro, int frames, float warp, int slice, bool report = false) {
    constexpr int fps = 60;
    PlaybackClock clock;
    clock.reset(macro.fps);
    Timeline timeline;
    std::size_t delivered = 0;
    std::uint64_t passes = 0;
    double presented = 0.;
    for (int n = 1; n <= frames; ++n) {
        Frame frame;
        do {
            double before = clock.budget;
            bool partial = frame.advancing;
            frame.begin(clock.budget, clock.rate, fps);
            if (partial) check(clock.budget == before, "resume partial frame without charging it twice");
            PresentationBatch visual;
            for (int i = 0; i < slice; ++i) {
                float dt = clock.takeStep(warp);
                if (!dt) { frame.complete(); break; }
                if (clock.tickStart()) {
                    check(timeline.advance(macro,clock.tick(),[&](const Event& e) {
                        check(e.frame == clock.tick() && e == macro.events.at(delivered++),
                              "unchanged export event and tick");
                    }), "ordered physics ticks");
                }
                ++clock.steps;
                bool more = clock.due(warp);
                if (!visual.defer(dt,more)) presented += visual.flush();
                if (frame.finishIfSpent(more)) break;
            }
            if (visual.pending) presented += visual.flush();
            passes += visual.passes;
            if (frame.advancing) {
                check(clock.due(warp), "deadline at final tick marks frame ready");
                clock.pause();
            }
        } while (frame.advancing);
        auto budget = clock.budget;
        frame.begin(clock.budget,clock.rate,fps);
        check(frame.ready && !frame.advancing && clock.budget == budget, "encoder wait freezes export");
        check(clock.steps == std::uint64_t(n)*clock.rate*(warp == .5f ? 2 : 1)/fps,
              "unchanged physics count on each frame");
        check(std::abs(presented - clock.steps*double(warp)/clock.rate) < n * 1.e-6,
              "all elapsed simulation time reaches presentation");
    }
    check(delivered == macro.events.size(), "all inputs consumed");
    if (macro.fps == 1800 && warp == 1 && slice >= 30)
        check(passes == frames && clock.steps == frames*30ull, "one visual pass per 30 ticks");
    if (report) std::cout << macro.fps << " TPS, " << frames << " frames, " << clock.steps
                          << " ticks, " << passes << " visual passes, " << delivered << " inputs\n";
}

static void timing() {
    for (unsigned rate : {1038, 1800, 52860})
        for (float warp : {1.f, .5f})
            for (int slice : {16, 30, 4096})
                simulateExport({rate, {{0,true,false},{29,false,false},{30,true,true},{rate-1,false,true}}},
                               60,warp,slice);
    PlaybackClock playback;
    playback.reset(240);
    playback.addTime(1./240,12.75f);
    check(std::abs(playback.budget-12.75)<.001, "typed playback speed above slider range");
    for (unsigned rate : {60, 161, 240, 1038, 52860}) for (int fps : {30, 60, 120, 240}) {
        PlaybackClock clock;
        clock.reset(rate);
        for (int n = 1; n <= 2 * fps; ++n) {
            Frame frame;
            frame.begin(clock.budget, clock.rate, fps);
            frame.begin(clock.budget, clock.rate, fps);
            while (clock.takeStep(1)) ++clock.steps;
            frame.complete();
            frame.begin(clock.budget, clock.rate, fps);
            check(clock.steps == std::uint64_t(n) * clock.rate / fps, "fixed export cadence");
        }
    }
    State s;
    s.options.end = Tail;
    for (s.frames = 1; s.frames < 130; ++s.frames)
        check(!s.reachedEnd(s.frames >= 10), "wait for final input and two second tail");
    check(s.reachedEnd(true), "finish tail");
    State cut;
    cut.options.end = LastInput;
    cut.frames = 8;
    check(!cut.reachedEnd(false) && cut.reachedEnd(true), "stop at last input");
    State progress;
    progress.updateProgress(37, 0, 0, 240);
    check(progress.progress == .37, "level progress");
    progress.options.end = LastInput;
    progress.updateProgress(0, 120, 240, 240);
    check(progress.progress == .5, "macro progress");
    progress.options.end = Duration;
    progress.options.durationSeconds = 4;
    progress.frames = 180;
    progress.updateProgress(0,0,0,240);
    check(progress.progress == .75 && !progress.reachedEnd(true), "duration progress");
    progress.frames = 240;
    check(progress.reachedEnd(false), "duration cutoff independent of inputs");
    auto fit = blitArea(800,600,1920,1080,Fit);
    auto crop = blitArea(800,600,1920,1080,Crop);
    auto stretch = blitArea(800,600,1920,1080,Stretch);
    check(fit.dx == 240 && crop.sy == 75 && !stretch.dx && !stretch.sy, "scaling choices");
    check(Options::validSize(720,1280) && !Options::validSize(721,1280) &&
          !Options::validSize(4096,4096), "custom resolution validation");
    Options invalid;
    invalid.fps = 0;
    check(!invalid.valid(), "invalid frame rate");
    invalid = {};
    invalid.height = 100000;
    check(!invalid.valid(), "reject oversized buffers");
}

int main(int argc, char** argv) {
    packing();
    timing();
    if (argc >= 3 && std::string_view(argv[1]) == "--replay") {
        for (int i = 2; i < argc; ++i) {
            auto result = loadMacro(argv[i]);
            check(std::holds_alternative<Macro>(result), "load replay for export simulation");
            auto const& m = std::get<Macro>(result);
            check(!m.events.empty() && m.fps, "non-empty replay");
            const auto frames = ((m.events.back().frame+1)*60 + m.fps-1) / m.fps;
            check(frames <= 60*3600, "test replay duration up to an hour");
            simulateExport(m,int(frames),1.f,4096,true);
        }
        return 0;
    }
    std::string overrideCodec;
    check(argumentsError("-c:v libx264 -preset slow -c:a aac",nullptr,false,&overrideCodec).empty() &&
          overrideCodec == "libx264","custom encoder uses matching defaults");
    check(argumentsError("-preset fast -metadata \"title=Night run\" -vf eq=contrast=1.1").empty(), "quoted options");
    for (auto line : {"-i song.wav","-y","extra.mp4","-vf movie=extra.mp4","-tune","-preset \"oops"})
        check(!argumentsError(line).empty(), "reject extra inputs, outputs and incomplete values");
    if (argc == 1) { std::cout << "Render timing passed\n"; return 0; }
    const bool custom = argc == 4 && std::string_view(argv[3]) == "--custom";
    const bool audio = argc == 4 && std::string_view(argv[3]) == "--audio";
    check(argc == 3 || custom || audio, "expected FFmpeg directory and output directory, optionally --custom or --audio");
    fs::path game = fs::absolute(argv[1]), out = fs::absolute(argv[2]);
    check(!inspect(out).ready(), "empty folder must fail inspection");
    auto deps = inspect(game);
    for (auto& f : deps.files) std::cout << f.name << " " << (f.present ? "OK" : "missing") << '\n';
    check(deps.ready(), "FFmpeg available");
    for (int mode : {Auto, Cpu}) {
        Options opt;
        opt.encoder = mode;
        if (mode == Cpu) opt.height = 720;
        if (custom || audio) {
            opt.customWidth = 1024;
            opt.height = 768;
            opt.fps = 75;
            opt.preset = Balanced;
            opt.control = TargetBitrate;
            opt.mbps = 12;
            opt.keyframeSeconds = 1;
            opt.fastStart = true;
        }
        const int count = 120;
        if (audio) {
            opt.audio = true;
            opt.audioKbps = 160;
            opt.volume = 70;
            opt.maxMbps = 16;
            opt.bufferMb = 24;
            opt.delayMs = mode == Cpu ? 300 : -100;
            opt.arguments = "-metadata \"title=TRBot test\" -bf 0 -c:a aac";
            if (mode == Cpu) opt.arguments += " -c:v libx264";
        }
        Encoder encoder(game, out, opt, {out / "test noise.wav", .1});
        auto begin = steady_clock::now(), deadline = begin + seconds(45);
        auto wait = [&] {
            check(steady_clock::now() < deadline, "encoder timeout");
            if (encoder.status() == Encoder::Failed) check(false, encoder.error().c_str());
            std::this_thread::sleep_for(milliseconds(1));
        };
        while (encoder.status() != Encoder::Ready) wait();
        auto first = steady_clock::now();
        for (int n = 0; n < count; ++n) {
            unsigned char* pixels = nullptr;
            while (!(pixels = encoder.acquire())) wait();
            memset(pixels, n * 2, opt.width() * opt.height * 4);
            memset(pixels, 255, opt.width() * 8 * 4);
            encoder.submit();
        }
        encoder.finish();
        while (encoder.status() != Encoder::Done) wait();
        double elapsed = duration<double>(steady_clock::now() - first).count();
        check(fs::file_size(encoder.output()) > 0, "saved MP4");
        std::cout << encoder.output() << ' ' << (encoder.codec() == Nvidia ? "NVENC" : "CPU")
                  << " FPS " << count / elapsed << " including flush, total "
                  << duration<double>(steady_clock::now() - begin).count() << " sec\n";
    }
}
