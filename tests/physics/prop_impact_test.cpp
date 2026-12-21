#include "../../soma/src/game/LuxImpact.h"
#include <cassert>

int main()
{
    // Both Theta and Upsilon use a massless pane with BreakMinEnergy = 3.5.
    assert(LuxImpactEnergy(0, 1, 1) < 3.5f);
    assert(LuxImpactEnergy(0, 1, 6) == 18);
    assert(LuxImpactEnergy(1, 0, 6) == 18);
    assert(LuxImpactEnergy(0, 7, 1) == 3.5f);
    assert(LuxImpactEnergy(2, 2, 2) == 2);
    assert(LuxImpactEnergy(0, 0, 6) == 0);
    assert(LuxImpactEnergy(1, 0, -6) == 0);
}
