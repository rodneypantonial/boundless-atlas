// Test stand-in for Apex Radiance's apex_config.h: only what features/oop_client.cpp reads (run.ps1 compiles that file
// unchanged from an Apex checkout of PR #158 into a test ApexRadiance.asi).
#pragma once
#include <string>
#include <vector>
namespace ApexConfig {
struct Ui { bool restartHost = true; std::vector<std::string> oopPlugins; };
Ui& GetUi();
}
