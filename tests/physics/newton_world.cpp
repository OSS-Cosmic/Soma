#include <atomic>
#include <chrono>
#include <cmath>
#include "Newton.h"
#include "../../HPL2/core/include/impl/SpeedLimit.h"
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

// A ray that starts on a broadphase cell edge and drifts off it by one float
// step used to walk about 400,000 empty cells (SOMA's interaction ray).
UTEST(NewtonWorld, RayAlongCellEdgeStopsAtItsEnd) {
    auto *world = NewtonCreate();
    const float min[] = {-64,-64,-64}, max[] = {64,64,64};
    NewtonSetWorldSize(world, min, max);
    Box(world, 4);
    NewtonUpdate(world, 1.0f / 60);
    const float drift = 7.62939453125e-6f;
    const auto begin = std::chrono::steady_clock::now();
    for (int i = 0; i < 1000; ++i) {
        for (float side : {-drift, drift}) {
            const float alongX[] = {1,4,0}, alongXEnd[] = {4,4,side};
            const float alongZ[] = {0,4,1}, alongZEnd[] = {side,4,4};
            bool hit = false;
            NewtonWorldRayCast(world, alongX, alongXEnd, Hit, &hit, nullptr);
            NewtonWorldRayCast(world, alongZ, alongZEnd, Hit, &hit, nullptr);
            EXPECT_FALSE(hit);
        }
    }
    const std::chrono::duration<double> elapsed = std::chrono::steady_clock::now() - begin;
    EXPECT_LT(elapsed.count(), 0.5);
    NewtonDestroy(world);
}

