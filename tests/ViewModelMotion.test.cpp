// g++ -std=c++20 -ISource -I<raylib>/src tests/ViewModelMotion.test.cpp -o test_vm_motion
#include <cassert>
#include <initializer_list>
#include <cstdio>
#include "Renderer/ViewModelMotion.hpp"

int main() {
    using namespace oz;
    // A slash starts and ends at the held pose and crosses from right to left.
    for (float p : {0.0f, 1.0f, -1.0f, 2.0f}) {
        const VmMotion m = SlashMotion(p);
        assert(m.roll == 0.0f && m.pitch == 0.0f && m.move.x == 0.0f);
    }
    assert(SlashMotion(0.22f).roll < 0.0f && SlashMotion(0.50f).roll > 0.0f);
    assert(SlashMotion(0.50f).move.x < -0.3f && SlashMotion(0.50f).pitch < 0.0f);
    // No jumps anywhere along it.
    for (int i = 1; i <= 200; i++)
        assert(std::fabs(SlashMotion(i / 200.0f).roll - SlashMotion((i - 1) / 200.0f).roll) < 8.0f);

    assert(StrokeCurve(0.0f) == 0.0f && StrokeCurve(1.0f) == 0.0f && StrokeCurve(0.45f) == 1.0f);
    assert(PumpMotion(0.0f).roll == 0.0f);
    std::puts("ViewModelMotion: all tests passed");
}
