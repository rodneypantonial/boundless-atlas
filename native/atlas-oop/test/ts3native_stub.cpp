// Test ts3native.asi (x86): only the caps block the Atlas gate's D5 reads.
extern "C" __declspec(dllexport) unsigned ts3native_caps[2] = {1, 0};
