#pragma once
#include "encoder.hpp"

namespace trbot::video {
class Capture {
public:
    bool open(const Options& opt);
    bool enqueue();
    bool drain(Encoder& encoder, bool flush);
    bool full() const { return pending == slots; }
    bool empty() const { return !pending; }
    void close();

private:
    static constexpr int slots = 3;
    void* context = nullptr;
    unsigned buffers[slots]{}, fbo = 0, color = 0;
    int w = 0, h = 0, bytes = 0, pending = 0, next = 0;
    int scaleMode = Fit;
    int oldSwapInterval = 0;
};
}
