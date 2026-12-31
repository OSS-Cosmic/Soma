// Q leans left and E leans right (script/player/Player.hps, Lean).
#include "LuxScriptInput.h"

#include <cassert>

int main() {
  assert(hpl3input::LeanAmount(false, true) == 1.0f);
  assert(hpl3input::LeanAmount(true, false) == -1.0f);
  assert(hpl3input::LeanAmount(true, true) == 0.0f);
  assert(hpl3input::LeanAmount(false, false) == 0.0f);
}
