#pragma once

#include "scene/Entity3D.h"

#include <iterator>

namespace hpl::script {

// cEntity3DIterator: AngelScript gets a cursor over a snapshot of the children,
// so reparenting during iteration cannot invalidate it when the parent's vector
// changes. Cursors come from a small ring; scripts use them immediately.
struct ScriptChildCursor {
  tEntity3DList children;
  size_t index = 0;
};

template <class T> ScriptChildCursor *GetChildIterator(T *apEntity) {
  static ScriptChildCursor ring[32];
  static size_t next = 0;
  auto &cursor = ring[next++ % std::size(ring)];
  cursor.children = apEntity->GetChildren();
  cursor.index = 0;
  return &cursor;
}

} // namespace hpl::script
