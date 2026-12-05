#include "rgbhsv.h"
#include <algorithm>

int32_t mapFloat(
    float x, float in_min, float in_max, float out_min, float out_max) {

  return round(
    (x - in_min) * (out_max - out_min) / (in_max - in_min) + out_min);
}

// all normalized
ColorHSV rgbToHsv(ColorRGB rgb)
{
    const auto& [r, g, b] = rgb;

    const auto chromaMax   = std::max(std::max(r, g), b);
    const auto chromaMin   = std::min(std::min(r, g), b);
    const auto chromaDelta = chromaMax - chromaMin;

    const auto saturation = chromaMax <= 0 ? 0 : chromaDelta / chromaMax;

    // clang-format off
    auto hue = [&] {
        if (chromaDelta <= 0) return 0.0f;   // undefined

        if      (chromaMax == r) return 60.0f * (std::fmod(((g - b) / chromaDelta), 6.0f));
        else if (chromaMax == g) return 60.0f * (((b - r) / chromaDelta) + 2);
        else if (chromaMax == b) return 60.0f * (((r - g) / chromaDelta) + 4);
        else    [[unlikely]]     return 0.0f;
    }();
    // clang-format on

    if (hue < 0) {
        hue = 360.0f + hue;
    }

    return { hue / 360.0f, saturation, chromaMax };
}

// all normalized
ColorRGB hsvToRgb(ColorHSV hsv)
{
    auto& [h, s, v]  = hsv;
    h               *= 360.0f;

    const auto chroma = v * s;
    const auto hPrime = (float)std::fmod(h / 60.0f, 6);
    const auto X      = chroma * float(1 - std::fabs(std::fmod(hPrime, 2) - 1));
    const auto m      = v - chroma;

    // clang-format off
    const auto [r, g, b] = [&]() -> ColorRGB {
        if      (hPrime <= 1) return { chroma, X, 0 };
        else if (hPrime <= 2) return { X, chroma, 0 };
        else if (hPrime <= 3) return { 0, chroma, X };
        else if (hPrime <= 4) return { 0, X, chroma };
        else if (hPrime <= 5) return { X, 0, chroma };
        else if (hPrime <= 6) return { chroma, 0, X };
        else    [[unlikely]]  return { 0, 0, 0 };
    }();
    // clang-format on

    return { r + m, g + m, b + m };
}

bool xyToRgb(float x, float y, ColorRGB &rgb)
{
    if ((x <= 0.0f) || (y <= 0.0f) || (x + y >= 1.0f)) {
        return false;
    }

    // xyY with Y = 1 -> XYZ
    const float X = x / y;
    const float Y = 1.0f;
    const float Z = (1.0f - x - y) / y;

    // XYZ -> linear sRGB (D65)
    float r =  3.2406f * X - 1.5372f * Y - 0.4986f * Z;
    float g = -0.9689f * X + 1.8758f * Y + 0.0415f * Z;
    float b =  0.0557f * X - 0.2040f * Y + 1.0570f * Z;

    // out of gamut - keep the hue, drop the negative part
    r = std::max(r, 0.0f);
    g = std::max(g, 0.0f);
    b = std::max(b, 0.0f);

    const float max_lin = std::max(std::max(r, g), b);

    if (max_lin <= 0.0f) {
        return false;
    }

    // full value first (Supla keeps colour at full value, brightness is
    // separate), then sRGB gamma
    r /= max_lin;
    g /= max_lin;
    b /= max_lin;

    auto gamma = [](float c) {
        return (c <= 0.0031308f) ? 12.92f * c :
                                   1.055f * std::pow(c, 1.0f / 2.4f) - 0.055f;
    };

    rgb = { gamma(r), gamma(g), gamma(b) };
    return true;
}
