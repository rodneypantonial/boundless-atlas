// Test ApexRadiance.asi (x86): Apex's real game-side client features/oop_client.cpp (PR #158, with its ApexOop_*
// exports) plus what RestartHost::Start would do: list the plugins, create the section, start the 64-bit host.
#include "apex_config.h"
#include "apex_log.h"
#include "oop_client.h"
#include <stdio.h>

ApexConfig::Ui& ApexConfig::GetUi() { static Ui u; return u; }
void ApexStubLog(const std::string& line) { printf("[apex stub] %s\n", line.c_str()); }

static PROCESS_INFORMATION g_pi;

// plugin: one name for [oop] plugins, or "" for none. False: the host did not start.
extern "C" __declspec(dllexport) bool __cdecl ApexTest_Start(const wchar_t* hostExe, const char* plugin) {
  if (plugin && *plugin) ApexConfig::GetUi().oopPlugins.push_back(plugin);
  OopClient::EnablePlugins();
  wchar_t line[MAX_PATH + 32];
  swprintf_s(line, L"\"%s\" %lu", hostExe, GetCurrentProcessId());
  STARTUPINFOW si{sizeof si};
  return CreateProcessW(hostExe, line, nullptr, nullptr, FALSE, 0, nullptr, nullptr, &si, &g_pi) != FALSE;
}
extern "C" __declspec(dllexport) void __cdecl ApexTest_Kill() {
  TerminateProcess(g_pi.hProcess, 9);
  WaitForSingleObject(g_pi.hProcess, 5000);
}
