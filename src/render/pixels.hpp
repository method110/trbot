#pragma once
#include <cstdint>
#include <immintrin.h>
#ifdef _MSC_VER
#include <intrin.h>
#endif

namespace trbot::video {
inline bool supportsNV12Packing() {
#if defined(_MSC_VER)
    int caps[4]{};
    __cpuid(caps,1);
    return (caps[2] & (1<<9)) != 0;
#else
    return __builtin_cpu_supports("ssse3");
#endif
}

#if defined(__clang__) || defined(__GNUC__)
#define TRBOT_SSSE3 __attribute__((target("ssse3")))
#else
#define TRBOT_SSSE3
#endif

TRBOT_SSSE3 inline __m128i luma(__m128i a, __m128i b) {
    auto factors = _mm_set1_epi32(0x00428119);
    auto dot = _mm_hadd_epi16(_mm_maddubs_epi16(a,factors),_mm_maddubs_epi16(b,factors));
    auto greens = _mm_packus_epi16(_mm_srli_epi32(_mm_slli_epi32(a,16),24),
                                   _mm_srli_epi32(_mm_slli_epi32(b,16),24));
    // Signed byte multiplication reads 129 as -127. Restore 256 * G.
    auto y = _mm_add_epi16(dot,_mm_slli_epi16(greens,8));
    return _mm_srli_epi16(_mm_add_epi16(y,_mm_set1_epi16(16*256+128)),8);
}

TRBOT_SSSE3 inline void packNV12(const std::uint8_t* src, std::uint8_t* dst, int width, int height) {
    auto* uv = dst + width*height;
    const auto u = _mm_set1_epi32(0x00dab670); // 112 B - 74 G - 38 R
    const auto v = _mm_set1_epi32(0x0070a2ee); // -18 B - 94 G + 112 R
    const auto bias = _mm_set1_epi16(-32640);
    for (int y=0;y<height;y+=2) {
        for (int x=0;x<width;x+=8) {
            auto* p = reinterpret_cast<const __m128i*>(src+4*x);
            auto* q = reinterpret_cast<const __m128i*>(src+4*(width+x));
            auto a = _mm_loadu_si128(p), b = _mm_loadu_si128(p+1);
            auto c = _mm_loadu_si128(q), d = _mm_loadu_si128(q+1);
            auto ys = _mm_packus_epi16(luma(a,b),luma(c,d));
            _mm_storel_epi64(reinterpret_cast<__m128i*>(dst+x),ys);
            _mm_storel_epi64(reinterpret_cast<__m128i*>(dst+width+x),_mm_srli_si128(ys,8));
            a = _mm_avg_epu8(a,c);
            b = _mm_avg_epu8(b,d);
            a = _mm_avg_epu8(a,_mm_srli_si128(a,4));
            b = _mm_avg_epu8(b,_mm_srli_si128(b,4));
            auto pixels = _mm_unpacklo_epi64(_mm_shuffle_epi32(a,0x88),_mm_shuffle_epi32(b,0x88));
            auto chroma = _mm_hadd_epi16(_mm_maddubs_epi16(pixels,u),_mm_maddubs_epi16(pixels,v));
            chroma = _mm_srli_epi16(_mm_add_epi16(chroma,bias),8);
            auto pairs = _mm_packus_epi16(chroma,chroma);
            auto interleaved = _mm_unpacklo_epi8(pairs,_mm_srli_si128(pairs,4));
            _mm_storel_epi64(reinterpret_cast<__m128i*>(uv+x),interleaved);
        }
        src+=width*8;
        dst+=width*2;
        uv+=width;
    }
}
#undef TRBOT_SSSE3
}
