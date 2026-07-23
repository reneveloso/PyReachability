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
