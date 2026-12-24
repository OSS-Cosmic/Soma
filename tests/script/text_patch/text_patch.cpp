// Runtime .hps_patch application. The patches here are laid out exactly as
// scripts/mapdelta.py writes them.
//
// TextPatchTests --file <script> <patch> prints the result code and the SHA-256
// of the outcome, to check a real patch against a local game install.
#include "resources/TextPatch.h"
#include "utest.h"

#include <cstdio>
#include <fstream>
#include <iterator>

using namespace hpl;

UTEST_STATE();

namespace {
tString Script(const char *eol, int count = 12) {
  tString text;
  for (int i = 1; i <= count; ++i)
    text += "line " + std::to_string(i) + eol;
  return text;
}

tString Patch(const tString &base, const tString &result, const char *eol, const tString &hunks) {
  return "# mapdelta-text-patch 1\n# target script/a.hps\n# eol " + tString(eol) +
         "\n# base-sha256 " + GetSha256Hex(base) + "\n# result-sha256 " + GetSha256Hex(result) +
         "\n--- a/script/a.hps\n+++ b/script/a.hps\n" + hunks;
}

void Replace(tString &text, const tString &from, const tString &to) {
  text.replace(text.find(from), from.size(), to);
}

const char *const kHunks = "@@ -1,3 +1,3 @@\n line 1\n-line 2\n+line two\n line 3\n"
                           "@@ -9,2 +9,3 @@\n line 9\n+line 9b\n line 10\n";

tString Edited(const char *eol) {
  tString text = Script(eol);
  Replace(text, "line 2", "line two");
  Replace(text, tString("line 9") + eol, tString("line 9") + eol + "line 9b" + eol);
  return text;
}
} // namespace

UTEST(TextPatch, Sha256KnownAnswers) {
  ASSERT_TRUE(GetSha256Hex("") == "e3b0c44298fc1c149afbf4c8996fb92427ae41e4649b934ca495991b7852b855");
  ASSERT_TRUE(GetSha256Hex("abc") == "ba7816bf8f01cfea414140de5dae2223b00361a396177a9cb410ff61f20015ad");
  ASSERT_TRUE(GetSha256Hex("abcdbcdecdefdefgefghfghighijhijkijkljklmklmnlmnomnopnopq") == "248d6a61d20638b8e5c026930c3e6039a33ce45964ff2167f6ecedd419db06c1");
}

UTEST(TextPatch, AppliesToItsBaseAndOnlyOnce) {
  const char *eols[][2] = {{"\r\n", "crlf"}, {"\n", "raw"}};
  for (auto &eol : eols) {
    tString text = Script(eol[0]), error;
    const tString result = Edited(eol[0]);
    const tString patch = Patch(text, result, eol[1], kHunks);
    ASSERT_EQ((int)eTextPatchResult_Applied, (int)ApplyTextPatch(patch, text, error));
    ASSERT_TRUE(text == result);
    ASSERT_EQ((int)eTextPatchResult_AlreadyApplied, (int)ApplyTextPatch(patch, text, error));
    ASSERT_TRUE(text == result);
  }
}

UTEST(TextPatch, EditedScriptIsLeftAlone) {
  const tString base = Script("\r\n"), patch = Patch(base, Edited("\r\n"), "crlf", kHunks);
  // Every hunk would still fit: only the checksum tells it is not the base.
  tString text = base + "my edit\r\n", error;
  const tString before = text;
  ASSERT_EQ((int)eTextPatchResult_OtherBase, (int)ApplyTextPatch(patch, text, error));
  ASSERT_TRUE(text == before);
}

UTEST(TextPatch, MissingFinalNewline) {
  tString text = Script("\r\n", 2) + "tail", error;
  const tString result = Script("\r\n", 2) + "tail2\r\n";
  const tString patch = Patch(text, result, "crlf",
      "@@ -2,2 +2,2 @@\n line 2\n-tail\n\\ No newline at end of file\n+tail2\n");
  ASSERT_EQ((int)eTextPatchResult_Applied, (int)ApplyTextPatch(patch, text, error));
  ASSERT_TRUE(text == result);
}

UTEST(TextPatch, BadPatchesChangeNothing) {
  const tString base = Script("\n"), result = Edited("\n");
  const tString good = Patch(base, result, "raw", kHunks);
  tString version = good;
  Replace(version, "patch 1", "patch 2");
  const tString bad[] = {
      "", "hello\n", version, "# mapdelta-text-patch 1\n",
      Patch(base, result, "raw", "@@ nonsense @@\n"),
      Patch(base, result, "raw", "@@ -1,1 +1,1 @@\n\\ No newline at end of file\n"),
      Patch(base, result, "raw", "@@ -1,1 +1,1 @@\n?line 1\n"),
      Patch(base, result, "raw", "@@ -1,1 +1,1 @@\n-line 7\n+x\n"),
      Patch(base, result, "raw", "@@ -99,1 +99,1 @@\n-line 1\n+x\n"),
      Patch(base, result, "raw", "@@ -1,1 +1,1 @@\n-line 1\n+wrong result\n"),
      good.substr(0, good.size() - 18), // truncated: the last added line is gone
  };
  for (const tString &patch : bad) {
    tString text = base, error;
    ASSERT_EQ((int)eTextPatchResult_Error, (int)ApplyTextPatch(patch, text, error));
    ASSERT_TRUE(text == base);
    ASSERT_FALSE(error.empty());
  }
}

int main(int argc, const char *const argv[]) {
  if (argc == 4 && tString(argv[1]) == "--file") {
    auto read = [](const char *path) {
      std::ifstream file(path, std::ios::binary);
      return tString(std::istreambuf_iterator<char>(file), std::istreambuf_iterator<char>());
    };
    tString text = read(argv[2]), error;
    const int result = (int)ApplyTextPatch(read(argv[3]), text, error);
    printf("%d %s %s\n", result, GetSha256Hex(text).c_str(), error.c_str());
    return 0;
  }
  return utest_main(argc, argv);
}
