#ifndef NOMINMAX
#define NOMINMAX
#endif
#include <windows.h>
#include <Geode/cocos/platform/win32/CCGL.h>
#include <cmath>
#include "capture.hpp"
#include <cstring>

namespace trbot::video {
namespace {
struct Bindings {
    GLint read, draw, pack;
    Bindings() {
        glGetIntegerv(GL_READ_FRAMEBUFFER_BINDING, &read);
        glGetIntegerv(GL_DRAW_FRAMEBUFFER_BINDING, &draw);
        glGetIntegerv(GL_PIXEL_PACK_BUFFER_BINDING, &pack);
    }
    ~Bindings() {
        glBindBuffer(GL_PIXEL_PACK_BUFFER, pack);
        glBindFramebuffer(GL_READ_FRAMEBUFFER, read);
        glBindFramebuffer(GL_DRAW_FRAMEBUFFER, draw);
    }
};
using SetSwap = BOOL(WINAPI*)(int);
using GetSwap = int(WINAPI*)();
bool swapInterval(int value) {
    auto set = reinterpret_cast<SetSwap>(wglGetProcAddress("wglSwapIntervalEXT"));
    return set && set(value);
}
}

bool Capture::open(const Options& opt) {
    if (!opt.valid()) return false;
    context = wglGetCurrentContext();
    if (!context || !glBlitFramebuffer || !glGenFramebuffers || !glMapBuffer ||
        !glGenRenderbuffers || !glBindBuffer) return false;
    Bindings saved;
    w = opt.width();
    h = opt.height;
    scaleMode = opt.scale;
    bytes = w * h * 4;
    GLint renderbuffer;
    glGetIntegerv(GL_RENDERBUFFER_BINDING, &renderbuffer);
    glGenRenderbuffers(1, &color);
    glBindRenderbuffer(GL_RENDERBUFFER, color);
    glRenderbufferStorage(GL_RENDERBUFFER, GL_RGBA8, w, h);
    glBindRenderbuffer(GL_RENDERBUFFER, renderbuffer);
    glGenFramebuffers(1, &fbo);
    glBindFramebuffer(GL_FRAMEBUFFER, fbo);
    glFramebufferRenderbuffer(GL_FRAMEBUFFER, GL_COLOR_ATTACHMENT0, GL_RENDERBUFFER, color);
    if (!fbo || glCheckFramebufferStatus(GL_FRAMEBUFFER) != GL_FRAMEBUFFER_COMPLETE) return false;
    glGenBuffers(slots, buffers);
    for (auto buffer : buffers) {
        glBindBuffer(GL_PIXEL_PACK_BUFFER, buffer);
        glBufferData(GL_PIXEL_PACK_BUFFER, bytes, nullptr, GL_STREAM_READ);
        GLint actual = 0;
        glGetBufferParameteriv(GL_PIXEL_PACK_BUFFER, GL_BUFFER_SIZE, &actual);
        if (!buffer || actual != bytes) return false;
    }
    auto get = reinterpret_cast<GetSwap>(wglGetProcAddress("wglGetSwapIntervalEXT"));
    if (get) {
        int interval = get();
        if (interval != 0 && swapInterval(0)) oldSwapInterval = interval;
    }
    return true;
}

bool Capture::enqueue() {
    if (context != wglGetCurrentContext() || full()) return false;
    Bindings saved;
    GLint viewport[4];
    glGetIntegerv(GL_VIEWPORT, viewport);
    int x = viewport[0], y = viewport[1], sw = viewport[2], sh = viewport[3];
    if (sw <= 0 || sh <= 0) return false;
    auto [sx, sy, dx, dy] = blitArea(sw, sh, w, h, scaleMode);
    auto scissor = glIsEnabled(GL_SCISSOR_TEST);
    if (scissor) glDisable(GL_SCISSOR_TEST);
    glBindFramebuffer(GL_READ_FRAMEBUFFER, 0);
    GLint source;
    glGetIntegerv(GL_READ_BUFFER, &source);
    glReadBuffer(GL_BACK);
    glBindFramebuffer(GL_DRAW_FRAMEBUFFER, fbo);
    if (dx || dy) {
        GLfloat old[4];
        glGetFloatv(GL_COLOR_CLEAR_VALUE, old);
        glClearColor(0, 0, 0, 1);
        glClear(GL_COLOR_BUFFER_BIT);
        glClearColor(old[0], old[1], old[2], old[3]);
    }
    glGetError();
    glBlitFramebuffer(x + sx, y + sy, x + sw - sx, y + sh - sy,
                      dx, h - dy, w - dx, dy, GL_COLOR_BUFFER_BIT, GL_LINEAR);
    glReadBuffer(source);
    if (scissor) glEnable(GL_SCISSOR_TEST);
    glBindFramebuffer(GL_READ_FRAMEBUFFER, fbo);
    glBindBuffer(GL_PIXEL_PACK_BUFFER, buffers[(next + pending) % slots]);
    constexpr GLenum attrs[] = {GL_PACK_ALIGNMENT, GL_PACK_ROW_LENGTH, GL_PACK_SKIP_ROWS, GL_PACK_SKIP_PIXELS};
    GLint old[4];
    for (int i = 0; i < 4; ++i) {
        glGetIntegerv(attrs[i], &old[i]);
        glPixelStorei(attrs[i], i ? 0 : 4);
    }
    glReadPixels(0, 0, w, h, GL_BGRA, GL_UNSIGNED_BYTE, nullptr);
    for (int i = 0; i < 4; ++i) glPixelStorei(attrs[i], old[i]);
    if (glGetError() != GL_NO_ERROR) return false;
    ++pending;
    return true;
}

bool Capture::drain(Encoder& encoder, bool flush) {
    if (!pending || (!flush && !full())) return true;
    if (context != wglGetCurrentContext()) return false;
    auto out = encoder.acquire();
    if (!out) return true;
    GLint old;
    glGetIntegerv(GL_PIXEL_PACK_BUFFER_BINDING, &old);
    glBindBuffer(GL_PIXEL_PACK_BUFFER, buffers[next]);
    auto* mapped = glMapBuffer(GL_PIXEL_PACK_BUFFER, GL_READ_ONLY);
    if (mapped) std::memcpy(out, mapped, bytes);
    bool ok = mapped && glUnmapBuffer(GL_PIXEL_PACK_BUFFER);
    glBindBuffer(GL_PIXEL_PACK_BUFFER, old);
    if (!ok) return false;
    encoder.submit();
    next = (next + 1) % slots;
    --pending;
    return true;
}

void Capture::close() {
    if (context && context == wglGetCurrentContext()) {
        if (oldSwapInterval) swapInterval(oldSwapInterval);
        if (buffers[0]) glDeleteBuffers(slots, buffers);
        if (color) glDeleteRenderbuffers(1, &color);
        if (fbo) glDeleteFramebuffers(1, &fbo);
    }
    *this = {};
}
}
