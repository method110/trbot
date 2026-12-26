#pragma once
#include <algorithm>
#include <iomanip>
#include <sstream>
#include <string>
#include <string_view>

namespace trbot::video {
inline std::string argumentsError(const std::string& raw, std::string* command = nullptr,
                                  bool audio = false, std::string* encoder = nullptr) {
    if (raw.size() > 1023 || raw.find_first_of("\r\n") != raw.npos) return "Use one line of up to 1023 characters.";
    static constexpr std::string_view allowed[] = {
        "-c:v","-codec:v","-vcodec","-c:a","-codec:a","-acodec",
        "-preset","-preset:v","-tune","-tune:v","-profile","-profile:v","-level","-level:v",
        "-pix_fmt","-pix_fmt:v","-threads","-threads:v","-thread_type","-slices","-bf","-b_strategy",
        "-b:v","-b:a","-minrate","-maxrate","-bufsize","-minrate:v","-maxrate:v","-bufsize:v",
        "-g","-keyint_min","-sc_threshold","-force_key_frames","-refs","-flags","-flags:v",
        "-crf","-crf_max","-qp","-qmin","-qmax","-qcomp","-qdiff","-trellis","-me_method",
        "-subq","-me_range","-b-pyramid","-rc-lookahead","-aq-mode","-aq-strength","-psy",
        "-psy-rd","-deblock","-weightp","-weightb","-fast-pskip","-coder","-8x8dct","-rc",
        "-cq","-multipass","-gpu","-spatial-aq","-temporal-aq","-b_ref_mode","-surfaces",
        "-zerolatency","-no-scenecut","-forced-idr","-strict_gop","-nonref_p","-delay",
        "-color_range","-color_primaries","-color_trc","-colorspace","-chroma_sample_location",
        "-metadata","-metadata:s:v:0","-metadata:s:a:0","-movflags","-video_track_timescale",
        "-ar","-ac","-aac_coder","-compression_level","-vf","-filter:v"
    };
    std::istringstream input(raw);
    std::string key, value, result;
    while (input >> key) {
        if (std::find(std::begin(allowed),std::end(allowed),key) == std::end(allowed))
            return "Unsupported output option: "+key;
        if (!(input >> std::quoted(value)) || value.empty() || value.find_first_of("\"\\") != value.npos ||
            std::any_of(value.begin(),value.end(),[](unsigned char c){ return c<32; }))
            return "Check the value after "+key;
        if (key == "-c:v" || key == "-codec:v" || key == "-vcodec") {
            if (value != "h264_nvenc" && value != "libx264") return "Choose h264_nvenc or libx264 for MP4.";
            if (encoder) *encoder = value;
            continue;
        }
        if (key == "-c:a" || key == "-codec:a" || key == "-acodec") {
            if (value != "aac") return "Use AAC for the audio track.";
            continue;
        }
        if (key == "-vf" || key == "-filter:v") {
            std::istringstream chain(value);
            std::string filter;
            while (std::getline(chain,filter,',')) {
                auto name = filter.substr(0,filter.find('='));
                if ((name != "eq" && name != "unsharp" && name != "hflip" && name != "vflip" &&
                     name != "scale" && name != "format" && name != "hue" && name != "vibrance" &&
                     name != "crop" && name != "pad" && name != "setsar" && name != "transpose") ||
                    filter.find_first_of(";[]'") != filter.npos)
                    return "Unsupported video filter: "+name;
            }
        }
        const bool sound = key == "-b:a" || key == "-ar" || key == "-ac" || key == "-aac_coder" ||
                           key == "-metadata:s:a:0" || key == "-compression_level";
        if (audio == sound || key == "-movflags") result += " "+key+" \""+value+"\"";
    }
    if (command) *command = std::move(result);
    return {};
}
}
