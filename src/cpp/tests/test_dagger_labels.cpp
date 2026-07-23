// cpp_tests already defines main (see test_dyn_scc.cpp) — do NOT define it here.
#include "doctest.h"
#include "reachability/dynamic/dagger_labels.hpp"
#include "reachability/dynamic/graph.hpp"

using namespace reachability::dynamic;

// A fixed DAG of singletons: 0 -> 1 -> 2, and 0 -> 2, plus a sibling branch 1 -> 3.
// The sibling (3) is load-bearing (see mutation-test note below): without it every rep's
// `b` collapses to 0 (they all share the same first-visited sink, 2), so a mutant
// `subsumes` that drops the `b` half of Property 1 goes undetected.
static DynamicGraph make_chain() {
    DynamicGraph g;
    for (vertex_t v : {0u,1u,2u,3u}) { g.add_vertex(v); g.dag_add_vertex(v); }
    g.dag_add_edge(0,1); g.dag_add_edge(1,2); g.dag_add_edge(0,2); g.dag_add_edge(1,3);
    return g;
}

TEST_CASE("dagger_labels: Property 1 holds on a fixed DAG") {
    DynamicGraph g = make_chain();
    std::unordered_map<vertex_t,uint32_t> size = {{0,1},{1,1},{2,1},{3,1}};
    DaggerLabels lab(2);
    lab.assign_initial(g, {0,1,2,3}, size, /*seed=*/1);

    // Every DAG edge s->t: s reaches t, so L_s must subsume L_t (Property 1).
    CHECK(lab.subsumes(0,1));
    CHECK(lab.subsumes(1,2));
    CHECK(lab.subsumes(0,2));
    CHECK(lab.subsumes(1,3));
    CHECK(lab.subsumes(0,3));
    // Reflexive.
    CHECK(lab.subsumes(0,0));
    // Non-reachable pairs need NOT subsume, and here must not (else the label is useless):
    CHECK_FALSE(lab.subsumes(2,0));
    CHECK_FALSE(lab.subsumes(1,0));
    // 3 and 2 are unordered siblings under 1 (neither reaches the other): this pair is
    // the one that pins the `b` half of subsumption (see mutation-test note above).
    CHECK_FALSE(lab.subsumes(3,2));
    CHECK_FALSE(lab.subsumes(2,3));
}

TEST_CASE("dagger_labels: post-order counter increments by SCC size") {
    // One rep of size 3 (a folded SCC) with no children: its end - start reflects size.
    DynamicGraph g;
    g.dag_add_vertex(5);
    std::unordered_map<vertex_t,uint32_t> size = {{5,3}};
    DaggerLabels lab(1);
    lab.assign_initial(g, {5}, size, 1);
    CHECK(lab.e(5,0) - lab.b(5,0) == 3);   // width == size for a childless leaf
}

TEST_CASE("dagger_labels: enlarge then propagate restores Property 1 up the ancestors") {
    // DAG: 0 -> 1 -> 2. Give 2 a fresh wider label; enlarging 1 to cover 2 must
    // then propagate so 0 covers 1.
    DynamicGraph g;
    for (vertex_t v : {0u,1u,2u}) g.dag_add_vertex(v);
    g.dag_add_edge(0,1); g.dag_add_edge(1,2);
    std::unordered_map<vertex_t,uint32_t> size = {{0,1},{1,1},{2,1}};
    DaggerLabels lab(2);
    lab.assign_initial(g, {0,1,2}, size, 1);

    // Simulate 2's interval growing (as if 2 absorbed a new child): widen it by hand
    // through enlarge against a synthetic wider rep is awkward; instead enlarge 1<-2, 0<-1.
    lab.enlarge_to_cover(1, 2);
    lab.propagate_up(g, 1);
    CHECK(lab.subsumes(0,1));
    CHECK(lab.subsumes(1,2));
    CHECK(lab.subsumes(0,2));   // transitively, by Property 1
}

TEST_CASE("dagger_labels: propagate_up climbs to the grandparent, not just the direct parent") {
    // NOTE on the companion test above: on a bare 0->1->2 chain, Property 1 already
    // holds right after assign_initial (that's the whole point of post-order interval
    // labeling), so enlarge_to_cover(1,2) there is a no-op (1 already subsumes 2), and
    // 0 -- the sole root of a single connected DAG -- trivially subsumes everyone
    // because its own interval already spans the whole counter range. Verified
    // empirically: with both enlarge_to_cover and propagate_up stubbed to no-ops, that
    // test's three CHECKs still pass. It is a compile/smoke check of the API, not a
    // pin on propagate_up's climbing behaviour.
    //
    // This test forces a real, multi-level climb: a second, disconnected root (3) means
    // 0's initial interval does NOT already span 3's position, so subsumes(0,3) is
    // false until propagation genuinely reaches 0 (two hops up from the rep that grew).
    DynamicGraph g;
    for (vertex_t v : {0u,1u,2u,3u}) g.dag_add_vertex(v);
    g.dag_add_edge(0,1); g.dag_add_edge(1,2);   // chain 0->1->2
    // 3 is a separate root: no edge touches it, so it is labeled in its own DFS pass,
    // landing outside every interval on the 0->1->2 chain.
    std::unordered_map<vertex_t,uint32_t> size = {{0,1},{1,1},{2,1},{3,1}};
    DaggerLabels lab(1);
    lab.assign_initial(g, {0,1,2,3}, size, /*seed=*/1);

    REQUIRE_FALSE(lab.subsumes(0,3));   // precondition: real work is required below

    // Simulate 2 absorbing reachability to 3 (e.g. a merge/edge-insert elsewhere raised
    // 2's label): widen 2 to cover 3, a rep well outside 2's own subtree, so the
    // enlargement is a genuine change, not a no-op.
    lab.enlarge_to_cover(2, 3);
    lab.propagate_up(g, 2);

    CHECK(lab.subsumes(1,2));   // direct parent: repaired in the first hop
    CHECK(lab.subsumes(0,1));   // grandparent: repaired only if propagation keeps climbing
    CHECK(lab.subsumes(0,2));   // transitively, by Property 1
    CHECK(lab.subsumes(0,3));   // and 0 now reaches all the way to what 2 absorbed
}
