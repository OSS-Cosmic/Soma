// cMeshLoaderCollada::LoadAnimation must use the shipped .anm beside a
// .dae_anim even when the .dae_anim is newer, and must never overwrite it.
// Meshes always come from the shipped .msh; keyframes parsed from the
// .dae_anim source do not match that skeleton. run_test.py stages
// shipped.dae_anim (newer) + shipped.anm in the working directory.
#include "graphics/Animation.h"
#include "graphics/Mesh.h"
#include "graphics/AnimationTrack.h"
#include "impl/MeshLoaderCollada.h"
#include "impl/MeshLoaderMSH.h"
#include <cmath>
#include <cstdio>
#include <fstream>
#include <iterator>
#include <string>

using namespace hpl;

static int failures = 0;
#define CHECK(cond)                                                            \
  do {                                                                         \
    if (!(cond)) {                                                             \
      std::printf("FAIL %s:%d: %s\n", __FILE__, __LINE__, #cond);              \
      ++failures;                                                              \
    }                                                                          \
  } while (0)

static std::string slurp(const char *path) {
  std::ifstream f(path, std::ios::binary);
  return std::string(std::istreambuf_iterator<char>(f), {});
}

int main() {
  const std::string before = slurp("shipped.anm");
  CHECK(!before.empty());

  cMeshLoaderMSH msh;
  for (auto file : {L"plain.msh", L"bounds.msh"}) {
    cMesh *mesh = msh.LoadMesh(file, 0);
    CHECK(mesh && mesh->GetAnimationNum() == 2);
    if (mesh && mesh->GetAnimationNum() == 2) {
      CHECK(mesh->GetAnimation(0)->GetLength() == 1.25f);
      CHECK(mesh->GetAnimation(1)->GetLength() > 0);
      for (int i = 0; i < 2; ++i) {
        auto *clip = mesh->GetAnimation(i);
        CHECK(clip->GetTrackNum() == 1);
        if (clip->GetTrackNum() == 1) {
          CHECK(clip->GetTrack(0)->GetName() == "joint2");
          CHECK(clip->GetTrack(0)->GetKeyFrameNum() == 1);
        }
      }
    }
    delete mesh;
  }
  cMeshLoaderCollada collada(&msh, true);

  cAnimation *pRef = msh.LoadAnimation(L"shipped.anm");
  cAnimation *pAnim = collada.LoadAnimation(L"shipped.dae_anim");
  CHECK(pRef && pAnim);
  if (pRef && pAnim) {
    CHECK(pAnim->GetTrackNum() == pRef->GetTrackNum());
    CHECK(std::fabs(pAnim->GetLength() - pRef->GetLength()) < 1e-6f);
    for (int i = 0; i < pRef->GetTrackNum() && i < pAnim->GetTrackNum(); ++i) {
      cAnimationTrack *a = pAnim->GetTrack(i), *b = pRef->GetTrack(i);
      CHECK(a->GetName() == b->GetName());
      CHECK(a->GetKeyFrameNum() == b->GetKeyFrameNum());
    }
  }
  CHECK(slurp("shipped.anm") == before);

  std::printf(failures ? "anim cache: %d failure(s)\n" : "anim cache: ok\n", failures);
  return failures ? 1 : 0;
}
