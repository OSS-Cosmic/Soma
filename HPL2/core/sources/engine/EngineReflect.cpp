#include "impl/ReflectContext.h"

namespace hpl {
void ReflectAi(ReflectContext&);
void ReflectInput(ReflectContext&);
void ReflectScene(ReflectContext&);
void ReflectGraphics(ReflectContext&);
void ReflectMath(ReflectContext&);
void ReflectResources(ReflectContext&);
void ReflectGui(ReflectContext&);
void ReflectSound(ReflectContext&);
void ReflectSystem(ReflectContext&);
void ReflectPhysics(ReflectContext&);

void ReflectEngine(ReflectContext& context) {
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
