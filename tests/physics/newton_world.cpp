#include <atomic>
#include "Newton.h"
#include "utest.h"

namespace {
NewtonBody *Box(NewtonWorld *world, float x) {
    float matrix[] = {1,0,0,0, 0,1,0,0, 0,0,1,0, x,4,4,1};
    auto *shape = NewtonCreateBox(world, 1, 1, 1, 0, nullptr);
    auto *body = NewtonCreateBody(world, shape, matrix);
    NewtonReleaseCollision(world, shape);
    return body;
}

int leftWorld;
void RecordExit(const NewtonBody *, int) { ++leftWorld; }

float Hit(const NewtonBody *, const float *, int, void *context, float fraction) {
    *static_cast<bool *>(context) = true;
    return fraction;
}
}

UTEST(NewtonWorld, FloorRayHitsAcrossSharedTriangleEdge) {
    const float a[] = {6.75f,0,-2.25f, 0,0,-2.25f, 0,0,6.75f};
    const float b[] = {0,0,6.75f, 6.75f,0,6.75f, 6.75f,0,-2.25f};
    const float identity[] = {1,0,0,0, 0,1,0,0, 0,0,1,0, 0,0,0,1};
    for (int arch = 0; arch <= 1; ++arch) {
        auto *world = NewtonCreate();
        NewtonSetPlatformArchitecture(world, arch);
        auto *tree = NewtonCreateTreeCollision(world, 0);
        NewtonTreeCollisionBeginBuild(tree);
        NewtonTreeCollisionAddFace(tree, 3, a, 3 * sizeof(float), 1);
        NewtonTreeCollisionAddFace(tree, 3, b, 3 * sizeof(float), 1);
        NewtonTreeCollisionEndBuild(tree, 0);
        NewtonCreateBody(world, tree, identity);
        NewtonReleaseCollision(world, tree);
        NewtonUpdate(world, 1.0f / 60);
        auto hits = [&](float x, float z) {
            const float start[] = {x,1.94134f,z}, end[] = {x,1.94134f - 100,z};
            bool hit = false;
            NewtonWorldRayCast(world, start, end, Hit, &hit, nullptr);
            return hit;
        };
        EXPECT_TRUE(hits(1.3023f, 5.01319f));
        EXPECT_TRUE(hits(1.3023f, 5.0136f));
        EXPECT_TRUE(hits(1.3023f, 5.014f));
        EXPECT_FALSE(hits(-0.05f, 5.01319f));
        NewtonDestroy(world);
    }
}

// SOMA sizes the world after loading, from the bounds of everything in the map.
UTEST(NewtonWorld, FloorSurvivesWorldResize) {
    const float a[] = {6.75f,0,-2.25f, 0,0,-2.25f, 0,0,6.75f};
    const float b[] = {0,0,6.75f, 6.75f,0,6.75f, 6.75f,0,-2.25f};
    const float identity[] = {1,0,0,0, 0,1,0,0, 0,0,1,0, 0,0,0,1};
    const float domains[][2][3] = {
        {{-300,-300,-300}, {300,300,300}},
        {{-60,-40,-50}, {90,30,120}},
        // 01_01_upsilon_awake with its two 2000 m directional lights.
        {{-2000.5f,-2001,-1963.5f}, {2019.5f,2020.5f,2056.5f}},
    };
    for (int arch = 0; arch <= 1; ++arch) {
        for (const auto &domain : domains) {
            auto *world = NewtonCreate();
            NewtonSetPlatformArchitecture(world, arch);
            const float loadMin[] = {-300,-300,-300}, loadMax[] = {300,300,300};
            NewtonSetWorldSize(world, loadMin, loadMax);
            auto *tree = NewtonCreateTreeCollision(world, 0);
            NewtonTreeCollisionBeginBuild(tree);
            NewtonTreeCollisionAddFace(tree, 3, a, 3 * sizeof(float), 1);
            NewtonTreeCollisionAddFace(tree, 3, b, 3 * sizeof(float), 1);
            NewtonTreeCollisionEndBuild(tree, 0);
            NewtonCreateBody(world, tree, identity);
            NewtonReleaseCollision(world, tree);
            NewtonSetWorldSize(world, domain[0], domain[1]);
            auto hits = [&](float x, float z) {
                const float start[] = {x,1.94134f,z}, end[] = {x,1.94134f - 100,z};
                bool hit = false;
                NewtonWorldRayCast(world, start, end, Hit, &hit, nullptr);
                return hit;
            };
            for (int step = 0; step < 3; ++step) {
                EXPECT_TRUE(hits(1.3023f, 5.01319f));
                EXPECT_TRUE(hits(3, 0));
                NewtonUpdate(world, 1.0f / 60);
            }
            NewtonDestroy(world);
        }
    }
}

