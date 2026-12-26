#include "../src/macros/macro.hpp"
#include <cstdlib>
#include <iostream>

namespace fs = std::filesystem;
using namespace trbot;

static void check(bool valid, const char* text) {
    if (!valid) {
        std::cerr << "FAIL " << text << '\n';
        std::exit(1);
    }
}

int main(int argc, char** argv) {
    std::vector<Event> seq{{0,true,false},{0,false,false},{5000,true,true},{9000000000,false,true}};
    auto encoded = encodeSlc(seq, 52860);
    auto parsed = std::get<Macro>(parseSlc(encoded));
    check(parsed.fps == 52860 && parsed.events == seq, "SLC3 round trip");
    for (size_t i = 0; i < encoded.size(); ++i)
        check(std::holds_alternative<std::string>(parseSlc(std::string_view(encoded).substr(0,i))), "truncated replay");
    std::string rle = encoded.substr(0, 94);
    rle[78] = 11;
    rle[86] = 4;
    rle.append("\x08\x40\x33\xcc",4);
    auto run = std::get<Macro>(parseSlc(rle));
    check(run.events == std::vector<Event>{{3,true,true},{3,false,true},{6,true,true},{6,false,true}}, "repeated swift");
    rle[78] = 0;
    check(std::get<Macro>(parseSlc(rle)).events == run.events, "legacy zero size");
    rle[94] = char(0xf8);
    check(std::holds_alternative<std::string>(parseSlc(rle)), "excessive repetition rejected");
    int ok = 0, skipped = 0, directional = 0, readOnly = 0;
    size_t actions = 0;
    for (int i = 1; i < argc; ++i) {
        for (auto& f : fs::directory_iterator(argv[i])) {
            if (f.path().extension() != ".slc") continue;
            auto result = loadMacro(f.path());
            if (auto* problem = std::get_if<std::string>(&result)) {
                std::cout << f.file_size() << " bytes: " << *problem << '\n';
                ++skipped;
                continue;
            }
            auto& m = std::get<Macro>(result);
            if (!m.canRewrite) ++readOnly;
            for (const auto& event : m.events) {
                if (event.button == 1) continue;
                ++directional;
                break;
            }
            auto copy = std::get<Macro>(parseSlc(encodeSlc(m.events, m.fps, m.slcMeta)));
            check(copy.events == m.events && copy.fps == m.fps && copy.slcMeta == m.slcMeta, "SLC action stream and metadata");
            ++ok;
            actions += m.events.size();
        }
    }
    std::cout << "SLC tests passed. Replays " << ok << ", skipped " << skipped << ", actions " << actions
              << ", with movement " << directional << ", read-only " << readOnly << '\n';
}
