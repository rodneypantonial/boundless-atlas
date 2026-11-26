// Test stand-in for Apex Radiance's apex_log.h (see apex_config.h).
#pragma once
#include <string>
void ApexStubLog(const std::string& line);
#define LOG_WARNING(s) ApexStubLog(s)
