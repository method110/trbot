#include "encoder.hpp"
#include "pixels.hpp"
#ifndef NOMINMAX
#define NOMINMAX
#endif
#include <windows.h>
#include <cstdio>
#include <chrono>

namespace trbot::video {
namespace {
using std::wstring;
using std::to_wstring;

struct Handle {
    HANDLE value = nullptr;
    Handle() = default;
    Handle(Handle const&) = delete;
    ~Handle() { reset(); }
    bool valid() const { return value && value != INVALID_HANDLE_VALUE; }
    void reset() {
        if (valid()) CloseHandle(value);
        value = nullptr;
    }
};

struct Process {
    Handle process, input;
    bool launch(const fs::path& exe, wstring args, HANDLE errors) {
        SECURITY_ATTRIBUTES sa{sizeof(sa), nullptr, TRUE};
        Handle reader;
        if (!CreatePipe(&reader.value, &input.value, &sa, 8 * 1024 * 1024) ||
            !SetHandleInformation(input.value, HANDLE_FLAG_INHERIT, 0)) return false;
        STARTUPINFOEXW si{};
        si.StartupInfo.cb = sizeof(si);
        si.StartupInfo.dwFlags = STARTF_USESTDHANDLES;
        si.StartupInfo.hStdInput = reader.value;
        si.StartupInfo.hStdOutput = si.StartupInfo.hStdError = errors;
        SIZE_T size = 0;
        InitializeProcThreadAttributeList(nullptr, 1, 0, &size);
        std::vector<unsigned char> storage(size);
        si.lpAttributeList = reinterpret_cast<LPPROC_THREAD_ATTRIBUTE_LIST>(storage.data());
        if (!InitializeProcThreadAttributeList(si.lpAttributeList, 1, 0, &size)) return false;
        HANDLE handles[] = {reader.value, errors};
        PROCESS_INFORMATION pi{};
        auto cmd = L"\"" + exe.native() + L"\" -hide_banner -loglevel error -nostdin -n " + args;
        bool launched = UpdateProcThreadAttribute(si.lpAttributeList, 0, PROC_THREAD_ATTRIBUTE_HANDLE_LIST,
                handles, sizeof(handles), nullptr, nullptr) &&
            CreateProcessW(exe.c_str(), cmd.data(), nullptr, nullptr, TRUE,
                CREATE_NO_WINDOW | EXTENDED_STARTUPINFO_PRESENT, nullptr, exe.parent_path().c_str(), &si.StartupInfo, &pi);
        DeleteProcThreadAttributeList(si.lpAttributeList);
        if (!launched) return false;
        process.value = pi.hProcess;
        CloseHandle(pi.hThread);
        return true;
    }
    bool wait(DWORD timeout) {
        input.reset();
        if (WaitForSingleObject(process.value, timeout) != WAIT_OBJECT_0) {
            TerminateProcess(process.value, 1);
            WaitForSingleObject(process.value, 2000);
            return false;
        }
        DWORD result = 1;
        return GetExitCodeProcess(process.value, &result) && result == 0;
    }
};

wstring dimensions(const Options& opt) { return to_wstring(opt.width()) + L"x" + to_wstring(opt.height); }
wstring codecArgs(int codec, const Options& opt) {
    constexpr const wchar_t* gpu[] = {L"p1", L"p4", L"p6"};
    constexpr const wchar_t* cpu[] = {L"ultrafast", L"veryfast", L"medium"};
    wstring args = codec == Nvidia ? wstring(L" -c:v h264_nvenc -preset ") + gpu[opt.preset]
                                   : wstring(L" -c:v libx264 -pix_fmt yuv420p -preset ") + cpu[opt.preset];
    if (opt.control == TargetBitrate) {
        if (codec == Nvidia) args += L" -rc vbr";
        args += L" -b:v " + to_wstring(opt.mbps) + L"M";
        if (opt.maxMbps) args += L" -maxrate " + to_wstring(opt.maxMbps) + L"M";
        if (opt.maxMbps || opt.bufferMb)
            args += L" -bufsize " + to_wstring(opt.bufferMb ? opt.bufferMb : opt.maxMbps*2) + L"M";
    } else args += (codec == Nvidia ? L" -rc constqp -qp " : L" -crf ") + to_wstring(opt.qp);
    if (opt.keyframeSeconds) args += L" -g " + to_wstring(opt.fps * opt.keyframeSeconds);
    return args;
}
wstring extraArgs(const Options& opt, bool audio = false) {
    std::string parsed;
    argumentsError(opt.arguments,&parsed,audio);
    if (parsed.empty()) return {};
    int n = MultiByteToWideChar(CP_UTF8,0,parsed.c_str(),int(parsed.size()),nullptr,0);
    wstring result(n,0);
    MultiByteToWideChar(CP_UTF8,0,parsed.c_str(),int(parsed.size()),result.data(),n);
    return result;
}
wstring audioArgs(const Options& opt, const AudioSource& source, uint64_t frames) {
    const auto ms = std::llround(source.startSeconds*1000)-opt.delayMs;
    wstring args;
    if (ms > 0) args += L" -ss " + to_wstring(ms) + L"ms";
    args += L" -protocol_whitelist file -i \"" + source.file.native() + L"\" -map 0:v:0 -map 1:a:0 -af \"";
    if (ms < 0) args += L"adelay=" + to_wstring(-ms) + L":all=1,";
    args += L"volume=" + to_wstring(opt.volume) + L"/100,apad\" -c:v copy -c:a aac -ar 48000 -ac 2 -b:a " +
            to_wstring(opt.audioKbps) + L"k";
    args += L" -t " + to_wstring((frames*1000000+opt.fps/2)/opt.fps) + L"us";
    return args;
}
bool hasNvenc(const fs::path& exe, const Options& opt) {
    SECURITY_ATTRIBUTES sa{sizeof(sa), nullptr, TRUE};
    Handle sink;
    sink.value = CreateFileW(L"NUL", GENERIC_WRITE, FILE_SHARE_WRITE | FILE_SHARE_READ, &sa, OPEN_EXISTING, 0, nullptr);
    Process probe;
    return sink.valid() && probe.launch(exe, L"-f lavfi -i color=size=" + dimensions(opt) +
        L":rate=" + to_wstring(opt.fps) + L",format=bgr0 -frames:v 1" + codecArgs(Nvidia, opt) +
        L" -f null -", sink.value) && probe.wait(8000);
}
}

Encoder::Encoder(fs::path game, fs::path directory, Options opt, AudioSource source) :
    exe(game / "ffmpeg.exe"), destination(std::move(directory)), settings(std::move(opt)), track(std::move(source)) {
    worker = std::thread([this] {
        try { run(); }
        catch (...) { problem = "Could not prepare the video buffers or output file."; }
        state = problem.empty() ? Done : Failed;
    });
}
Encoder::~Encoder() {
    finish();
    if (worker.joinable()) worker.join();
}
unsigned char* Encoder::acquire() {
    if (status() != Ready) return nullptr;
    std::unique_lock lock(guard);
    if (sent - written == slots)
        more.wait_for(lock, std::chrono::milliseconds(8), [&]{ return closing || sent - written < slots; });
    return closing || sent - written == slots ? nullptr : frames[sent % slots].data();
}
void Encoder::submit() {
    { std::lock_guard lock(guard); ++sent; }
    more.notify_one();
}
void Encoder::finish() {
    { std::lock_guard lock(guard); closing = true; }
    more.notify_one();
}

void Encoder::run() {
    if (!settings.valid() || !inspect(exe.parent_path()).ready()) {
        problem = "Check FFmpeg files and video settings.";
        return;
    }
    std::error_code ec;
    if (settings.audio && (!std::isfinite(track.startSeconds) || std::abs(track.startSeconds)>86400 ||
        !fs::is_regular_file(track.file,ec))) {
        problem = "Missing local song. Choose an audio file or turn off audio.";
        return;
    }
    fs::create_directories(destination, ec);
    if (ec) { problem = "Cannot create the renders folder."; return; }
    std::string requested;
    argumentsError(settings.arguments,nullptr,false,&requested);
    selected = requested == "libx264" ? Cpu : requested == "h264_nvenc" ? Nvidia : settings.encoder;
    if (selected == Auto) selected = hasNvenc(exe, settings) ? Nvidia : Cpu;
    { std::lock_guard lock(guard); if (closing) return; }
    auto size = size_t(settings.width()) * settings.height * 4;
    for (auto& f : frames) f.resize(size);
    SYSTEMTIME now{};
    GetLocalTime(&now);
    wchar_t name[96];
    swprintf_s(name, L"TRBot-%04d%02d%02d-%02d%02d%02d-%03d", now.wYear, now.wMonth, now.wDay,
               now.wHour, now.wMinute, now.wSecond, now.wMilliseconds);
    auto temp = destination / (wstring(name) + L".part.mp4");
    auto muxed = destination / (wstring(name) + L".audio.part.mp4");
    auto log = destination / (wstring(name) + L".log");
    destination /= wstring(name) + L".mp4";
    if (fs::exists(temp, ec) || fs::exists(muxed, ec) || fs::exists(destination, ec)) {
        problem = "File already exists. Start a new render.";
        return;
    }
    SECURITY_ATTRIBUTES sa{sizeof(sa), nullptr, TRUE};
    Handle errors;
    errors.value = CreateFileW(log.c_str(), GENERIC_WRITE, FILE_SHARE_READ, &sa, CREATE_NEW, FILE_ATTRIBUTE_NORMAL, nullptr);
    if (!errors.valid()) { problem = "Cannot write to the renders folder."; return; }
    Process ffmpeg;
    const bool pack = settings.preset==Fastest && settings.width()%8==0 &&
                      settings.arguments.empty() && supportsNV12Packing();
    std::vector<unsigned char> packed(pack ? size/8*3 : 0);
    auto args = wstring(L"-f rawvideo -pixel_format ") + (pack ? L"nv12" : L"bgr0") +
        L" -video_size " + dimensions(settings) +
        L" -framerate " + to_wstring(settings.fps) + L" -i pipe:0 -an" + codecArgs(selected, settings) +
        (settings.fastStart && !settings.audio ? L" -movflags +faststart" : L"") + extraArgs(settings) +
        L" -f mp4 \"" + temp.native() + L"\"";
    if (!ffmpeg.launch(exe, args, errors.value)) {
        errors.reset();
        DeleteFileW(log.c_str());
        problem = "Could not start ffmpeg.exe.";
        return;
    }
    state = Ready;
    bool ok = true;
    while (ok) {
        std::unique_lock lock(guard);
        more.wait(lock, [&]{ return closing || sent != written; });
        if (written == sent) break;
        auto& frame = frames[written % slots];
        lock.unlock();
        DWORD count = 0;
        if (pack) packNV12(frame.data(),packed.data(),settings.width(),settings.height);
        auto& payload = pack ? packed : frame;
        ok = WriteFile(ffmpeg.input.value,payload.data(),DWORD(payload.size()),&count,nullptr) && count == payload.size();
        lock.lock();
        if (ok) {
            ++written;
            lock.unlock();
            more.notify_one();
        }
    }
    const bool success = ffmpeg.wait(30000);
    if (success && ok && written && settings.audio) {
        Process mux;
        auto command = L"-i \"" + temp.native() + L"\"" + audioArgs(settings,track,written) +
            (settings.fastStart ? L" -movflags +faststart" : L"") + extraArgs(settings,true) +
            L" -f mp4 \"" + muxed.native() + L"\"";
        if (!mux.launch(exe,command,errors.value) || !mux.wait(600000)) {
            DeleteFileW(muxed.c_str());
            auto silent = destination.parent_path() / (wstring(name)+L".silent.mp4");
            if (MoveFileW(temp.c_str(),silent.c_str()))
                problem = "Audio failed. Kept the silent MP4 and FFmpeg log in renders.";
            else problem = "Audio failed. Check the video and FFmpeg log in renders.";
            return;
        }
        DeleteFileW(temp.c_str());
        temp = muxed;
    }
    errors.reset();
    if (ok && !written) {
        DeleteFileW(temp.c_str());
        DeleteFileW(log.c_str());
        destination.clear();
    } else if (!ok || !success) {
        problem = "FFmpeg failed. See the log in the renders folder.";
        DeleteFileW(temp.c_str());
    } else if (!MoveFileW(temp.c_str(), destination.c_str())) {
        problem = "Could not rename the finished .part.mp4 file.";
    } else DeleteFileW(log.c_str());
}
}
