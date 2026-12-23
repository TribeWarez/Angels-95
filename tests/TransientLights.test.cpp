// Effect lights (muzzle flash, sparks, spells) must get a slot.
// g++ -std=c++20 tests/TransientLights.test.cpp Source/Renderer/LitLightning.cpp Source/Renderer/rlights/rlights.cpp Source/Log.cpp -lraylib
#include "../Source/Renderer/LitLightning.hpp"
#include <cstdio>
int main() {
    auto& pool = LitLightning_TransientLights();
    int free = 0;
    for (const auto& n : pool) if (!n.active) ++free;
    const bool ok = (int)pool.size() == MAX_TRANSIENT_LIGHTS && free == MAX_TRANSIENT_LIGHTS;
    std::printf("%s: %d free effect-light slots\n", ok ? "PASS" : "FAIL", free);
    return ok ? 0 : 1;
}
