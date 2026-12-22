// XML documents as the scripts see them (cResources_LoadXmlDocument). Read only:
// no shipped script changes or saves one, so those methods stay unimplemented.
#include "Hpl3ScriptApi.h"
#include "engine/Engine.h"
#include "impl/Reflection.h"
#include <tinyxml2.h>
#include "resources/LanguageFile.h"
#include "resources/Resources.h"
#include "system/String.h"
#include <algorithm>
#include <map>
#include <memory>
#include <vector>

namespace hpl3script {
using namespace hpl;
namespace {

enum class XmlType { Element, Text };

struct ScriptXmlElement;
struct ScriptXmlText;
struct ScriptXmlIterator;

struct ScriptXmlNode {
  XmlType mType = XmlType::Element;
  tString msValue; // an element's tag, or the text
  ScriptXmlNode *mpParent = nullptr;
  std::vector<std::unique_ptr<ScriptXmlNode>> mvChildren;
  // Script handles are not counted, so iterators live as long as the document.
  std::vector<std::unique_ptr<ScriptXmlIterator>> mvIterators;

  virtual ~ScriptXmlNode();

  ScriptXmlNode *Find(XmlType aType, const tString *apValue) const {
    for (const auto &pChild : mvChildren)
      if (pChild->mType == aType && (!apValue || pChild->msValue == *apValue)) return pChild.get();
    return nullptr;
  }
};

struct ScriptXmlIterator {
  ScriptXmlNode *mpNode = nullptr;
  size_t mlNext = 0;
};

ScriptXmlNode::~ScriptXmlNode() = default;

struct ScriptXmlElement : ScriptXmlNode {
  std::map<tString, tString> mAttributes;

