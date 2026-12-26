#pragma once

#include <cstdint>
#include <filesystem>
#include <iosfwd>
#include <string>
#include <string_view>
#include <variant>
#include <vector>

namespace trbot {
    struct Event {
        std::uint64_t frame;
        bool down;
        bool p2;
        std::uint8_t button = 1;

        bool operator==(Event const&) const = default;
    };

    struct Timewarp {
        std::uint64_t frame;
        double factor;
        bool operator==(const Timewarp&) const = default;
    };

    struct Macro {
        std::uint32_t fps;
        std::vector<Event> events;
        std::string slcMeta{};
        bool canRewrite = true;
        std::vector<Timewarp> warps{};
    };

    using MacroResult = std::variant<Macro, std::string>;

    MacroResult parseMacro(std::istream& input, bool allowButtons = false, bool allowWarps = true);
    constexpr std::uint32_t maxMacroRate = 1'000'000;
    constexpr std::size_t maxSlcActions = 10'000'000;
    MacroResult parseSlc(std::string_view bytes);
    std::string slcMetadata(std::uint32_t rate, std::string_view original = {});
    std::string encodeSlc(std::vector<Event> const& events, std::uint32_t rate,
                          std::string_view metadata = {});
    std::uint64_t slcSeed(std::string_view metadata);
    MacroResult loadMacro(std::filesystem::path const& path);
}
