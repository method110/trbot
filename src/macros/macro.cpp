#include "macro.hpp"

#include <algorithm>
#include <charconv>
#include <bit>
#include <cmath>
#include <fstream>
#include <string_view>

namespace trbot {
    static bool readNumber(std::string_view text, auto& value) {
        auto const end = text.data() + text.size();
        auto const [next, error] = std::from_chars(text.data(), end, value);
        return error == std::errc{} && next == end;
    }

    MacroResult parseMacro(std::istream& input, bool allowButtons, bool allowWarps) {
        Macro macro{};
        std::size_t lineNumber = 0;
        auto error = [&](std::string const& reason) {
            return "Line " + std::to_string(lineNumber) + ": " + reason;
        };

        char buffer[64];
        while (input.getline(buffer, sizeof buffer)) {
            ++lineNumber;
            auto const count = input.gcount() - (input.eof() ? 0 : 1);
            std::string_view line(buffer, static_cast<std::size_t>(count));
            if (line.ends_with('\r')) line.remove_suffix(1);

            if (lineNumber == 1) {
                if (!readNumber(line, macro.fps) || macro.fps == 0 || macro.fps > maxMacroRate) {
                    return error("Expected an integer between 1 and 1,000,000 TPS.");
                }
                continue;
            }

            auto mark = line.find_first_of("Tt");
            if (allowWarps && mark != line.npos) {
                auto left = line.substr(0,mark);
                auto right = line.substr(mark+1);
                while (!left.empty() && left.back()==' ') left.remove_suffix(1);
                while (!right.empty() && right.front()==' ') right.remove_prefix(1);
                if (!right.starts_with('=')) return error("Expected T=factor.");
                right.remove_prefix(1);
                while (!right.empty() && right.front()==' ') right.remove_prefix(1);
                Timewarp warp{};
                if (!readNumber(left,warp.frame) || warp.frame==UINT64_MAX ||
                    !readNumber(right,warp.factor) || !std::isfinite(warp.factor) || warp.factor<=0)
                    return error("Invalid timewarp frame or factor.");
                macro.warps.push_back(warp);
                continue;
            }

            auto const space = line.find(' ');
            std::uint8_t button = 1;
            if (allowButtons && space != line.npos && line.size() == space+6 && line[space+4] == ' ') {
                if (line.back() < '1' || line.back() > '3') return error("Expected button 1, 2 or 3.");
                button = line.back()-'0';
                line.remove_suffix(2);
            }
            if (space == line.npos || line.size() != space + 4 || line[space + 2] != ' ') {
                return error("Expected frame, action and player separated by spaces.");
            }
            std::uint64_t frame;
            if (!readNumber(line.substr(0, space), frame) || frame == UINT64_MAX) {
                return error("Invalid or oversized frame number.");
            }
            if (!macro.events.empty() && frame < macro.events.back().frame) {
                return error("Frame numbers must not decrease.");
            }

            char const action = line[space + 1], player = line[space + 3];
            if (action != '0' && action != '1') return error("Expected action 0 or 1.");
            if (player != '0' && player != '1') return error("Expected player 0 or 1.");
            macro.events.push_back({frame, action == '1', player == '1', button});
        }
        ++lineNumber;
        if (input.bad() || !input.eof()) return error("Read failed or line too long.");
        if (lineNumber == 1) return error("Missing macro tick rate.");
        if (macro.events.empty()) return error("Missing input events.");
        std::stable_sort(macro.warps.begin(),macro.warps.end(),[](auto& a,auto& b){return a.frame<b.frame;});
        for (size_t i=1;i<macro.warps.size();++i)
            if (macro.warps[i-1].frame==macro.warps[i].frame) return error("Duplicate timewarp frame.");
        return macro;
    }

    MacroResult loadMacro(std::filesystem::path const& path) {
        std::ifstream input(path, std::ios::binary);
        if (!input) return std::string("Could not open the selected macro.");
        if (input.peek() == 'S') {
            input.seekg(0, std::ios::end);
            auto size = input.tellg();
            if (size <= 0 || size > 128 * 1024 * 1024)
                return std::string("Invalid or oversized SLC file.");
            std::string data(static_cast<size_t>(size), '\0');
            input.seekg(0);
            if (!input.read(data.data(), size)) return std::string("Incomplete SLC file.");
            return parseSlc(data);
        }
        return parseMacro(input);
    }
}

namespace trbot {
namespace {
    struct Bytes {
        std::string_view rest;
        bool valid = true;
        std::string_view take(std::size_t n) {
            if (n > rest.size()) {
                valid = false;
                return {};
            }
            auto part = rest.substr(0, n);
            rest.remove_prefix(n);
            return part;
        }
        std::uint64_t read(unsigned width) {
            std::uint64_t value = 0;
            unsigned shift = 0;
            for (unsigned char c : take(width)) {
                value |= std::uint64_t(c) << shift;
                shift += 8;
            }
            return value;
        }
    };
    void append(std::string& out, std::uint64_t value, unsigned width) {
        while (width--) {
            out.push_back(static_cast<char>(value & 255));
            value >>= 8;
        }
    }
    bool readRate(Macro& m, Bytes& in) {
        const double tps = std::bit_cast<double>(in.read(8));
        if (!(tps >= 1 && tps <= maxMacroRate) || tps != std::floor(tps)) return false;
        m.fps = static_cast<std::uint32_t>(tps);
        return true;
    }

