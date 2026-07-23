// cpp_tests already defines main (see test_dyn_scc.cpp) — do NOT define it here.
#include "doctest.h"
#include "reachability/dynamic/dagger.hpp"

using namespace reachability::dynamic;

TEST_CASE("dagger: build then query a DAG") {
    Dagger d(2, 1);
    d.build({0,1,2,3}, {{0,1},{1,2},{0,3}});
    CHECK(d.reachable(0,2));   // 0->1->2
    CHECK(d.reachable(0,3));
    CHECK(d.reachable(1,2));
    CHECK_FALSE(d.reachable(2,0));
    CHECK_FALSE(d.reachable(3,1));
    CHECK(d.reachable(1,1));   // reflexive
}

TEST_CASE("dagger: build condenses a cycle") {
    Dagger d(2, 1);
    // 0->1->2->0 is one SCC; 2->3 leaves it.
    d.build({0,1,2,3}, {{0,1},{1,2},{2,0},{2,3}});
    CHECK(d.reachable(0,2));
    CHECK(d.reachable(2,0));   // same SCC
    CHECK(d.reachable(1,3));
    CHECK_FALSE(d.reachable(3,0));
}

TEST_CASE("dagger: pruned DFS overrides a genuine relaxed-label false positive") {
    // At k=1 there is only one post-order pass (pass 0, ascending-id children order --
    // dagger_labels only shuffles passes i>0), so this DAG's labels are deterministic
    // regardless of seed. On this exact shape the relaxed interval for rep 3 happens to
    // NEST rep 1's interval even though 3 cannot reach 1 (3's only successor is 2):
    //   0 -> 1, 1 -> 2, 0 -> 3, 3 -> 2, 1 -> 4
    // Confirmed by direct inspection (see task-4-report.md): label(1) = [b=0,e=3],
    // label(3) = [b=0,e=4] -- b(3)<=b(1) and e(1)<=e(3), so subsumes(3,1) is TRUE, a
    // false positive Property 1 permits (it is a NECESSARY, not sufficient, condition).
    // Only the pruned DFS -- which discovers 3's sole successor 2 does not itself
    // subsume 1, and so cuts that branch -- gets the right (false) answer.
    Dagger d(1, 1);
    d.build({0,1,2,3,4}, {{0,1},{1,2},{0,3},{3,2},{1,4}});

    REQUIRE(d.labels().subsumes(3, 1));   // the relaxed label alone wrongly says "maybe"
    CHECK_FALSE(d.reachable(3, 1));       // the real answer, which only the DFS gets right
}
