#include "options.hpp"
#ifndef NOMINMAX
#define NOMINMAX
#endif
#include <windows.h>
#include <array>
#include <fstream>

namespace trbot::video {
Dependencies inspect(const fs::path& dir) {
    auto path = dir / "ffmpeg.exe";
    std::error_code ec;
    Dependencies result{{{"ffmpeg.exe", fs::is_regular_file(path, ec)}}};
    if (!result.files.front().present) return result;
    std::ifstream file(path, std::ios::binary);
    auto read = [&](std::uint64_t pos, auto& item) {
        return bool(file.seekg(pos).read(reinterpret_cast<char*>(&item), sizeof(item)));
    };
    auto invalid = [&] {
        result.error = "Use a Windows x64 build of FFmpeg.";
        return result;
    };
    IMAGE_DOS_HEADER dos{};
    IMAGE_NT_HEADERS64 pe{};
    if (!read(0, dos) || dos.e_magic != IMAGE_DOS_SIGNATURE || dos.e_lfanew < 0 ||
        !read(dos.e_lfanew, pe) || pe.Signature != IMAGE_NT_SIGNATURE ||
        pe.FileHeader.Machine != IMAGE_FILE_MACHINE_AMD64 || pe.OptionalHeader.Magic != IMAGE_NT_OPTIONAL_HDR64_MAGIC ||
        pe.FileHeader.NumberOfSections > 96) return invalid();
    std::vector<IMAGE_SECTION_HEADER> sections(pe.FileHeader.NumberOfSections);
    const auto first = dos.e_lfanew + offsetof(IMAGE_NT_HEADERS64, OptionalHeader) + pe.FileHeader.SizeOfOptionalHeader;
    for (size_t i = 0; i < sections.size(); ++i)
        if (!read(first + i * sizeof(IMAGE_SECTION_HEADER), sections[i])) return invalid();
    auto offset = [&](std::uint64_t rva) -> std::uint64_t {
        for (auto& s : sections) if (rva >= s.VirtualAddress && rva - s.VirtualAddress < s.SizeOfRawData)
            return s.PointerToRawData + (rva - s.VirtualAddress);
        return 0;
    };
    const auto table = pe.OptionalHeader.DataDirectory[IMAGE_DIRECTORY_ENTRY_IMPORT];
    const auto start = offset(table.VirtualAddress);
    if (!start) return invalid();
    for (unsigned i = 0; i < 512; ++i) {
        IMAGE_IMPORT_DESCRIPTOR item{};
        if (!read(start + i * sizeof(item), item)) return invalid();
        if (!item.Name) break;
        std::array<char, 128> name{};
        auto pos = offset(item.Name);
        if (!pos || !file.seekg(pos).getline(name.data(), name.size(), '\0')) return invalid();
        std::string lib = name.data();
        for (auto prefix : {"avcodec-", "avdevice-", "avfilter-", "avformat-", "avutil-", "swresample-", "swscale-", "postproc-"}) {
            if (!lib.starts_with(prefix) || !lib.ends_with(".dll") ||
                lib.find_first_not_of("0123456789", std::char_traits<char>::length(prefix)) != lib.size() - 4) continue;
            result.files.push_back({lib, fs::is_regular_file(dir / lib, ec)});
        }
    }
    return result;
}
}
