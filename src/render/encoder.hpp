#pragma once
#include "options.hpp"
#include <atomic>
#include <condition_variable>
#include <mutex>
#include <thread>

namespace trbot::video {
class Encoder {
public:
    enum Status { Preparing, Ready, Done, Failed };
    Encoder(fs::path game, fs::path directory, Options options, AudioSource track = {});
    ~Encoder();
    Encoder(const Encoder&) = delete;
    Status status() const { return state.load(); }
    int codec() const { return selected; } // after Ready
    const fs::path& output() const { return destination; } // after Done
    const std::string& error() const { return problem; } // after Failed
    unsigned char* acquire();
    void submit();
    void finish();

private:
    static constexpr int slots = 3;
    fs::path exe, destination;
    Options settings;
    AudioSource track;
    int selected = Cpu;
    std::string problem;
    std::atomic<Status> state{Preparing};
    std::vector<unsigned char> frames[slots];
    std::mutex guard;
    std::condition_variable more;
    std::uint64_t sent = 0, written = 0;
    bool closing = false;
    std::thread worker;
    void run();
};
}
