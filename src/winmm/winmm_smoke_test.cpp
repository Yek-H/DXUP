#include <windows.h>
#include <mmsystem.h>
#include <d3d11.h>
#include <dxgi1_2.h>
#include <iostream>
#include <cstring>
#include <wrl/client.h>

namespace {
  using Microsoft::WRL::ComPtr;

  // Match the existing DXUP device identity, not just ID3D11Device. Native
  // fallback can also create a sampler, but would not exercise DXUP.
  constexpr GUID kDxupDeviceIid =
    { 0x5c2e0c4b, 0x6f61, 0x4a57, { 0x9d, 0x8e, 0x2b, 0x5b, 0x3f, 0x1d, 0x7a, 0x10 } };

  int verifyGraphicsDevice(HMODULE module) {
    auto createDevice = reinterpret_cast<PFN_D3D11_CREATE_DEVICE>(
      GetProcAddress(module, "D3D11CreateDevice"));
    if (!createDevice)
      return 4;

    ComPtr<ID3D11Device> device;
    ComPtr<ID3D11DeviceContext> context;
    D3D_FEATURE_LEVEL chosen{};
    const D3D_FEATURE_LEVEL requested[] = { D3D_FEATURE_LEVEL_11_0 };
    HRESULT hr = createDevice(nullptr, D3D_DRIVER_TYPE_WARP, nullptr, 0,
      requested, 1, D3D11_SDK_VERSION, device.GetAddressOf(), &chosen,
      context.GetAddressOf());
    if (FAILED(hr) || !device || !context || chosen != requested[0]) {
      std::cerr << "WARP device creation failed: 0x" << std::hex
                << static_cast<unsigned>(hr) << '\n';
      return 5;
    }

    ComPtr<IUnknown> identity;
    hr = device->QueryInterface(kDxupDeviceIid,
      reinterpret_cast<void**>(identity.GetAddressOf()));
    if (FAILED(hr) || !identity) {
      std::cerr << "Native fallback: a real DXUP backend device was not created\n";
      return 6;
    }

    D3D11_SAMPLER_DESC desc{};
    desc.Filter = D3D11_FILTER_MIN_MAG_MIP_LINEAR;
    desc.AddressU = desc.AddressV = desc.AddressW = D3D11_TEXTURE_ADDRESS_CLAMP;
    desc.MaxAnisotropy = 1;
    desc.ComparisonFunc = D3D11_COMPARISON_NEVER;
    desc.MaxLOD = D3D11_FLOAT32_MAX;
    ComPtr<ID3D11SamplerState> sampler;
    hr = device->CreateSamplerState(&desc, sampler.GetAddressOf());
    if (FAILED(hr) || !sampler) {
      std::cerr << "DXUP sampler creation failed: 0x" << std::hex
                << static_cast<unsigned>(hr) << '\n';
      return 7;
    }
    D3D11_SAMPLER_DESC visible{};
    sampler->GetDesc(&visible);
    if (visible.MinLOD != desc.MinLOD || visible.MaxLOD != desc.MaxLOD ||
        visible.MipLODBias != desc.MipLODBias) {
      std::cerr << "Sampler API descriptor no longer matches caller input\n";
      return 8;
    }
    ID3D11SamplerState* state = sampler.Get();
    context->PSSetSamplers(0, 1, &state);
    ComPtr<ID3D11SamplerState> bound;
    context->PSGetSamplers(0, 1, bound.GetAddressOf());
    if (bound.Get() != sampler.Get()) {
      std::cerr << "DXUP sampler binding failed\n";
      return 9;
    }
    context->ClearState();
    std::cout << "Actual DXUP WARP device and sampler creation/binding verified\n";
    return 0;
  }
}

int main(int argc, char** argv) {
  // The local WinMM must preserve multimedia behavior while providing
  // graphics entry points in the same module.
  TIMECAPS capabilities{};
  const DWORD timestamp = timeGetTime();
  if (timeGetDevCaps(&capabilities, sizeof(capabilities)) != TIMERR_NOERROR ||
      capabilities.wPeriodMin == 0) {
    std::cerr << "Native multimedia forwarding failed\n";
    return 1;
  }
  HMODULE module = GetModuleHandleW(L"winmm.dll");
  auto initialize = module ? reinterpret_cast<UINT (WINAPI*)()>(
      GetProcAddress(module, "DXUPWinmmInitialize")) : nullptr;
  if (!initialize || initialize() < 2 ||
      !GetProcAddress(module, "D3D11CreateDevice") ||
      !GetProcAddress(module, "CreateDXGIFactory1")) {
    std::cerr << "Standalone graphics import integration failed\n";
    return 2;
  }
  // Intentionally invalid inputs: exercise the routed entry points without
  // requiring a physical GPU or a window on the GitHub runner.
  if (D3D11CreateDevice(nullptr, D3D_DRIVER_TYPE_UNKNOWN, nullptr, 0, nullptr, 0,
      D3D11_SDK_VERSION, nullptr, nullptr, nullptr) != E_INVALIDARG ||
      CreateDXGIFactory1(__uuidof(IDXGIFactory1), nullptr) != E_INVALIDARG) {
    std::cerr << "Graphics entry point validation failed\n";
    return 3;
  }
  std::cout << "WinMM forwarding and opt-in graphics imports verified (" << timestamp << ")\n";
  return argc == 2 && std::strcmp(argv[1], "--device") == 0
    ? verifyGraphicsDevice(module) : 0;
}