    std::string readActions(Bytes& src, Macro& m) {
        const auto count = src.read(8);
        if (!src.valid || count > maxSlcActions) return "Invalid SLC action count.";
        if (!count) return "This SLC contains no inputs.";
        m.events.reserve(static_cast<size_t>(std::min<std::uint64_t>(count, src.rest.size() + 256)));
        std::uint64_t frame = 0;
        std::size_t markers = 0;
        while (m.events.size() + markers < count) {
            const auto code = src.read(2);
            if (!src.valid) return "Incomplete SLC section.";
            const unsigned kind = unsigned(code >> 14);
            if (kind == 2) {
                auto delta = src.read(1u << ((code >> 8) & 3));
                if (!src.valid || delta >= UINT64_MAX - frame) return "Invalid SLC marker.";
                frame += delta;
                auto type = (code >> 10) & 15;
                if (type != 3 || std::bit_cast<double>(src.read(8)) != m.fps)
                    return "SLC uses variable TPS or special actions that cannot be replayed.";
                ++markers;
                m.canRewrite = false;
                continue;
            }
            if (kind > 2) return "Unknown SLC section.";
            const unsigned width = 1u << ((code >> 12) & 3);
            const unsigned entries = 1u << ((code >> 8) & 15);
            const auto repeats = kind ? 1ull << ((code >> 3) & 31) : 1ull;
            if (entries * repeats > count - markers - m.events.size()) return "Invalid SLC run length.";
            const auto block = src.take(entries * width);
            if (!src.valid) return "Truncated SLC inputs.";
            for (std::uint64_t i = 0; i < repeats; ++i) {
                Bytes run{block};
                for (unsigned j = 0; j < entries; ++j) {
                    const auto bits = run.read(width);
                    auto delta = bits >> 4;
                    if (delta >= UINT64_MAX - frame) return "Oversized SLC frame.";
                    frame += delta;
                    const auto button = (bits >> 2) & 3;
                    const bool p2 = (bits & 2) != 0;
                    if (m.events.size() + markers + (button ? 1 : 2) > count) return "SLC action count mismatch.";
                    m.events.push_back({frame, !button || (bits & 1), p2, std::uint8_t(button ? button : 1)});
                    if (!button) m.events.push_back({frame, false, p2});
                }
            }
        }
        return {};
    }
}

std::uint64_t slcSeed(std::string_view metadata) {
    return metadata.size() == 64 ? Bytes{metadata.substr(8)}.read(8) : 0;
}

MacroResult parseSlc(std::string_view bytes) {
    using std::string;
    if (!bytes.starts_with("SLC3RPLY") || static_cast<unsigned char>(bytes.back()) != 0xcc)
        return string("Expected a complete Silicate SLC3 replay.");
    Bytes stream{bytes.substr(8, bytes.size() - 9)};
    if (stream.read(2) != 64) return string("Unsupported SLC metadata size.");
    Macro m{};
    m.slcMeta = stream.take(64);
    Bytes meta{m.slcMeta};
    if (!stream.valid || !readRate(m, meta)) return string("Unsupported SLC tick rate.");
    while (!stream.rest.empty()) {
        auto id = stream.read(4);
        auto size = stream.read(8) & 0x00ffffffffffffffull;
        if (!stream.valid || size > stream.rest.size()) return string("Invalid SLC block size.");
        if (id != 1) {
            stream.take(size);
            m.canRewrite = false;
            continue;
        }
        if (!m.events.empty()) return string("Multiple SLC input streams are unsupported.");
        Bytes actions{size ? stream.take(size) : stream.rest};
        if (auto error = readActions(actions, m); !error.empty()) return error;
        if (!size) stream.rest = actions.rest;
        else if (!actions.rest.empty()) return string("Invalid SLC section length.");
    }
    if (m.events.empty()) return string("SLC has no player inputs.");
    return m;
}

std::string slcMetadata(std::uint32_t rate, std::string_view original) {
    std::string out;
    append(out, std::bit_cast<std::uint64_t>(double(rate)), 8);
    if (original.size() == 64) out.append(original.substr(8));
    else {
        append(out, 0, 8);
        append(out, 2, 4);
        out.append(44, '\0');
    }
    return out;
}

std::string encodeSlc(std::vector<Event> const& events, std::uint32_t rate, std::string_view metadata) {
    if (!rate || rate > maxMacroRate || events.empty() || events.size() > maxSlcActions) return {};
    std::string out("SLC3RPLY");
    append(out, 64, 2);
    out += slcMetadata(rate, metadata);
    append(out, 1, 4);
    const auto sizeAt = out.size();
    append(out, 0, 8);
    append(out, events.size(), 8);
    std::uint64_t previous = 0;
    for (std::size_t i = 0; i < events.size();) {
        const auto n = std::bit_floor(std::min<std::size_t>(256, events.size() - i));
        unsigned power = 0;
        for (auto k = i; k < i + n; ++k) {
            auto t = events[k].frame;
            auto last = k ? events[k - 1].frame : 0;
            if (t < last || t == UINT64_MAX || t - last >= (1ull << 60)) return {};
            auto delta = t - last;
            while (power < 3 && delta >= (1ull << ((8u << power) - 4))) ++power;
        }
        append(out, (power << 12) | (std::countr_zero(n) << 8), 2);
        for (auto end = i + n; i < end; ++i) {
            const auto& e = events[i];
            if (e.button < 1 || e.button > 3) return {};
            append(out, ((e.frame - previous) << 4) | (e.button << 2) | (e.p2 << 1) | e.down, 1u << power);
            previous = e.frame;
        }
    }
    auto size = out.size() - sizeAt - 8;
    for (unsigned i = 0; i < 8; ++i) out[sizeAt + i] = char((size >> (8 * i)) & 255);
    out.push_back(char(0xcc));
    return out;
}
}
