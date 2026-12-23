// g++ -std=c++20 -ISource -I<raylib>/src tests/GltfArmature.test.cpp -o test_gltf_armature
#include <cassert>
#include <cmath>
#include <cstdio>
#include "Renderer/Mesh/GltfArmature.hpp"

int main() {
    // RootNode > Armature(-90 X) > root joint(+90 X) > child joint
    const std::string json = R"({"nodes":[
        {"name":"RootNode","children":[1]},
        {"name":"Armature","rotation":[-0.7071068,0,0,0.7071068],"children":[2]},
        {"name":"Main","rotation":[0.7071068,0,0,0.7071068],"children":[3]},
        {"name":"Slide"}],
        "skins":[{"joints":[3,2]}]})";
    Transform t;
    assert(oz::gltfarm::ParentOfSkeleton(json, &t));
    assert(std::fabs(t.rotation.x + 0.7071068f) < 1e-4f);

    // A pose built from the joints alone (+90 X) must come back to identity.
    Transform pose{{0, 1, 0}, {0.7071068f, 0, 0, 0.7071068f}, {1, 1, 1}};
    Transform* poses = &pose;
    oz::ApplyArmature(t, &poses, 1, 1);
    assert(std::fabs(pose.rotation.w - 1.0f) < 1e-4f);
    assert(std::fabs(pose.translation.z + 1.0f) < 1e-4f && std::fabs(pose.translation.y) < 1e-4f);

    assert(!oz::gltfarm::ParentOfSkeleton(R"({"nodes":[{}]})", &t));   // unskinned
    assert(!oz::gltfarm::ParentOfSkeleton("{ truncated", &t));
    std::puts("GltfArmature: all tests passed");
}
