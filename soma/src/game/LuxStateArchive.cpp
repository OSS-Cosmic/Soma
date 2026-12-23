#include "LuxStateArchive.h"

#include <charconv>
#include <limits>
#include <locale>
#include <sstream>
#include <type_traits>

namespace {

// Everything that has a meaning in the format or in XML is written as %XX.
void Escape(std::string &asOut, const std::string &asIn) {
  static const char *kHex = "0123456789ABCDEF";
  for (unsigned char c : asIn) {
    if (c < 32 || c >= 127 || c == '%' || c == ';' || c == '=' || c == '"' || c == '\'' || c == '<' || c == '>' || c == '&') {
      asOut += '%';
      asOut += kHex[c >> 4];
      asOut += kHex[c & 15];
    } else {
      asOut += static_cast<char>(c);
    }
  }
}

std::string Unescape(const char *apStart, const char *apEnd) {
  std::string sOut;
  for (const char *p = apStart; p < apEnd; ++p) {
    unsigned lX = 0;
    if (*p == '%' && apEnd - p > 2 && std::from_chars(p + 1, p + 3, lX, 16).ptr == p + 3) {
      sOut += static_cast<char>(lX);
      p += 2;
    } else {
      sOut += *p;
    }
  }
  return sOut;
}

// to_chars and from_chars: the user's locale must not change the decimal point.
template <class T> std::string Join(const T *apX, size_t alNum) {
  std::string sOut;
  char vBuffer[64];
  for (size_t i = 0; i < alNum; ++i) {
    if (i) sOut += ' ';
#if defined(__APPLE__)
    // Apple's libc++ gates floating-point to_chars (macOS 13.3) and
    // from_chars (macOS 26) behind newer OS versions than we target.
    if constexpr (std::is_floating_point_v<T>) {
      std::ostringstream oStream;
      oStream.imbue(std::locale::classic());
      oStream.precision(std::numeric_limits<T>::max_digits10);
      oStream << apX[i];
      sOut += oStream.str();
    } else
#endif
    {
      sOut.append(vBuffer, std::to_chars(vBuffer, vBuffer + sizeof(vBuffer), apX[i]).ptr);
    }
  }
  return sOut;
}

template <class T> bool Split(const std::string &asText, std::vector<T> &avOut) {
  const char *p = asText.data(), *pEnd = p + asText.size();
  while (true) {
    while (p < pEnd && *p == ' ') ++p;
    if (p == pEnd) return true;
    T x{};
#if defined(__APPLE__)
    if constexpr (std::is_floating_point_v<T>) {
      const char *pToken = p;
      while (pToken < pEnd && *pToken != ' ') ++pToken;
      std::istringstream iStream(std::string(p, pToken));
      iStream.imbue(std::locale::classic());
      iStream >> x;
      if (iStream.fail() || iStream.peek() != std::char_traits<char>::eof()) return false;
      avOut.push_back(x);
      p = pToken;
    } else
#endif
    {
      auto result = std::from_chars(p, pEnd, x);
      if (result.ec != std::errc()) return false;
      avOut.push_back(x);
      p = result.ptr;
    }
  }
}

template <class T> bool SplitExact(const std::string &asText, T *apX, size_t alNum) {
  std::vector<T> vX;
  if (!Split(asText, vX) || vX.size() != alNum) return false;
  for (size_t i = 0; i < alNum; ++i) apX[i] = vX[i];
  return true;
}

} // namespace

cLuxStateArchive::cLuxStateArchive(const std::string &asText) : mbLoading(true) {
  const char *p = asText.data(), *pEnd = p + asText.size();
  while (p < pEnd) {
    const char *pStop = p, *pEqual = nullptr;
    for (; pStop < pEnd && *pStop != ';'; ++pStop)
      if (*pStop == '=' && !pEqual) pEqual = pStop;
    if (pEqual) m_mapValues[Unescape(p, pEqual)] = Unescape(pEqual + 1, pStop);
    p = pStop + 1;
  }
}

std::string cLuxStateArchive::ToString() const {
  std::string sOut;
  for (const auto &it : m_mapValues) {
    Escape(sOut, it.first);
    sOut += '=';
    Escape(sOut, it.second);
    sOut += ';';
  }
  return sOut;
}

const std::string *cLuxStateArchive::Get(const std::string &asName) {
  auto it = m_mapValues.find(msScope + asName);
  if (it == m_mapValues.end()) return nullptr;
  m_setUsed.insert(it->first);
  return &it->second;
}

std::set<std::string> cLuxStateArchive::GetUnusedNames() const {
  std::set<std::string> setOut;
  if (mbLoading)
    for (const auto &it : m_mapValues)
      if (!m_setUsed.count(it.first)) setOut.insert(it.first.substr(0, it.first.find('.')));
  return setOut;
}

bool cLuxStateArchive::BeginContainer(int &alNum) {
  if (!mbLoading) {
    Var("num", alNum);
    return true;
  }
  alNum = -1;
  Var("num", alNum);
  // No container can have more items than the save has values.
  return alNum >= 0 && static_cast<size_t>(alNum) <= m_mapValues.size();
}

std::string cLuxStateArchive::FromFloats(const float *apX, size_t alNum) { return Join(apX, alNum); }
std::string cLuxStateArchive::FromInts(const int64_t *apX, size_t alNum) { return Join(apX, alNum); }
bool cLuxStateArchive::ToFloats(const std::string &asText, float *apX, size_t alNum) { return SplitExact(asText, apX, alNum); }
bool cLuxStateArchive::ToInts(const std::string &asText, int64_t *apX, size_t alNum) { return SplitExact(asText, apX, alNum); }

// Character codes: a tWString can hold text no 8 bit encoding here round-trips.
std::string cLuxStateArchive::FromWide(const std::wstring &asX) {
  std::vector<int64_t> vCodes(asX.begin(), asX.end());
  return Join(vCodes.data(), vCodes.size());
}
std::wstring cLuxStateArchive::ToWide(const std::string &asX) {
  std::vector<int64_t> vCodes;
  Split(asX, vCodes);
  return std::wstring(vCodes.begin(), vCodes.end());
}