UTEST(NewtonWorld, ResizeReindexesUnchangedStaticBounds) {
    auto *world = NewtonCreate();
    Box(world, 20);
    NewtonUpdate(world, 1.0f / 60);
    leftWorld = 0;
    NewtonSetBodyLeaveWorldEvent(world, RecordExit);
    const float small[] = {10,10,10}, large[] = {40,40,40}, min[] = {-40,-40,-40};
    NewtonSetWorldSize(world, min, small);
    EXPECT_EQ(1, leftWorld);
    NewtonSetWorldSize(world, min, large);
    NewtonUpdate(world, 1.0f / 60);
    bool hit = false;
    const float start[] = {18,4,4}, end[] = {22,4,4};
    NewtonWorldRayCast(world, start, end, Hit, &hit, nullptr);
    EXPECT_TRUE(hit);
    NewtonDestroy(world);
}

UTEST(NewtonWorld, ContactsSurviveWorkerRestartAndResize) {
    auto *world = NewtonCreate();
    NewtonSetPlatformArchitecture(world, 1);
    Box(world, 4);
    auto *body = Box(world, 4.9f);
    NewtonBodySetMassMatrix(body, 1, 1, 1, 1);
    const float min[] = {-64,-64,-64}, max[] = {64,64,64};
    for (int i = 0; i < 12; ++i) {
        NewtonSetThreadsCount(world, i % 2 ? 1 : NewtonGetMaxThreadsCount(world));
        float matrix[] = {1,0,0,0, 0,1,0,0, 0,0,1,0, 4.9f,4,4,1};
        NewtonBodySetMatrix(body, matrix);
        NewtonSetWorldSize(world, min, max);
        NewtonUpdate(world, 1.0f / 60);
        EXPECT_TRUE(NewtonBodyGetFirstContactJoint(body) != nullptr);
    }
    NewtonDestroy(world);
}

namespace {
std::atomic<int> forceCalls;
std::atomic<bool> invalidIndex;
int threadCount;
void RecordForce(const NewtonBody *, float, int index) {
    if (index < 0 || index >= threadCount) invalidIndex = true;
    ++forceCalls;
}
}

UTEST(NewtonWorld, WorkersFinishEachBatchBeforeReturning) {
    auto *world = NewtonCreate();
    constexpr int count = 128;
    for (int i = 0; i < count; ++i) {
        auto *body = Box(world, 2.0f * i);
        NewtonBodySetMassMatrix(body, 1, 1, 1, 1);
        NewtonBodySetAutoSleep(body, 0);
        NewtonBodySetForceAndTorqueCallback(body, RecordForce);
    }
    invalidIndex = false;
    for (int batch = 0; batch < 4; ++batch) {
        NewtonSetThreadsCount(world, batch % 2 ? NewtonGetMaxThreadsCount(world) : 1);
        threadCount = NewtonGetThreadsCount(world);
        for (int i = 0; i < 60; ++i) {
            forceCalls = 0;
            NewtonUpdate(world, 1.0f / 60);
            EXPECT_EQ(count, forceCalls.load());
        }
    }
    EXPECT_FALSE(invalidIndex.load());
    NewtonDestroy(world);
}

UTEST_MAIN();
