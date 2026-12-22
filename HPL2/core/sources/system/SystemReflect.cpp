#include "impl/Reflection.h"
#include "impl/ScriptMathTypes.h"
#include "system/String.h"

namespace hpl {

void cString::Reflect(IReflection& context) {
  context.Function<&cString::To16Char>("tWString cString_To16Char(const tString &in asString)");
  context.Function<&cString::To8Char>("tString cString_To8Char(const tWString &in awsString)");
  context.Function<&cString::S16BitToUTF8>("tString cString_S16BitToUTF8(const tWString&in awsString)");
  context.Function<&cString::Get16BitFromArray>("tWString cString_Get16BitFromArray(const tString &in asArray)");
  context.Function<[](float a0, int a1, bool a2) -> std::string { return cString::ToString(a0, a1, a2); }>("tString cString_ToString(float afX, int alNumOfDecimals=-1, bool abRemoveZeros=false)");
  context.Function<[](int a0, int a1) -> std::string { return cString::ToString(a0, a1); }>("tString cString_ToString(int alX, int alPaddingZeros)");
  context.Function<[](float a0, int a1, bool a2) -> std::wstring { return cString::ToStringW(a0, a1, a2); }>("tWString cString_ToStringW(float afX, int alNumOfDecimals=-1, bool abRemoveZeros=false)");
  context.Function<[](int a0, int a1) -> std::wstring { return cString::ToStringW(a0, a1); }>("tWString cString_ToStringW(int alX, int alPaddingZeros)");
  // Parse family. Retail scripts depend on these (e.g. 03_03 seats read their
  // number with cString_ToInt(cString_GetLastChar(name), -1)).
  context.Function<[](const std::string& s, float d) -> float { return cString::ToFloat(s.c_str(), d); }>("float cString_ToFloat(const tString&in asStr, float afDefault)");
  context.Function<[](const std::string& s, int d) -> int { return cString::ToInt(s.c_str(), d); }>("int cString_ToInt(const tString&in asStr, int alDefault)");
  context.Function<[](const std::string& s, bool d) -> bool { return cString::ToBool(s.c_str(), d); }>("bool cString_ToBool(const tString&in asStr, bool abDefault)");
  context.Function<[](const std::string& s, const cVector2l& d) -> cVector2l { return cString::ToVector2l(s.c_str(), d); }>("cVector2l cString_ToVector2l(const tString&in asStr, const cVector2l&in avDefault)");
  context.Function<[](const std::string& s, const cVector2f& d) -> cVector2f { return cString::ToVector2f(s.c_str(), d); }>("cVector2f cString_ToVector2f(const tString&in asStr, const cVector2f&in avDefault)");
  context.Function<[](const std::string& s, const cVector3l& d) -> cVector3l { return cString::ToVector3l(s.c_str(), d); }>("cVector3l cString_ToVector3l(const tString&in asStr, const cVector3l&in avDefault)");
  context.Function<[](const std::string& s, const cVector3f& d) -> cVector3f { return cString::ToVector3f(s.c_str(), d); }>("cVector3f cString_ToVector3f(const tString&in asStr, const cVector3f&in avDefault)");
  context.Function<[](const std::string& s, const script::cVector4f& d) -> script::cVector4f {
    tFloatVec v;
    cString::GetFloatVec(s, v);
    if (v.size() < 4) return d;
    return script::cVector4f{v[0], v[1], v[2], v[3]};
  }>("cVector4f cString_ToVector4f(const tString&in asStr, const cVector4f&in avDefault)");
  context.Function<[](const std::string& s, const cColor& d) -> cColor { return cString::ToColor(s.c_str(), d); }>("cColor cString_ToColor(const tString&in asStr, const cColor&in aDefault)");
  context.Function<[](const std::string& s, const script::ScriptMatrix& d) -> script::ScriptMatrix {
    return script::ScriptMatrix(cString::ToMatrixf(s.c_str(), d));
  }>("cMatrixf cString_ToMatrixf(const tString&in asStr, const cMatrixf&in a_mtxDefault)");
  context.Function<&cString::Sub>("tString cString_Sub(const tString&in asString, int alStart, int alCount=-1)");
  context.Function<&cString::SubW>("tWString cString_SubW(const tWString&in asString, int alStart, int alCount=-1)");
  context.Function<&cString::ToLowerCase>("tString cString_ToLowerCase(const tString&in aString)");
  context.Function<&cString::ToLowerCaseW>("tWString cString_ToLowerCaseW(const tWString&in aString)");
  context.Function<&cString::ToUpperCase>("tString cString_ToUpperCase(const tString&in aString)");
  context.Function<&cString::ToUpperCaseW>("tWString cString_ToUpperCaseW(const tWString&in aString)");
  context.Function<&cString::ReplaceCharTo>("tString cString_ReplaceCharTo(const tString&in aString, const tString&in asOldChar, const tString&in asNewChar)");
  context.Function<&cString::ReplaceCharToW>("tWString cString_ReplaceCharToW(const tWString&in aString, const tWString&in asOldChar, const tWString&in asNewChar)");
  context.Function<&cString::ReplaceStringTo>("tString cString_ReplaceStringTo(const tString&in aString, const tString&in asOldString, const tString&in asNewString)");
  context.Function<&cString::ReplaceStringToW>("tWString cString_ReplaceStringToW(const tWString&in aString, const tWString&in asOldString, const tWString&in asNewString)");
  // Position of a single character, -1 when the string does not have it.
  context.Function<[](const std::string& s, int8_t c) -> int {
    const size_t pos = s.find(static_cast<char>(c));
    return pos == std::string::npos ? -1 : static_cast<int>(pos);
  }>("int cString_GetFirstCharPos(const tString&in aString, int8 alChar)");
  context.Function<[](const std::string& s, int8_t c) -> int {
    const size_t pos = s.rfind(static_cast<char>(c));
    return pos == std::string::npos ? -1 : static_cast<int>(pos);
  }>("int cString_GetLastCharPos(const tString&in aString, int8 alChar)");
  context.Function<&cString::GetLastChar>("tString cString_GetLastChar(const tString&in aString)");
  context.Function<&cString::GetLastCharW>("tWString cString_GetLastCharW(const tWString&in aString)");
  context.Function<&cString::GetFirstStringPos>("int cString_GetFirstStringPos(const tString&in aString, const tString&in aChar)");
  context.Function<&cString::GetFirstStringPosW>("int cString_GetFirstStringPosW(const tWString&in aString, const tWString&in aChar)");
  context.Function<&cString::GetLastStringPos>("int cString_GetLastStringPos(const tString&in aString, const tString&in aChar)");
  context.Function<&cString::GetLastStringPosW>("int cString_GetLastStringPosW(const tWString&in aString, const tWString&in aChar)");
  context.Function<&cString::CountCharsInString>("int cString_CountCharsInString(const tString&in aString, const tString&in aChar)");
  context.Function<&cString::CountCharsInStringW>("int cString_CountCharsInStringW(const tWString&in aString, const tWString&in aChar)");
  context.Function<&cString::GetHash>("uint cString_GetHash(const tString&in asStr)");
  context.Function<&cString::GetHashW>("uint cString_GetHashW(const tWString&in asStr)");
  context.Function<&cString::GetFileExt>("tString cString_GetFileExt(const tString&in aString)");
  context.Function<&cString::GetFileExtW>("tWString cString_GetFileExtW(const tWString&in aString)");
  context.Function<&cString::SetFileExt>("tString cString_SetFileExt(const tString&in aString, const tString&in aExt)");
  context.Function<&cString::SetFileExtW>("tWString cString_SetFileExtW(const tWString&in aString, const tWString&in aExt)");
  context.Function<&cString::GetFileName>("tString cString_GetFileName(const tString&in aString)");
  context.Function<&cString::GetFileNameW>("tWString cString_GetFileNameW(const tWString&in aString)");
  context.Function<&cString::GetFilePath>("tString cString_GetFilePath(const tString&in aString)");
  context.Function<&cString::GetFilePathW>("tWString cString_GetFilePathW(const tWString&in aString)");
  context.Function<&cString::SetFilePath>("tString cString_SetFilePath(const tString&in aString, const tString&in aPath)");
  context.Function<&cString::SetFilePathW>("tWString cString_SetFilePathW(const tWString&in aString, const tWString&in aPath)");
  context.Function<[](const std::string& a0) -> std::string { return cString::AddSlashAtEnd(a0); }>("tString cString_AddSlashAtEnd(const tString&in asPath)");
  context.Function<[](const std::wstring& a0) -> std::wstring { return cString::AddSlashAtEndW(a0); }>("tWString cString_AddSlashAtEndW(const tWString&in asPath)");
  context.Function<&cString::RemoveSlashAtEnd>("tString cString_RemoveSlashAtEnd(const tString&in asPath)");
  context.Function<&cString::RemoveSlashAtEndW>("tWString cString_RemoveSlashAtEndW(const tWString&in asPath)");
}

void ReflectSystem(IReflection& context) {
  cString::Reflect(context);
}

} // namespace hpl
