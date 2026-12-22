#ifndef LUX_STATE_ARCHIVE_H
#define LUX_STATE_ARCHIVE_H

// Named values in a text form that fits an XML attribute, used by the script state
// part of save files (LuxScriptState.h). One function describes a class for both
// directions:
//
//   void cThing::SerializeState(cLuxStateArchive &ar) {
//     ar.Var("Active", mbActive);
//     ar.Var("Timers", m_mapTimers);
//   }
//
// Loading a name the save does not have leaves the variable alone, so members can be
// added and removed without breaking older saves.

#include <cstdint>
#include <deque>
#include <map>
#include <memory>
#include <set>
#include <string>
#include <type_traits>
#include <utility>
#include <vector>

#include "graphics/Color.h"
#include "math/MathTypes.h"
#include "math/Matrix.h"

class cLuxStateArchive {
public:
  /** Starts empty, for saving. */
  cLuxStateArchive() = default;
  /** Reads what ToString returned. */
  explicit cLuxStateArchive(const std::string &asText);

  bool IsLoading() const { return mbLoading; }
  std::string ToString() const;

  ///////////////////////////
  // Raw values, relative to the current scope
  void Set(const std::string &asName, const std::string &asValue) { m_mapValues[msScope + asName] = asValue; }
  /** NULL if the save has no such value. */
  const std::string *Get(const std::string &asName);

  ///////////////////////////
  // Scopes put "name." in front of every name used inside them.
  class cScope {
  public:
    cScope(cLuxStateArchive &aArchive, const std::string &asName) : mArchive(aArchive), mlSize(aArchive.msScope.size()) {
      mArchive.msScope += asName + ".";
    }
    ~cScope() { mArchive.msScope.resize(mlSize); }
    cScope(const cScope &) = delete;

  private:
    cLuxStateArchive &mArchive;
    size_t mlSize;
  };

  /** Loaded names nothing asked for, up to the first dot. Empty when saving. */
  std::set<std::string> GetUnusedNames() const;

  ///////////////////////////
  // Conversions
  static std::string FromFloats(const float *apX, size_t alNum);
  static std::string FromInts(const int64_t *apX, size_t alNum);
  /** False, with nothing written, unless the text holds exactly alNum numbers. */
  static bool ToFloats(const std::string &asText, float *apX, size_t alNum);
  static bool ToInts(const std::string &asText, int64_t *apX, size_t alNum);
  static std::string FromWide(const std::wstring &asX);
  static std::wstring ToWide(const std::string &asX);

  ///////////////////////////
  // Variables
  template <class T> void Var(const std::string &asName, T &aX) {
    if constexpr (std::is_same_v<T, std::string>) {
      if (!mbLoading) Set(asName, aX);
      else if (auto *p = Get(asName)) aX = *p;
    } else if constexpr (std::is_same_v<T, std::wstring>) {
      if (!mbLoading) Set(asName, FromWide(aX));
      else if (auto *p = Get(asName)) aX = ToWide(*p);
    } else if constexpr (std::is_same_v<T, float>) {
      Floats(asName, &aX, 1);
    } else if constexpr (std::is_arithmetic_v<T> || std::is_enum_v<T>) {
      static_assert(!std::is_floating_point_v<T>, "only float is supported");
      int64_t lX = static_cast<int64_t>(aX);
      if (!mbLoading) Set(asName, FromInts(&lX, 1));
      else if (auto *p = Get(asName); p && ToInts(*p, &lX, 1)) aX = static_cast<T>(lX);
    } else if constexpr (std::is_same_v<T, hpl::cVector2f>) {
      Floats(asName, &aX.x, 2);
    } else if constexpr (std::is_same_v<T, hpl::cVector3f>) {
      Floats(asName, &aX.x, 3);
    } else if constexpr (std::is_same_v<T, hpl::cColor>) {
      Floats(asName, &aX.r, 4);
    } else if constexpr (std::is_same_v<T, hpl::cMatrixf>) {
      Floats(asName, aX.v, 16);
    } else {
      cScope scope(*this, asName);
      aX.SerializeState(*this);
    }
  }

  template <class T> void Var(const std::string &asName, std::vector<T> &aX) { Sequence(asName, aX); }
  template <class T> void Var(const std::string &asName, std::deque<T> &aX) { Sequence(asName, aX); }

  template <class T> void Var(const std::string &asName, std::vector<std::unique_ptr<T>> &aX) {
    cScope scope(*this, asName);
    int lNum = static_cast<int>(aX.size());
    if (!BeginContainer(lNum)) return;
    if (mbLoading) {
      aX.clear();
      for (int i = 0; i < lNum; ++i) aX.push_back(std::make_unique<T>());
    }
    for (int i = 0; i < lNum; ++i) Var(std::to_string(i), *aX[i]);
  }

  template <class K, class V> void Var(const std::string &asName, std::map<K, V> &aX) {
    cScope scope(*this, asName);
    int lNum = static_cast<int>(aX.size());
    if (!BeginContainer(lNum)) return;
    if (mbLoading) {
      aX.clear();
      for (int i = 0; i < lNum; ++i) {
        cScope item(*this, std::to_string(i));
        K key{};
        Var("k", key);
        Var("v", aX[key]);
      }
      return;
    }
    int i = 0;
    for (auto &it : aX) {
      cScope item(*this, std::to_string(i++));
      K key = it.first;
      Var("k", key);
      Var("v", it.second);
    }
  }

private:
  void Floats(const std::string &asName, float *apX, size_t alNum) {
    if (!mbLoading) Set(asName, FromFloats(apX, alNum));
    else if (auto *p = Get(asName)) ToFloats(*p, apX, alNum);
  }

  /** Writes the size, or reads it: false if the container was not saved. */
  bool BeginContainer(int &alNum);

  template <class C> void Sequence(const std::string &asName, C &aX) {
    cScope scope(*this, asName);
    int lNum = static_cast<int>(aX.size());
    if (!BeginContainer(lNum)) return;
    if (mbLoading) {
      aX.clear();
      aX.resize(lNum);
    }
    for (int i = 0; i < lNum; ++i) Var(std::to_string(i), aX[i]);
  }

  bool mbLoading = false;
  std::string msScope;
  std::map<std::string, std::string> m_mapValues;
  std::set<std::string> m_setUsed;
};

#endif // LUX_STATE_ARCHIVE_H
