#include "impl/Reflection.h"

namespace hpl {
void ReflectEngine(IReflection& context) {
  ReflectAi(context);
  ReflectInput(context);
  ReflectScene(context);
  ReflectGraphics(context);
  ReflectMath(context);
  ReflectResources(context);
  ReflectGui(context);
  ReflectSound(context);
  ReflectSystem(context);
  ReflectPhysics(context);
}

} // namespace hpl
