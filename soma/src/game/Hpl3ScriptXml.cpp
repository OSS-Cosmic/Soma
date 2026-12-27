// XML documents as the scripts see them (cResources_LoadXmlDocument). Read only:
// no shipped script changes or saves one, so those methods stay unimplemented.
// The script handles are the parsed tinyxml2 nodes themselves; an iXmlDocument
// is the document's root element.
#include "Hpl3ScriptApi.h"
#include "engine/Engine.h"
#include "impl/Reflection.h"
#include <tinyxml2.h>
#include "resources/LanguageFile.h"
#include "resources/Resources.h"
#include "resources/XmlHelper.h"
#include <cstring>
#include <deque>
#include <memory>
#include <vector>

namespace hpl3script {
using namespace hpl;
namespace {

using tinyxml2::XMLElement;
using tinyxml2::XMLNode;
using tinyxml2::XMLText;

enum class XmlType { Element, Text };

struct ScriptXmlIterator {
  XMLNode *mpNext = nullptr;
};

// What the scripts need beyond the parsed tree. Set as the XMLDocument's user
// data. Deques, since scripts hold pointers to the entries.
struct ScriptXmlState {
  XMLElement *mpRoot = nullptr;
  std::deque<tString> mValues; // GetValue() results, made on first use
  // Script handles are not counted, so iterators live as long as the document.
  std::deque<ScriptXmlIterator> mIterators;
};

std::vector<std::unique_ptr<ScriptXmlState>> gDocuments;

ScriptXmlState &StateOf(XMLNode *apNode) {
  return *static_cast<ScriptXmlState *>(apNode->GetDocument()->GetUserData());
}

// The script declaration returns a reference, so the string has to be stored.
// Each node's user data points at its own.
const tString &GetValue(XMLNode *apNode) {
  auto *pValue = static_cast<tString *>(apNode->GetUserData());
  if (!pValue) {
    pValue = &StateOf(apNode).mValues.emplace_back(apNode->Value());
    apNode->SetUserData(pValue);
  }
  return *pValue;
}

// First element or text from apNode on. Comments are left out: scripts call
// ToElement() on every child.
XMLNode *SkipToVisible(XMLNode *apNode) {
  while (apNode && !apNode->ToElement() && !apNode->ToText()) apNode = apNode->NextSibling();
  return apNode;
}

XMLNode *GetParent(XMLNode *apNode) {
  XMLNode *pParent = apNode->Parent();
  return pParent ? pParent->ToElement() : nullptr; // the root has none
}

XMLText *FirstText(XMLNode *apNode, const char *apText) {
  for (XMLNode *pChild = apNode->FirstChild(); pChild; pChild = pChild->NextSibling())
    if (XMLText *pText = pChild->ToText(); pText && (!apText || !std::strcmp(pText->Value(), apText))) return pText;
  return nullptr;
}

XMLElement *LoadXmlDocument(const tString &asFile) {
  XMLElement *pRoot = Interface<cEngine>::Get()->GetResources()->LoadXmlDocument(asFile);
  if (!pRoot) return nullptr;
  auto &pState = gDocuments.emplace_back(std::make_unique<ScriptXmlState>());
  pState->mpRoot = pRoot;
  pRoot->GetDocument()->SetUserData(pState.get());
  return pRoot;
}

void DestroyXmlDocument(XMLElement *apRoot) {
  // Look the pointer up before using it: it may already be destroyed.
  if (!std::erase_if(gDocuments, [&](const auto &pState) { return pState->mpRoot == apRoot; })) return;
  Interface<cEngine>::Get()->GetResources()->DestroyXmlDocument(apRoot);
}

template <class T> void ReflectNodeMethods(cReflectClass<T> &binding) {
  binding.template Adapter<[](T *p) -> const tString & { return GetValue(p); }>("const tString& GetValue()");
  binding.template Adapter<[](T *p) { return static_cast<int>(p->ToText() ? XmlType::Text : XmlType::Element); }>(
      "eXmlNodeType GetType()");
  binding.template Adapter<[](T *p) { return GetParent(p); }>("iXmlNode@ GetParent()");
  binding.template Adapter<[](T *p) { return p->ToElement(); }>("cXmlElement@ ToElement()");
  binding.template Adapter<[](T *p) { return p->ToText(); }>("cXmlText@ ToText()");
  binding.template Adapter<[](T *p) { return p->FirstChildElement(); }>("cXmlElement@ GetFirstElement()");
  binding.template Adapter<[](T *p, const tString &asName) { return p->FirstChildElement(asName.c_str()); }>(
      "cXmlElement@ GetFirstElement(const tString&in asName)");
  binding.template Adapter<[](T *p) { return FirstText(p, nullptr); }>("cXmlText@ GetFirstText()");
  binding.template Adapter<[](T *p, const tString &asText) { return FirstText(p, asText.c_str()); }>(
      "cXmlText@ GetFirstText(const tString&in asText)");
  binding.template Adapter<[](T *p) {
    return &StateOf(p).mIterators.emplace_back(ScriptXmlIterator{SkipToVisible(p->FirstChild())});
  }>("cXmlNodeListIterator@ GetChildIterator()");
}

void ReflectAttributes(cReflectClass<XMLElement> &binding) {
  binding.Adapter<&GetAttributeString>("tString GetAttributeString(const tString&in asName, const tString&in asDefault)");
  binding.Adapter<&GetAttributeFloat>("float GetAttributeFloat(const tString&in asName, float afDefault)");
  binding.Adapter<&GetAttributeInt>("int GetAttributeInt(const tString&in asName, int alDefault)");
  binding.Adapter<&GetAttributeBool>("bool GetAttributeBool(const tString&in asName, bool abDefault)");
  binding.Adapter<&GetAttributeVector2f>(
      "cVector2f GetAttributeVector2f(const tString&in asName, const cVector2f&in avDefault)");
  binding.Adapter<&GetAttributeVector3f>(
      "cVector3f GetAttributeVector3f(const tString&in asName, const cVector3f&in avDefault)");
  binding.Adapter<&GetAttributeColor>("cColor GetAttributeColor(const tString&in asName, const cColor&in aDefault)");
}

XMLNode *PeekNext(ScriptXmlIterator *apIt) { return apIt->mpNext; }

// iXmlDocument and cXmlElement are the same C++ type, so Cast<> would let any
// element become a document. Only the root is one.
XMLNode *DocumentToNode(XMLElement *apRoot) { return apRoot; }
XMLElement *NodeToDocument(XMLNode *apNode) { return GetParent(apNode) ? nullptr : apNode->ToElement(); }

} // namespace

void ReflectXml(hpl::IReflection &reflection) {
  auto node = reflection.Class<XMLNode>("iXmlNode");
  ReflectNodeMethods(node);

  auto element = reflection.Class<XMLElement>("cXmlElement");
  element.Cast<XMLNode>("iXmlNode");
  ReflectNodeMethods(element);
  ReflectAttributes(element);

  auto text = reflection.Class<XMLText>("cXmlText");
  text.Cast<XMLNode>("iXmlNode");
  ReflectNodeMethods(text);

  auto document = reflection.Class<XMLElement>("iXmlDocument");
  document.Adapter<&DocumentToNode>("iXmlNode@ opImplCast()");
  document.Adapter<&DocumentToNode>("const iXmlNode@ opImplCast() const");
  node.Adapter<&NodeToDocument>("iXmlDocument@ opCast()");
  node.Adapter<&NodeToDocument>("const iXmlDocument@ opCast() const");
  ReflectNodeMethods(document);
  ReflectAttributes(document);

  auto iterator = reflection.Class<ScriptXmlIterator>("cXmlNodeListIterator");
  iterator.Adapter<[](ScriptXmlIterator *p) { return PeekNext(p) != nullptr; }>("bool HasNext()");
  iterator.Adapter<[](ScriptXmlIterator *p) {
    XMLNode *pNode = p->mpNext;
    if (pNode) p->mpNext = SkipToVisible(pNode->NextSibling());
    return pNode;
  }>("iXmlNode@ Next()");
  iterator.Adapter<&PeekNext>("iXmlNode@ PeekNext()");

  reflection.Function<&LoadXmlDocument>("iXmlDocument@ cResources_LoadXmlDocument(const tString&in asFile)");
  reflection.Function<&DestroyXmlDocument>("void cResources_DestroyXmlDocument(iXmlDocument@ apDoc)");
  reflection.Function<&cLanguageFile::DecodeText>("tWString cString_GetDecodedString(const tString&in asStr)");
}

} // namespace hpl3script
