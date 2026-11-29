#include "util_config.h"

#include <iostream>
#include <limits>

namespace {
  bool checkBias(const char* name, const char* config, float original, float expected) {
    const auto settings = dxup::UserOverrides::fromConfig(dxup::Config(config));
    const float actual = settings.applySamplerLodBias(original, -16.0f, 15.99f);
    if (actual == expected)
      return true;
    std::cerr << name << ": expected bias " << expected << ", got " << actual << '\n';
    return false;
  }

  bool check(const char* name, const char* config, float originalMin, float originalMax,
             float expectedMin, float expectedMax) {
    const auto settings = dxup::UserOverrides::fromConfig(dxup::Config(config));
    settings.applySamplerLodRange(originalMin, originalMax);
    if (originalMin == expectedMin && originalMax == expectedMax)
      return true;
    std::cerr << name << ": expected " << expectedMin << ".." << expectedMax
              << ", got " << originalMin << ".." << originalMax << '\n';
    return false;
  }
}

int main() {
  bool ok = true;
  const float unlimited = (std::numeric_limits<float>::max)();
  ok &= check("unset", "", 0.0f, unlimited, 0.0f, unlimited);
  ok &= check("range", "d3d11.samplerMinLod = 6.0\nd3d11.samplerMaxLod = 15.0\n",
              0.0f, unlimited, 6.0f, 15.0f);
  ok &= check("min only", "d3d11.samplerMinLod = 6.0\n", 0.0f, 2.0f, 6.0f, 6.0f);
  ok &= check("max only", "d3d11.samplerMaxLod = 2.0\n", 4.0f, 12.0f, 2.0f, 2.0f);
  ok &= check("explicit zero", "d3d11.samplerMinLod = 0\nd3d11.samplerMaxLod = 0\n",
              1.0f, 9.0f, 0.0f, 0.0f);
  ok &= check("reversed range", "d3d11.samplerMinLod = 9\nd3d11.samplerMaxLod = 2\n",
              1.0f, 8.0f, 1.0f, 8.0f);
  ok &= check("malformed", "d3d11.samplerMinLod = invalid\nd3d11.samplerMaxLod = nan\n",
              1.0f, 8.0f, 1.0f, 8.0f);
  ok &= check("nonfinite", "d3d11.samplerMinLod = -inf\nd3d11.samplerMaxLod = inf\n",
              1.0f, 8.0f, 1.0f, 8.0f);
  ok &= check("case insensitive and duplicate", "D3D11.SAMPLERMINLOD = 1\nd3d11.samplerMinLod = 3\n", 0.0f, 8.0f, 3.0f, 8.0f);
  ok &= check("only max valid", "d3d11.samplerMinLod = nan\nd3d11.samplerMaxLod = 4\n",
              1.0f, 8.0f, 1.0f, 4.0f);
  ok &= check("fractional endpoints", "d3d11.samplerMinLod = 2.5\nd3d11.samplerMaxLod = 7.25\n",
              0.0f, 8.0f, 2.5f, 7.25f);
  ok &= checkBias("bias unset", "", -1.0f, -1.0f);
  ok &= checkBias("bias additive", "d3d11.samplerLodBias = 15", -1.0f, 14.0f);
  ok &= checkBias("bias upper clamp", "d3d11.samplerLodBias = 100", -1.0f, 15.99f);
  ok &= checkBias("bias lower clamp", "d3d11.samplerLodBias = -100", -1.0f, -16.0f);
  ok &= checkBias("bias NaN ignored", "d3d11.samplerLodBias = nan", -1.0f, -1.0f);
  ok &= checkBias("bias infinity ignored", "d3d11.samplerLodBias = inf", -1.0f, -1.0f);
  ok &= checkBias("fixed bias", "d3d11.samplerLodBias = 15\nd3d11.samplerLodBiasFixed = true", -1.0f, 15.0f);
  ok &= checkBias("fixed zero", "d3d11.samplerLodBias = 0\nd3d11.samplerLodBiasFixed = true", -1.0f, 0.0f);
  ok &= checkBias("fixed missing", "d3d11.samplerLodBiasFixed = true", -1.0f, -1.0f);
  ok &= checkBias("fixed invalid", "d3d11.samplerLodBias = invalid\nd3d11.samplerLodBiasFixed = true", -1.0f, -1.0f);
  ok &= checkBias("fixed clamp", "d3d11.samplerLodBias = 100\nd3d11.samplerLodBiasFixed = true", -1.0f, 15.99f);
  if (ok)
    std::cout << "Sampler LOD regression checks passed.\n";
  return ok ? 0 : 1;
}
