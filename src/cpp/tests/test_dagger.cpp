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

TEST_CASE("dagger: insert_edge grows reachability without a cycle") {
    Dagger d(2,1);
    d.build({0,1,2}, {{0,1}});
    CHECK_FALSE(d.reachable(0,2));
    d.insert_edge(1,2);
    CHECK(d.reachable(0,2));
    CHECK(d.reachable(1,2));
}

TEST_CASE("dagger: insert_edge that closes a cycle merges the SCC") {
    Dagger d(2,1);
    d.build({0,1,2}, {{0,1},{1,2}});
    CHECK_FALSE(d.reachable(2,0));
    d.insert_edge(2,0);         // closes 0->1->2->0
    CHECK(d.reachable(2,0));
    CHECK(d.reachable(0,2));
    CHECK(d.reachable(1,0));
    // The 0->1 and 1->2 DAG edges both redirect onto the merged center (0, tie-break
    // smallest id among three size-1 members) on BOTH ends -- they must be dropped as
    // now-internal, not left behind as a stray self-loop.
    CHECK(d.graph().dag_succ(0).count(0) == 0);
}

TEST_CASE("dagger: insert_edge with both endpoints already in the same SCC is a no-op on the DAG") {
    Dagger d(2,1);
    d.build({0,1,2}, {{0,1},{1,2},{2,0}});   // one SCC {0,1,2}
    d.insert_edge(0,2);                       // already same SCC: nothing to the DAG/labels
    CHECK(d.reachable(0,2));
    CHECK(d.reachable(2,0));
}

TEST_CASE("dagger: insert_edge is safe to repeat for the same rep pair (multiplicity bump only)") {
    Dagger d(2,1);
    d.build({0,1,2}, {{0,1}});
    d.insert_edge(1,2);
    d.insert_edge(1,2);     // same (s,t) rep pair again: bumps mult_, must not duplicate the DAG
                             // edge (VertexSet dedups) or corrupt labels
    CHECK(d.reachable(0,2));
    CHECK(d.graph().dag_succ(1).count(2) == 1);
}

TEST_CASE("dagger: SCC merge rewires E_DAG, redirecting parallel edges to the same external successor") {
    // 0->1->2->0 will merge into one SCC; both 0 and 1 independently point out to 3
    // (via different E edges/rep pairs) -- after the merge both must redirect onto the
    // SAME (center,3) DAG edge instead of leaving stale or duplicated edges.
    Dagger d(1,1);
    d.build({0,1,2,3}, {{0,1},{1,2},{0,3},{1,3}});
    d.insert_edge(2,0);
    CHECK(d.reachable(0,3));
    CHECK(d.reachable(1,3));
    CHECK(d.graph().dag_succ(0).count(3) == 1);   // redirected + deduped, not left as two edges
}

TEST_CASE("dagger: merge assigns center the label of t (Remark 2), which subsumes the whole merged set") {
    // Hand-verified at k=1, seed=1 (single deterministic post-order pass, no shuffle):
    // build({0,1,2,3}, {(0,1),(1,2),(1,3)}) labels as
    //   label(0)=[0,4) label(1)=[0,3) label(2)=[0,1) label(3)=[1,2)
    // so 0 (=t after the merge) already subsumes 3, but 2 (=s) does not.
    Dagger d(1, 1);
    d.build({0,1,2,3}, {{0,1},{1,2},{1,3}});
    REQUIRE(d.labels().subsumes(0, 3));        // t(=0) already reaches 3 before the merge
    REQUIRE_FALSE(d.labels().subsumes(2, 3));  // s(=2) does NOT -- the asymmetry Remark 2 needs
    d.insert_edge(2, 0);   // closes 0->1->2->0; merges {0,1,2}, center = 0 (largest tie -> smallest id)
    CHECK(d.graph().dag_succ(0).count(3) == 1);  // sanity: the rewired edge 0->3 really exists
    CHECK(d.reachable(0, 3));   // only passes if center's label came from t (wide), not s (narrow)
}

TEST_CASE("dagger: insert_edge's no-cycle branch propagates the enlarged label up two ancestor levels") {
    // Hand-verified at k=1, seed=1: chain 0->1->2 labels as
    //   label(0)=[0,3) label(1)=[0,2) label(2)=[0,1)
    // and isolated 3 labels as [3,4). insert_edge(2,3) enlarges label(2) to [0,5), which
    // escapes label(1)'s [0,2) (needs re-enlarging) and, transitively, label(0)'s [0,3)
    // (needs re-enlarging too) -- a two-hop propagate_up climb.
    Dagger d(1,1);
    d.build({0,1,2,3}, {{0,1},{1,2}});   // chain 0->1->2; 3 isolated
    d.insert_edge(2,3);                   // no cycle (3 has no out-edges)
    CHECK(d.labels().subsumes(1,2));      // level-1 ancestor re-enlarged
    CHECK(d.reachable(0,3));              // level-2 ancestor (0) re-enlarged too
}
