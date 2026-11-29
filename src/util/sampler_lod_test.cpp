#include "util_config.h"

#include <iostream>
#include <limits>

namespace {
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
  return ok ? 0 : 1;
}