// Every body a ray crosses is found, whichever cells and layers hold them.
UTEST(NewtonWorld, RaysFindEveryBodyOnTheirPath) {
    auto *world = NewtonCreate();
    const float min[] = {-64,-64,-64}, max[] = {64,64,64};
    NewtonSetWorldSize(world, min, max);
    for (int x = -10; x <= 10; ++x)
        for (int z = -10; z <= 10; ++z) {
            float matrix[] = {1,0,0,0, 0,1,0,0, 0,0,1,0, x * 5.3f,4,z * 5.3f,1};
            auto *shape = NewtonCreateBox(world, 1, 1, 1, 0, nullptr);
            NewtonCreateBody(world, shape, matrix);
            NewtonReleaseCollision(world, shape);
        }
    NewtonUpdate(world, 1.0f / 60);
    for (int from = 0; from < 441; from += 7)
        for (int to = 0; to < 441; to += 5) {
            if (from == to) continue;
            // From the centre of one box to just inside another.
            const float start[] = {(from % 21 - 10) * 5.3f, 4, (from / 21 - 10) * 5.3f};
            const float end[] = {(to % 21 - 10) * 5.3f, 4, (to / 21 - 10) * 5.3f};
            const float dx = end[0] - start[0], dz = end[2] - start[2];
            const float t = 1 - 0.4f / std::sqrt(dx * dx + dz * dz);
            const float stop[] = {start[0] + dx * t, 4, start[2] + dz * t};
            struct Found { float x, z; bool hit; } found = {end[0], end[2], false};
            NewtonWorldRayCast(world, start, stop,
                [](const NewtonBody *body, const float *, int, void *context, float) {
                    auto *f = static_cast<Found *>(context);
                    float m[16];
                    NewtonBodyGetMatrix(body, m);
                    if (std::fabs(m[12] - f->x) < 0.01f && std::fabs(m[14] - f->z) < 0.01f) f->hit = true;
                    return 1.0f;
                }, &found, nullptr);
            EXPECT_TRUE(found.hit);
        }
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



// The gristle of Omicron's diving suit: PadTinyLooseBox (EntityLoader_Object.cpp) makes such
// boxes at least 4 cm in each direction, as thinner ones sink through mesh floors.
UTEST(NewtonWorld, PaddedTinyBoxesStayOnMeshFloor) {
    const float identity[] = {1,0,0,0, 0,1,0,0, 0,0,1,0, 0,0,0,1};
    const float sizes[][3] = {{.0409f,.04f,.04f}, {.0458f,.04f,.0413f}, {.04f,.04f,.04f}};
    for (const auto &size : sizes) {
        auto *world = NewtonCreate();
        NewtonSetPlatformArchitecture(world, 1);
        const float domainMin[] = {-300,-300,-300}, domainMax[] = {300,300,300};
        NewtonSetWorldSize(world, domainMin, domainMax);
        const int material = NewtonMaterialGetDefaultGroupID(world);
        NewtonMaterialSetContinuousCollisionMode(world, material, material, 1);
        auto *tree = NewtonCreateTreeCollision(world, 0);
        NewtonTreeCollisionBeginBuild(tree);
        for (float x = -20; x < 20; x += 2) {
            const float a[] = {x,0,-20, x,0,20, x+2,0,20}, b[] = {x,0,-20, x+2,0,20, x+2,0,-20};
            NewtonTreeCollisionAddFace(tree, 3, a, 3 * sizeof(float), 1);
            NewtonTreeCollisionAddFace(tree, 3, b, 3 * sizeof(float), 1);
        }
        NewtonTreeCollisionEndBuild(tree, 0);
        NewtonCreateBody(world, tree, identity);
        NewtonReleaseCollision(world, tree);

        NewtonBody *boxes[100];
        for (int i = 0; i < 100; ++i) {
            const float p = i * 1.7f, q = i * 2.3f;
            const float matrix[] = {
                std::cos(p),std::sin(p),0,0,
                -std::sin(p)*std::cos(q),std::cos(p)*std::cos(q),std::sin(q),0,
                std::sin(p)*std::sin(q),-std::cos(p)*std::sin(q),std::cos(q),0,
                (i % 10)*1.73f - 8,1.6f + (i % 7)*.05f,(i / 10)*1.71f - 8,1};
            auto *shape = NewtonCreateBox(world, size[0], size[1], size[2], 0, nullptr);
            boxes[i] = NewtonCreateBody(world, shape, matrix);
            float inertia[3], centre[3];
            NewtonConvexCollisionCalculateInertialMatrix(shape, inertia, centre);
            NewtonBodySetMassMatrix(boxes[i], .25f, inertia[0]*.25f, inertia[1]*.25f, inertia[2]*.25f);
            NewtonReleaseCollision(world, shape);
            NewtonBodySetContinuousCollisionMode(boxes[i], 1);
            NewtonBodySetForceAndTorqueCallback(boxes[i], [](const NewtonBody *body, float, int) {
                const float gravity[] = {0, -9.8f * .25f, 0};
                NewtonBodyAddForce(body, gravity);
            });
        }
        for (int i = 0; i < 600; ++i) NewtonUpdate(world, 1.0f / 60);
        int lost = 0;
        for (auto *box : boxes) {
            float matrix[16];
            NewtonBodyGetMatrix(box, matrix);
            if (matrix[13] < 0) ++lost;
        }
        EXPECT_EQ(lost, 0);
        NewtonDestroy(world);
    }
}

// The Curie escape pod door is capped at 0.5 rad/s. It was braked from 0.25 rad/s,
// closed at half speed, and the water floated it open before it could latch.
UTEST(SpeedLimit, OnlySlowsWhatIsOverTheLimit) {
    EXPECT_EQ(hpl::SpeedLimitScale(0, 0, 0.4f, 0.5f), 1.0f);
    EXPECT_EQ(hpl::SpeedLimitScale(0, 0, -0.5f, 0.5f), 1.0f);
    EXPECT_NEAR(hpl::SpeedLimitScale(0, 0, 2, 0.5f) * 2, 0.5f, 1e-6f);
    EXPECT_NEAR(hpl::SpeedLimitScale(18, 24, 0, 20) * 30, 20.0f, 1e-4f);
    EXPECT_EQ(hpl::SpeedLimitScale(100, 0, 0, 0), 1.0f);
}

UTEST_MAIN();
