// cMatrixf conventions the renderer depends on: row-major storage, column
// vectors, and transposing once on the way to column-major GPU buffers.
#include "math/Math.h"
#include "utest.h"

#include <cmath>

using namespace hpl;

namespace {
cMatrixf TestTransform() {
  cMatrixf transform = cMath::MatrixMul(
      cMath::MatrixRotate(cVector3f(0.4f, -1.1f, 0.7f), eEulerRotationOrder_XYZ),
      cMath::MatrixScale(cVector3f(2.0f, 0.5f, 1.5f)));
  transform.SetTranslation(cVector3f(3.0f, -4.0f, 5.0f));
  return transform;
}
} // namespace

UTEST(Matrix, FlatTypeSizes) {
  ASSERT_EQ(sizeof(cVector2f), (size_t)8);
  ASSERT_EQ(sizeof(cVector2l), (size_t)8);
  ASSERT_EQ(sizeof(cVector3f), (size_t)12);
  ASSERT_EQ(sizeof(cVector3l), (size_t)12);
  ASSERT_EQ(sizeof(cMatrixf), (size_t)64);
  ASSERT_EQ(alignof(cMatrixf), (size_t)16);
}

UTEST(Matrix, IntVectorsPrintAsIntegers) {
  // ASSERT_STREQ keeps only the pointers, so the strings need names.
  const tString two = cVector2l(1, -2).ToFileString();
  const tString three = cVector3l(1, -2, 3).ToFileString();
  ASSERT_STREQ(two.c_str(), "1 -2");
  ASSERT_STREQ(three.c_str(), "1 -2 3");
}

UTEST(Matrix, TransposeGivesColumnMajorUpload) {
  const cMatrixf transform = TestTransform();
  const cMatrixf upload = transform.GetTranspose();
  // Column-major: translation occupies elements 12..14.
  ASSERT_EQ(upload.v[12], 3.0f);
  ASSERT_EQ(upload.v[13], -4.0f);
  ASSERT_EQ(upload.v[14], 5.0f);
  cMatrixf back;
  back.FromTranspose(upload.v);
  ASSERT_TRUE(back == transform);
}

UTEST(Matrix, ProductAppliesRightOperandFirst) {
  const cMatrixf move = cMath::MatrixTranslate(cVector3f(1, 0, 0));
  const cMatrixf scale = cMath::MatrixScale(cVector3f(2, 2, 2));
  ASSERT_NEAR(cMath::MatrixMul(move * scale, cVector3f(1, 1, 1)).x, 3.0f, 1e-6f);
  ASSERT_NEAR(cMath::MatrixMul(scale * move, cVector3f(1, 1, 1)).x, 4.0f, 1e-6f);
}

UTEST(Matrix, InverseUndoesTransform) {
  const cMatrixf transform = TestTransform();
  const cMatrixf product = transform * cMath::MatrixInverse(transform);
  for (int i = 0; i < 16; ++i)
    ASSERT_NEAR(product.v[i], cMatrixf::Identity.v[i], 1e-5f);
}

UTEST(Matrix, OrthoScreenMapsCorners) {
  const cMatrixf ortho =
      cMath::MatrixOrthoScreen(0, 800, 0, 600, -1000, 1000);
  const cVector3f first = cMath::MatrixMul(ortho, cVector3f(0, 0, 1000));
  const cVector3f last = cMath::MatrixMul(ortho, cVector3f(800, 600, -1000));
  ASSERT_NEAR(first.x, -1.0f, 1e-6f);
  ASSERT_NEAR(first.y, 1.0f, 1e-6f);
  ASSERT_NEAR(first.z, 0.5f, 1e-6f);
  ASSERT_NEAR(last.x, 1.0f, 1e-6f);
  ASSERT_NEAR(last.y, -1.0f, 1e-6f);
  ASSERT_NEAR(last.z, 1.0f, 1e-6f);
}
