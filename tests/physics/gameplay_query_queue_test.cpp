#include "LuxGameplayQueryQueue.h"
#include "system/Trace.h"
#include <cassert>
#include <vector>

int main() {
  cLuxGameplayQueryQueue<int,int> queue;
  int map=0,otherMap=1;
  std::vector<int> delivered;
  queue.Push(&map,1); queue.Push(&map,2); queue.Push(&otherMap,9);
  HPL_Assert(delivered.empty()); // Query submission never calls script inline.
  queue.Drain(&map,[&](int value) {
    delivered.push_back(value);
    if(value==1) {
      queue.Push(&map,3);
      queue.Drain(&map,[&](int){HPL_Assert(false);}); // No recursive delivery.
    }
  });
  HPL_Assert((delivered==std::vector<int>{1,2}));
  queue.Drain(&map,[&](int value){delivered.push_back(value);});
  HPL_Assert((delivered==std::vector<int>{1,2,3}));
  queue.Clear(&otherMap);
  queue.Drain(&otherMap,[&](int){HPL_Assert(false);});
  queue.Push(&map,4); queue.Push(&map,5);
  queue.Drain(&map,[&](int value) {
    HPL_Assert(value==4);
    queue.Push(&map,6);
    queue.Clear(&map); // Teardown cancels both active batch and new requests.
  });
  queue.Drain(&map,[&](int){HPL_Assert(false);});
  // Reusing a map address creates a fresh queue, without resurrecting results.
  queue.Push(&map,7);
  queue.Drain(&map,[&](int value){HPL_Assert(value==7);});
  queue.Clear(&map); queue.Clear(&map);
  struct Result { std::weak_ptr<int> owner,body; };
  cLuxGameplayQueryQueue<int,Result> lifetimes;
  auto entity=std::make_shared<int>(1), body=std::make_shared<int>(2);
  lifetimes.Push(&map,{entity,body});
  entity.reset();
  lifetimes.Drain(&map,[](const Result &r){HPL_Assert(r.owner.expired());});
  entity=std::make_shared<int>(3);
  lifetimes.Push(&map,{entity,body});
  body.reset();
  lifetimes.Drain(&map,[](const Result &r){HPL_Assert(!r.owner.expired() && r.body.expired());});
}