  const char *Attribute(const tString &asName) const {
    auto it = mAttributes.find(asName);
    return it == mAttributes.end() ? nullptr : it->second.c_str();
  }
};

struct ScriptXmlText : ScriptXmlNode {
  ScriptXmlText() { mType = XmlType::Text; }
};

// The document is its own root element.
struct ScriptXmlDocument : ScriptXmlElement {};

void CopyElement(const tinyxml2::XMLElement &aFrom, ScriptXmlElement &aTo) {
  aTo.msValue = aFrom.Name();
  for (auto *pAttr = aFrom.FirstAttribute(); pAttr; pAttr = pAttr->Next())
    aTo.mAttributes[pAttr->Name()] = pAttr->Value();
  // Comments are left out: scripts call ToElement() on every child.
  for (auto *pNode = aFrom.FirstChild(); pNode; pNode = pNode->NextSibling()) {
    std::unique_ptr<ScriptXmlNode> pChild;
    if (auto *pElement = pNode->ToElement()) {
      auto pNew = std::make_unique<ScriptXmlElement>();
      CopyElement(*pElement, *pNew);
      pChild = std::move(pNew);
    } else if (auto *pText = pNode->ToText()) {
      pChild = std::make_unique<ScriptXmlText>();
      pChild->msValue = pText->Value();
    }
    if (!pChild) continue;
    pChild->mpParent = &aTo;
    aTo.mvChildren.push_back(std::move(pChild));
  }
}

std::vector<std::unique_ptr<ScriptXmlDocument>> gDocuments;

ScriptXmlDocument *LoadXmlDocument(const tString &asFile) {
  cResources *pResources = Interface<cEngine>::Get()->GetResources();
  tinyxml2::XMLElement *pRoot = pResources->LoadXmlDocument(asFile);
  if (!pRoot) return nullptr;
  gDocuments.push_back(std::make_unique<ScriptXmlDocument>());
  CopyElement(*pRoot, *gDocuments.back());
  pResources->DestroyXmlDocument(pRoot);
  return gDocuments.back().get();
}

void DestroyXmlDocument(ScriptXmlDocument *apDoc) {
  std::erase_if(gDocuments, [&](const auto &pDoc) { return pDoc.get() == apDoc; });
}

template <class T> void ReflectNodeMethods(cReflectClass<T> &binding) {
  binding.template Adapter<[](T *p) -> const tString & { return p->msValue; }>("const tString& GetValue()");
  binding.template Adapter<[](T *p) { return static_cast<int>(p->mType); }>("eXmlNodeType GetType()");
  binding.template Adapter<[](T *p) { return p->mpParent; }>("iXmlNode@ GetParent()");
  binding.template Adapter<[](T *p) { return dynamic_cast<ScriptXmlElement *>(static_cast<ScriptXmlNode *>(p)); }>(
      "cXmlElement@ ToElement()");
  binding.template Adapter<[](T *p) { return dynamic_cast<ScriptXmlText *>(static_cast<ScriptXmlNode *>(p)); }>(
      "cXmlText@ ToText()");
  binding.template Adapter<[](T *p) { return static_cast<ScriptXmlElement *>(p->Find(XmlType::Element, nullptr)); }>(
      "cXmlElement@ GetFirstElement()");
  binding.template Adapter<[](T *p, const tString &asName) {
    return static_cast<ScriptXmlElement *>(p->Find(XmlType::Element, &asName));
  }>("cXmlElement@ GetFirstElement(const tString&in asName)");
  binding.template Adapter<[](T *p) { return static_cast<ScriptXmlText *>(p->Find(XmlType::Text, nullptr)); }>(
      "cXmlText@ GetFirstText()");
  binding.template Adapter<[](T *p, const tString &asText) {
    return static_cast<ScriptXmlText *>(p->Find(XmlType::Text, &asText));
  }>("cXmlText@ GetFirstText(const tString&in asText)");
  binding.template Adapter<[](T *p) {
    p->mvIterators.push_back(std::make_unique<ScriptXmlIterator>(ScriptXmlIterator{p, 0}));
    return p->mvIterators.back().get();
  }>("cXmlNodeListIterator@ GetChildIterator()");
}

template <class T> void ReflectAttributes(cReflectClass<T> &binding) {
  binding.template Adapter<[](T *p, const tString &asName, const tString &asDefault) {
    const char *pValue = p->Attribute(asName);
    return pValue ? tString(pValue) : asDefault;
  }>("tString GetAttributeString(const tString&in asName, const tString&in asDefault)");
  binding.template Adapter<[](T *p, const tString &asName, float afDefault) {
    return cString::ToFloat(p->Attribute(asName), afDefault);
  }>("float GetAttributeFloat(const tString&in asName, float afDefault)");
  binding.template Adapter<[](T *p, const tString &asName, int alDefault) {
    return cString::ToInt(p->Attribute(asName), alDefault);
  }>("int GetAttributeInt(const tString&in asName, int alDefault)");
  binding.template Adapter<[](T *p, const tString &asName, bool abDefault) {
    return cString::ToBool(p->Attribute(asName), abDefault);
  }>("bool GetAttributeBool(const tString&in asName, bool abDefault)");
  binding.template Adapter<[](T *p, const tString &asName, const cVector2f &avDefault) {
    return cString::ToVector2f(p->Attribute(asName), avDefault);
  }>("cVector2f GetAttributeVector2f(const tString&in asName, const cVector2f&in avDefault)");
  binding.template Adapter<[](T *p, const tString &asName, const cVector3f &avDefault) {
    return cString::ToVector3f(p->Attribute(asName), avDefault);
  }>("cVector3f GetAttributeVector3f(const tString&in asName, const cVector3f&in avDefault)");
  binding.template Adapter<[](T *p, const tString &asName, const cColor &aDefault) {
    return cString::ToColor(p->Attribute(asName), aDefault);
  }>("cColor GetAttributeColor(const tString&in asName, const cColor&in aDefault)");
}

ScriptXmlNode *PeekNext(ScriptXmlIterator *apIt) {
  return apIt->mlNext < apIt->mpNode->mvChildren.size() ? apIt->mpNode->mvChildren[apIt->mlNext].get() : nullptr;
}

} // namespace

void ReflectXml(hpl::IReflection &reflection) {
  auto node = reflection.Class<ScriptXmlNode>("iXmlNode");
  ReflectNodeMethods(node);

  auto element = reflection.Class<ScriptXmlElement>("cXmlElement");
  element.Cast<ScriptXmlNode>("iXmlNode");
  ReflectNodeMethods(element);
  ReflectAttributes(element);

  auto text = reflection.Class<ScriptXmlText>("cXmlText");
  text.Cast<ScriptXmlNode>("iXmlNode");
  ReflectNodeMethods(text);

  auto document = reflection.Class<ScriptXmlDocument>("iXmlDocument");
  document.Cast<ScriptXmlNode>("iXmlNode");
  ReflectNodeMethods(document);
  ReflectAttributes(document);

  auto iterator = reflection.Class<ScriptXmlIterator>("cXmlNodeListIterator");
  iterator.Adapter<[](ScriptXmlIterator *p) { return PeekNext(p) != nullptr; }>("bool HasNext()");
  iterator.Adapter<[](ScriptXmlIterator *p) {
    ScriptXmlNode *pNode = PeekNext(p);
    if (pNode) ++p->mlNext;
    return pNode;
  }>("iXmlNode@ Next()");
  iterator.Adapter<&PeekNext>("iXmlNode@ PeekNext()");

  reflection.Function<&LoadXmlDocument>("iXmlDocument@ cResources_LoadXmlDocument(const tString&in asFile)");
  reflection.Function<&DestroyXmlDocument>("void cResources_DestroyXmlDocument(iXmlDocument@ apDoc)");
  reflection.Function<&cLanguageFile::DecodeText>("tWString cString_GetDecodedString(const tString&in asStr)");
}

} // namespace hpl3script
