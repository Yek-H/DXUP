#include <windows.h>
#include <mmsystem.h>
#include <d3d11.h>
#include <dxgi1_2.h>
#include <iostream>

int main() {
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
  return 0;
}
