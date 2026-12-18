Closest-query callback delivery

Entity GetClosestBody and GetClosestCharCollider now copy ray results into a per-map queue. cLuxMap::Update drains the queue after entity/map update callbacks. Callbacks never execute inline in the query binding. A drain takes a FIFO snapshot: requests made by a callback wait until the next map update, and nested drains do nothing.

Map destruction and DestroyAllEntities cancel pending requests, including the unprocessed portion of an active drain. Entity/script lifetime tokens invalidate results on destruction or script reload. Body lifetime tokens plus live-world identity checks prevent returning freed or recycled body addresses; an invalidated hit is delivered as a miss (false, zero distance/normal, null body).

Retail grounding: Soma.bin.x86_64 iLuxEntity::GetClosestBody at 0xb3a110 creates a map delayed callback; cLuxMap_DelayedScriptCallback::OnClosestBodyResult at 0xaf2740 prepares and executes the four-argument callback, using Begin at 0xaf2020 to resolve the target entity. The compatibility implementation retains synchronous native ray evaluation and defers script delivery to the map update boundary.

Regression commands:

    c++ -std=c++20 -Wall -Wextra -fsanitize=address,undefined -I soma/src/game tests/physics/gameplay_query_queue_test.cpp -o /tmp/gameplay_query_queue_test
    ASAN_OPTIONS=detect_leaks=0 /tmp/gameplay_query_queue_test
    python3 tests/physics/gameplay_queries_test.py

The queue regression covers non-inline delivery, FIFO ordering, nested drains, requests queued during delivery, independent maps, cancellation before delivery and within delivery, reuse of a map address, and expired entity/body lifetime tokens. Leak detection is disabled because LeakSanitizer cannot run under this environment's tracing setup.
