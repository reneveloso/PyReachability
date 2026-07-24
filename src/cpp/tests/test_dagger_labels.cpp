// cpp_tests already defines main (see test_dyn_scc.cpp) — do NOT define it here.
#include "doctest.h"
#include "reachability/dynamic/dagger_labels.hpp"
#include "reachability/dynamic/graph.hpp"

#include <algorithm>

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

TEST_CASE("dagger_labels: relabel_split reseeds the counter from parent_start, not 0") {
    // Simulates the aftermath of a split: 10 -> 11 -> 12 used to be one folded SCC.
    // 12 stays behind (e.g. as the residual/parent position); {10,11} is the clist of
    // components split off, and `parent_start` is the recorded start-vector of the old
    // parent SCC (the caller's job, not relabel_split's -- it's just handed the vector).
    DynamicGraph g;
    for (vertex_t v : {10u, 11u, 12u}) g.dag_add_vertex(v);
    g.dag_add_edge(10, 11);
    g.dag_add_edge(11, 12);

    std::unordered_map<vertex_t, uint32_t> size = {{10,1}, {11,1}, {12,1}};
    // Nonzero in every dimension so a mutant that seeds from 0 cannot slip through by
    // coincidence in one dimension but not the other.
    std::vector<int64_t> parent_start = {50, 70};

    DaggerLabels lab(2);
    lab.relabel_split(g, parent_start, {10, 11}, size, /*seed=*/1);

    REQUIRE(lab.has(10));
    REQUIRE(lab.has(11));
    CHECK_FALSE(lab.has(12));   // 12 is not in clist: relabel_split must not touch it

    // Property 1 within the relabelled sub-DAG: 10 -> 11, so L_10 must subsume L_11.
    CHECK(lab.subsumes(10, 11));
    CHECK_FALSE(lab.subsumes(11, 10));

    // Every relabelled rep's start must be at least the parent's old start, in every
    // dimension (paper §5.2.2: a split component inherits the parent's coordinate
    // range instead of restarting the counter from 0).
    for (int i = 0; i < 2; ++i) {
        CHECK(lab.b(10, i) >= parent_start[i]);
        CHECK(lab.b(11, i) >= parent_start[i]);
    }
}

TEST_CASE("dagger_labels: add_singleton derives from out-neighbours' labels") {
    DynamicGraph g;
    for (vertex_t v : {100u, 101u}) g.dag_add_vertex(v);
    // 100 and 101 are unconnected (two separate one-node roots) so assign_initial gives
    // them distinct b/e per dimension -- needed to catch a min/max direction bug below.
    std::unordered_map<vertex_t, uint32_t> size = {{100,1}, {101,1}};
    DaggerLabels lab(2);
    lab.assign_initial(g, {100, 101}, size, /*seed=*/1);
    REQUIRE(lab.b(100, 0) != lab.b(101, 0));   // precondition: values really are distinct

    // New singleton 200 points at both 100 and 101 (out_reps = {100, 101}).
    std::unordered_map<vertex_t, uint32_t> size2 = {{100,1}, {101,1}, {200,1}};
    lab.add_singleton(200, {100, 101}, size2, /*global_end=*/999);

    for (int i = 0; i < 2; ++i) {
        int64_t exp_b = std::min(lab.b(100, i), lab.b(101, i));
        int64_t exp_e = std::max(lab.e(100, i), lab.e(101, i)) + 1;
        CHECK(lab.b(200, i) == exp_b);
        CHECK(lab.e(200, i) == exp_e);
    }
    // 200 -> {100,101}, so 200 must subsume each (Property 1); neither reaches 200 back.
    CHECK(lab.subsumes(200, 100));
    CHECK(lab.subsumes(200, 101));
    CHECK_FALSE(lab.subsumes(100, 200));
    CHECK_FALSE(lab.subsumes(101, 200));
}

TEST_CASE("dagger_labels: add_singleton with no out-neighbours sits at [global_end, global_end+1]") {
    DaggerLabels lab(2);
    std::unordered_map<vertex_t, uint32_t> size = {{300,1}};
    lab.add_singleton(300, /*out_reps=*/{}, size, /*global_end=*/999);
    for (int i = 0; i < 2; ++i) {
        CHECK(lab.b(300, i) == 999);
        CHECK(lab.e(300, i) == 1000);
    }
}

TEST_CASE("dagger_labels: max_end reflects growth from enlarge_to_cover and propagate_up") {
    // Regression companion to test_dagger.cpp's "a childless insert_vertex's floor
    // reflects growth from an earlier insert_edge": max_end() is the mechanism that
    // test relies on, so pin it directly at the DaggerLabels level too. Chain 0->1->2,
    // plus a disconnected root 3 (so growth genuinely has to propagate, same shape as
    // "propagate_up climbs to the grandparent" above).
    DynamicGraph g;
    for (vertex_t v : {0u,1u,2u,3u}) g.dag_add_vertex(v);
    g.dag_add_edge(0,1); g.dag_add_edge(1,2);
    std::unordered_map<vertex_t,uint32_t> size = {{0,1},{1,1},{2,1},{3,1}};
    DaggerLabels lab(1);
    lab.assign_initial(g, {0,1,2,3}, size, /*seed=*/1);

    // Right after assign_initial, max_end() must already equal the largest e() written
    // (not 0, and not understated).
    int64_t expect = std::max({lab.e(0,0), lab.e(1,0), lab.e(2,0), lab.e(3,0)});
    CHECK(lab.max_end() == expect);

    int64_t before = lab.max_end();

    // Widen 2 to cover 3 (a rep well outside 2's own subtree, so this is a genuine
    // change) and propagate up through 1 to 0.
    lab.enlarge_to_cover(2, 3);
    lab.propagate_up(g, 2);

    // max_end() must never be less than any individual rep's own end...
    for (vertex_t v : {0u,1u,2u,3u})
        CHECK(lab.max_end() >= lab.e(v, 0));
    // ...and it must actually have grown to reflect the propagated widening, not just
    // stayed pinned at its pre-growth value.
    CHECK(lab.max_end() > before);
    CHECK(lab.max_end() == lab.e(0, 0));   // 0 (the climb's top) now holds the new max
}

TEST_CASE("dagger_labels: erase drops a rep's label") {
    DynamicGraph g;
    g.dag_add_vertex(7);
    std::unordered_map<vertex_t, uint32_t> size = {{7,1}};
    DaggerLabels lab(1);
    lab.assign_initial(g, {7}, size, 1);
    REQUIRE(lab.has(7));
    lab.erase(7);
    CHECK_FALSE(lab.has(7));
}
