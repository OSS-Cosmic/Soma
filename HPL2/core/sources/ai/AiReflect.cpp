#include "ai/AINodeContainer.h"
#include "impl/Reflection.h"
#include "impl/ScriptBind.h"
#include "impl/ScriptMathTypes.h"
#include <angelscript.h>

namespace hpl {

void cAINode::Reflect(IReflection& context) {
  auto binding = context.Class<cAINode>("cAINode");
  binding.Method<&cAINode::GetPosition>("const cVector3f& GetPosition()");
  binding.Method<&cAINode::GetName>("const tString& GetName()");
  binding.Method<&cAINode::GetID>("int GetID()");
}

void cAINodeContainer::Reflect(IReflection& context) {
  auto binding = context.Class<cAINodeContainer>("cAINodeContainer");
  binding.Method<&cAINodeContainer::GetNodeName>("const tString& GetNodeName()");
  binding.Method<&cAINodeContainer::GetName>("const tString& GetName()");
  binding.Method<&cAINodeContainer::GetCollideSize>("const cVector3f& GetCollideSize()");
  binding.Method<&cAINodeContainer::GetNodeNum>("int GetNodeNum() const");
  binding.Method<&cAINodeContainer::GetNode>("cAINode@ GetNode(int alIdx)");
  binding.Method<&cAINodeContainer::GetNodeFromName>("cAINode@ GetNodeFromName(const tString &in asName)");
  binding.Adapter<[](cAINodeContainer* c, const cVector3f& pos, float radius) {
    return hplNew(cAINodeIterator, (c, pos, radius));
  }>("cAINodeIterator@ GetNodeIterator(const cVector3f &in avPosition, float afRadius)");
  binding.Method<&cAINodeContainer::GetNodeFromID>("cAINode@ GetNodeFromID(int alID)");
}

void cAINodeIterator::Reflect(IReflection& context) {
  auto binding = context.Class<cAINodeIterator>("cAINodeIterator", asOBJ_REF);
  binding.Behaviour(asBEHAVE_ADDREF, "void f()", &script::GenObj<+[](cAINodeIterator* it) { it->AddRef(); }>);
  binding.Behaviour(asBEHAVE_RELEASE, "void f()", &script::GenObj<+[](cAINodeIterator* it) { it->Release(); }>);
  binding.Method<&cAINodeIterator::HasNext>("bool HasNext()");
  binding.Method<&cAINodeIterator::Next>("cAINode@ Next()");
}

void ReflectAi(IReflection& context) {
  cAINode::Reflect(context);
  cAINodeContainer::Reflect(context);
  cAINodeIterator::Reflect(context);
}

} // namespace hpl
