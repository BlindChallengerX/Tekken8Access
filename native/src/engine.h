// Finds the engine addresses the reader needs in the running Polaris-Win64-Shipping.exe by
// byte signature (tools/make_sigs.py makes and checks them), so a game patch that leaves the
// code alone does not break the mod.
#pragma once

#include "unreal.h"

#include <string>

namespace t8 {

struct EngineScan {
    EngineApi api;
    Address process_local_script_function{};
    std::string report;  // one line per anchor, for the log
    bool ok{};
};

EngineScan scan_engine(Address module_base);

// Check the scanned anchors against live engine data once the engine is up: the name table
// must hold "None" at index 0 and ProcessEvent must be UObject vtable slot 77.
bool validate_engine(Unreal& engine, const EngineScan& scan, std::string& report);

}
