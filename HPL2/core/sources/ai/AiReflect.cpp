#include "ai/AINodeContainer.h"
#include "impl/ReflectContext.h"
#include "impl/ScriptMathTypes.h"

namespace hpl {

void cAINode::Reflect(ReflectContext& context) {
  auto binding = context.Class<cAINode>("cAINode");
  binding.Method<&cAINode::GetPosition>("const cVector3f& GetPosition()");
  binding.Method<&cAINode::GetName>("const tString& GetName()");
  binding.Method<&cAINode::GetID>("int GetID()");
}

void cAINodeContainer::Reflect(ReflectContext& context) {
  auto binding = context.Class<cAINodeContainer>("cAINodeContainer");
  binding.Method<&cAINodeContainer::GetNodeName>("const tString& GetNodeName()");
  binding.Method<&cAINodeContainer::GetName>("const tString& GetName()");
  binding.Method<&cAINodeContainer::GetCollideSize>("const cVector3f& GetCollideSize()");
  binding.Method<&cAINodeContainer::GetNodeNum>("int GetNodeNum() const");
  binding.Method<&cAINodeContainer::GetNode>("cAINode@ GetNode(int alIdx)");
  binding.Method<&cAINodeContainer::GetNodeFromName>("cAINode@ GetNodeFromName(const tString &in asName)");
  binding.Method<&cAINodeContainer::GetNodeFromID>("cAINode@ GetNodeFromID(int alID)");
}

void cAINodeIterator::Reflect(ReflectContext& context) {
  auto binding = context.Class<cAINodeIterator>("cAINodeIterator");
  binding.Method<&cAINodeIterator::HasNext>("bool HasNext()");
  binding.Method<&cAINodeIterator::Next>("cAINode@ Next()");
}

void ReflectAi(ReflectContext& context) {
  cAINode::Reflect(context);
  cAINodeContainer::Reflect(context);
  cAINodeIterator::Reflect(context);
}

} // namespace hpl
