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

TEST_CASE("dagger: insert_edge is safe to repeat for the same rep pair (true no-op on the "
          "second call, not a phantom multiplicity bump)") {
    // Regression (found by test_dagger_stress.cpp's randomised oracle, see
    // task-8-report.md): insert_edge(u,v) used to bump mult_[key(s,t)] on EVERY call,
    // even when (u,v) was already present in E (a simple digraph -- VertexSet dedups
    // the raw edge itself). Since a raw edge can only ever be removed ONCE (a second
    // remove_edge(u,v) is a no-op via g_.has_edge's own guard), that phantom extra
    // multiplicity could never be drained back to zero -- a single remove_edge(1,2)
    // below used to leave the DAG edge alive (mult_ 2 -> 1, not 2 -> 0), a permanent
    // false-positive reachability leak. insert_edge now mirrors remove_edge's own
    // has_edge guard and is a true no-op when the raw edge is already present.
    Dagger d(2,1);
    d.build({0,1,2}, {{0,1}});
    d.insert_edge(1,2);
    d.insert_edge(1,2);     // same (u,v) pair again: must be a genuine no-op, not a
                             // second contributing multiplicity
    CHECK(d.reachable(0,2));
    CHECK(d.graph().dag_succ(1).count(2) == 1);
    d.remove_edge(1,2);     // the ONLY real underlying raw edge -- must fully drop it
    CHECK_FALSE(d.reachable(0,2));
    CHECK(d.graph().dag_succ(1).count(2) == 0);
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

TEST_CASE("dagger: build() does not inflate multiplicity from a duplicate raw edge in the "
          "input list") {
    // Regression (Important finding, review-c161de4..509ae80.diff): build()'s step-4
    // multiplicity count used to iterate the RAW `edges` vector as given, incrementing
    // mult_[key(s,t)] once per LISTED occurrence -- not once per DISTINCT (u,v) pair
    // actually present in the deduped simple digraph E (DynamicGraph::add_edge dedups
    // via VertexSet::insert; g_.has_edge confirms the dedup). A duplicated raw edge
    // (0,1) listed twice therefore inflated mult_[key(0,1)] to 2, even though E holds
    // exactly one (0,1) edge -- so a SINGLE remove_edge(0,1) only ever drained it to 1,
    // leaving a phantom DAG edge (0,1) and the reachability it grants (0,2) alive
    // forever, with no sequence of removals able to drain it further (a second
    // remove_edge(0,1) is itself a no-op via g_.has_edge's own guard). Fixed by
    // computing E_DAG multiplicities from the deduped E (g_.out_all()) instead of the
    // raw edges vector.
    Dagger d(2, 1);
    d.build({0, 1, 2}, {{0, 1}, {0, 1}, {1, 2}});   // (0,1) listed twice, but E is simple
    CHECK(d.graph().dag_succ(0).count(1) == 1);     // sanity: still one DAG edge, not two
    REQUIRE(d.reachable(0, 2));                     // via 0->1->2
    d.remove_edge(0, 1);                            // the ONLY real underlying raw edge
    CHECK_FALSE(d.reachable(0, 1));                 // must be fully gone after one removal
    CHECK_FALSE(d.reachable(0, 2));                 // and so must the reachability it granted
}

TEST_CASE("dagger: build() still sums multiplicity across genuinely DISTINCT parallel "
          "raw edges into the same SCC") {
    // Companion to the duplicate-edge regression above: two DISTINCT raw edges 0->1 and
    // 0->2, both landing on the same (0, rep{1,2}) DAG edge because {1,2} folds into one
    // SCC, legitimately sum to multiplicity 2 -- this must keep working after the fix
    // moves multiplicity counting off the raw edges vector and onto the deduped E.
    Dagger d(2, 1);
    d.build({0, 1, 2}, {{0, 1}, {0, 2}, {1, 2}, {2, 1}});   // {1,2} is one SCC
    CHECK(d.reachable(0, 1));
    d.remove_edge(0, 1);        // drains one of the two contributing raw edges
    CHECK(d.reachable(0, 1));   // still reachable via 0->2, same SCC as 1
    d.remove_edge(0, 2);        // drains the last one
    CHECK_FALSE(d.reachable(0, 1));
}

TEST_CASE("dagger: remove inter-SCC edge drops reachability") {
    Dagger d(2,1);
    d.build({0,1,2}, {{0,1},{1,2}});
    CHECK(d.reachable(0,2));
    d.remove_edge(1,2);
    CHECK_FALSE(d.reachable(1,2));
    CHECK_FALSE(d.reachable(0,2));
    CHECK(d.reachable(0,1));
}

TEST_CASE("dagger: removing a cycle edge splits the SCC") {
    Dagger d(2,1);
    d.build({0,1,2}, {{0,1},{1,2},{2,0}});   // one SCC
    CHECK(d.reachable(2,0));
    d.remove_edge(2,0);                        // breaks the cycle -> chain 0->1->2
    CHECK(d.reachable(0,2));
    CHECK_FALSE(d.reachable(2,0));
    CHECK_FALSE(d.reachable(1,0));
}

TEST_CASE("dagger: parallel edges use multiplicity (no early DAG-edge drop)") {
    // Two input edges between SCCs {0} and {1,2 folded}: 0->1 and 0->2, both landing on
    // the same (0, rep{1,2}) DAG edge via build()'s own summing (step 4), so it starts
    // at multiplicity 2.
    Dagger d(2,1);
    d.build({0,1,2}, {{0,1},{0,2},{1,2},{2,1}});  // 1,2 form an SCC; two edges 0->{1,2}
    CHECK(d.reachable(0,1));
    d.remove_edge(0,1);        // one of the two parallel DAG edges
    CHECK(d.reachable(0,1));   // still reachable via 0->2 (same SCC as 1)
    d.remove_edge(0,2);        // now the last one
    CHECK_FALSE(d.reachable(0,1));
}

TEST_CASE("dagger: merge-summed multiplicity survives one of its two contributing removals") {
    // insert_edge's cycle-closing merge branch SUMS multiplicities when two different
    // redirected edges collapse onto the same (center, external) DAG pair (this is the
    // exact graph used by "SCC merge rewires E_DAG, redirecting parallel edges to the
    // same external successor" above -- confirmed by hand-tracing insert_edge's merge
    // rewiring loop: touching edges (0,3) and (1,3), both mult 1, both redirect to
    // (center=0, 3), giving new_mult[key(0,3)] = 1 + 1 = 2 via the `+=` line).
    // Unlike the brief's "parallel edges" test above -- which gets its multiplicity-2
    // DAG edge straight from build()'s own step-4 summing, never touching insert_edge's
    // merge-rewiring `+=` at all -- THIS test's multiplicity 2 can ONLY come from that
    // merge summing line, so it is the one that actually exercises (and can catch a
    // regression in) Task 5's insert_edge merge-sum path via remove_edge's decrement.
    Dagger d(1,1);
    d.build({0,1,2,3}, {{0,1},{1,2},{0,3},{1,3}});
    d.insert_edge(2,0);          // merges {0,1,2} into center 0; DAG edge (0,3) now
                                  // carries multiplicity 2
    REQUIRE(d.reachable(0,3));
    d.remove_edge(0,3);          // drains one contributor: 2 -> 1
    CHECK(d.reachable(0,3));     // MUST survive -- only fails if mult was wrongly 1
    d.remove_edge(1,3);          // drains the last contributor: 1 -> 0
    CHECK_FALSE(d.reachable(0,3));   // now genuinely gone
}

TEST_CASE("dagger: remove_edge on a rep pair absent from mult_ is a defensive no-op") {
    // s != t but there was never a live DAG edge between them (e.g. the two vertices
    // were always in different SCCs with no direct E edge) -- removing a nonexistent
    // (u,v) edge is already a no-op via the has_edge guard, so this just confirms the
    // guard fires before touching mult_/E_DAG at all.
    Dagger d(2,1);
    d.build({0,1,2}, {{0,1},{1,2}});
    d.remove_edge(0,2);          // (0,2) was never in E
    CHECK(d.reachable(0,2));     // untouched: still 0->1->2
}

TEST_CASE("dagger: a split component's ancestor keeps reaching the surviving members") {
    // {1,2,3} is one SCC (cycle 1->2->3->1); 0 is an ancestor into it, 2->4 is an exit
    // out of it to a sink. Breaking edge (3,1) turns the cycle into a chain 1->2->3
    // (three singleton SCCs) -- this exercises the split's E_DAG rebuild across BOTH an
    // incoming (0->1) and outgoing (2->4) edge, plus the ancestor 0's own label/DAG
    // reach into the now-split-apart members.
    Dagger d(2,1);
    d.build({0,1,2,3,4}, {{0,1},{1,2},{2,3},{3,1},{2,4}});
    REQUIRE(d.reachable(0,4));
    REQUIRE(d.reachable(3,1));   // same SCC, pre-split
    REQUIRE(d.reachable(3,4));   // same SCC as 2, which reaches 4

    d.remove_edge(3,1);          // breaks the cycle -> chain 1->2->3, branch 2->4

    CHECK(d.reachable(0,4));     // ancestor still reaches through the (now-split) chain
    CHECK(d.reachable(0,3));
    CHECK(d.reachable(1,3));
    CHECK_FALSE(d.reachable(3,1));   // the removed direction: no longer a cycle
    CHECK_FALSE(d.reachable(3,4));   // 3 has no outgoing edge anymore; 4 was only
                                      // reachable via 2
}

TEST_CASE("dagger: split's E_DAG rebuild does not double-count an inter-partition edge's multiplicity") {
    // After a split, an E edge with BOTH endpoints in the old component M is found by
    // the rebuild scan from TWO directions -- once via its tail's succ(), once via its
    // head's pred() -- and must be deduped (`seen` in the implementation) so it
    // contributes multiplicity 1, not 2, to its new (rep,rep) pair. Without the dedup,
    // a SINGLE real E edge would survive TWO remove_edge calls instead of one -- a false
    // positive on reachability after the first.
    Dagger d(2,1);
    d.build({0,1,2}, {{0,1},{1,2},{2,0}});   // one SCC
    d.remove_edge(2,0);                        // splits into three singletons, chain
                                                // 0->1->2; rebuild sees E edge (0,1) and
                                                // (1,2), each from BOTH directions
    REQUIRE(d.reachable(0,1));
    d.remove_edge(0,1);        // the ONLY real E edge between these two reps
    CHECK_FALSE(d.reachable(0,1));   // must drop after exactly one removal, not two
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

TEST_CASE("dagger: reachable on a never-inserted id returns false (existence guard)") {
    Dagger d(2, 1);
    d.build({0,1,2,3}, {{0,1},{1,2},{0,3}});
    CHECK_FALSE(d.reachable(0, 999));
    CHECK_FALSE(d.reachable(999, 0));
}

TEST_CASE("dagger: reachable's existence guard prevents an unknown id from aliasing onto "
          "vertex 0's SCC") {
    // Regression for an Important review finding: Representative::find(v) on an
    // unknown v is guarded only by `assert(contains(v))` -- compiled OUT in a Release
    // (NDEBUG) build. Without reachable()'s own existence guard (mirroring
    // FelinePK::reachable's `if (!r_.contains(u) || !r_.contains(v)) return false;`),
    // find(999) falls into `parent_[root]`'s operator[], which SILENTLY
    // default-inserts (999, 0) -- aliasing the never-inserted id 999 onto whatever SCC
    // vertex-id 0 belongs to, AND permanently polluting parent_ with that bogus entry.
    //
    // Here 1->0 is a real DAG edge (1 is not itself vertex 0), so reachable(1,0) is
    // genuinely true. Without the guard, reachable(1, 999) would have find(999) alias
    // to rep(0)=0, and the pruned DFS would hit `c == t` on that same real 1->0 edge --
    // wrongly returning True for a vertex (999) that was never inserted at all.
    Dagger d(2, 1);
    d.build({0, 1}, {{1, 0}});
    REQUIRE(d.reachable(1, 0));          // sanity: the real edge the aliasing would hijack

    CHECK_FALSE(d.reachable(1, 999));    // guarded: 999 does not exist -> False
    // Idempotence: a second call must behave identically -- guards against the guard
    // itself being bypassed by a stale parent_[999] entry left over from a first,
    // unguarded call (the "permanently polluted" half of the bug).
    CHECK_FALSE(d.reachable(1, 999));
    CHECK_FALSE(d.reachable(999, 1));
}

TEST_CASE("dagger: insert_vertex then connect it") {
    Dagger d(2,1);
    d.build({0,1}, {{0,1}});
    d.insert_vertex(2);
    CHECK_FALSE(d.reachable(1,2));
    d.insert_edge(1,2);
    CHECK(d.reachable(0,2));
}

TEST_CASE("dagger: insert_vertex gives a childless vertex a real label, not a zeroed/absent one") {
    // A vertex inserted with no out-edges must still get SOME label (paper §5.3:
    // bottom-right of every dim) -- not skip labeling entirely. This is the case the
    // brief's mutation test targets: without add_singleton, `d.labels().has(2)` would
    // be false and reachable() would silently fall back to a conclusive "no" via
    // subsumes()'s has()-guard instead of ever running the DFS.
    Dagger d(2,1);
    d.build({0,1}, {{0,1}});
    d.insert_vertex(2);
    REQUIRE(d.labels().has(2));
    d.insert_edge(1,2);
    // 2 is now a DAG-child of 1; subsumes(1,2) must hold or the pruned DFS in
    // reachable() cuts the branch before ever reaching 2.
    CHECK(d.labels().subsumes(1,2));
    CHECK(d.reachable(0,2));
}

TEST_CASE("dagger: insert_vertex places successive isolated vertices at increasing coordinates") {
    // Two childless vertices inserted back-to-back must not collide on the same
    // [lab_.max_end(), lab_.max_end()+1) slot -- the first insert's own add_singleton
    // write has to fold back into lab_.max_end() before the second insert reads it, or
    // the second insert's label would nest/equal the first's and corrupt subsumes()
    // for anything built on top of them later.
    Dagger d(2,1);
    d.build({0}, {});
    d.insert_vertex(1);
    d.insert_vertex(2);
    REQUIRE(d.labels().has(1));
    REQUIRE(d.labels().has(2));
    CHECK(d.labels().b(2,0) > d.labels().b(1,0));
    CHECK(d.labels().e(2,0) > d.labels().e(1,0));
}

TEST_CASE("dagger: remove isolated vertex") {
    Dagger d(2,1);
    d.build({0,1,2}, {{0,1}});   // 2 is isolated
    d.remove_vertex(2);
    CHECK(d.reachable(0,1));      // rest intact
}

TEST_CASE("dagger: remove_vertex shrinks the index structures and leaves the rest of the graph queryable") {
    Dagger d(2,1);
    d.build({0,1,2,3}, {{0,1},{1,2}});   // 3 is isolated
    REQUIRE(d.labels().has(3));
    d.remove_vertex(3);
    CHECK_FALSE(d.labels().has(3));       // label dropped
    CHECK_FALSE(d.graph().has_vertex(3)); // gone from E
    // Untouched neighbors still resolve correctly.
    CHECK(d.reachable(0,2));
    CHECK(d.reachable(0,1));
    CHECK_FALSE(d.reachable(2,0));
}

TEST_CASE("dagger: insert_vertex then remove_vertex without ever connecting it is a clean round-trip") {
    Dagger d(2,1);
    d.build({0,1}, {{0,1}});
    d.insert_vertex(2);
    REQUIRE(d.labels().has(2));
    d.remove_vertex(2);
    CHECK_FALSE(d.labels().has(2));
    CHECK_FALSE(d.graph().has_vertex(2));
    CHECK(d.reachable(0,1));   // untouched
}

TEST_CASE("dagger: a childless insert_vertex's floor reflects growth from an earlier insert_edge") {
    // Regression for a reviewed bug: the childless-vertex floor (paper §5.3: "the
    // largest existing end value") used to live in a façade-side global_end_ that was
    // only bumped inside build()/insert_vertex() -- NOT when insert_edge grows a label
    // via enlarge_to_cover/propagate_up. That let a later insert_vertex place a new
    // childless vertex's label INSIDE an already-grown ancestor's interval, corrupting
    // subsumes() between two genuinely unrelated vertices.
    //
    // Hand-verified at k=1, seed=1 (deterministic, single post-order pass):
    //   build({0,1}, {{0,1}})   -> label(1)=[0,1), label(0)=[0,2)
    //   insert_vertex(2)        -> label(2)=[2,3)
    //   insert_edge(1,2)        -> enlarge_to_cover(1,2) grows label(1) to [0,4);
    //                               propagate_up grows label(0) to [0,5)
    //   insert_vertex(3)        -> with the bug, still floors at the stale
    //                               facade global_end_=3, landing 3 at [3,4) --
    //                               NESTED inside 1's grown [0,4) -- subsumes(1,3)
    //                               spuriously true even though 1 cannot reach 3.
    Dagger d(1, 1);
    d.build({0,1}, {{0,1}});
    d.insert_vertex(2);
    d.insert_edge(1,2);
    d.insert_vertex(3);

    // 3 must not be spuriously subsumed by either grown ancestor.
    CHECK_FALSE(d.labels().subsumes(1,3));
    CHECK_FALSE(d.labels().subsumes(0,3));

    // reachable() answers must all still be correct (this alone does NOT catch the
    // bug -- the pruned DFS tolerates a spurious subsumes -- but must keep holding).
    CHECK(d.reachable(0,2));
    CHECK(d.reachable(1,2));
    CHECK_FALSE(d.reachable(0,3));
    CHECK_FALSE(d.reachable(1,3));
    CHECK_FALSE(d.reachable(2,3));
    CHECK_FALSE(d.reachable(3,2));
}

TEST_CASE("Dagger: vertex updates are total, whatever the vertex is connected to") {
    // 0 -> 1 -> 2 -> 0 is one component, and 2 -> 3 leaves it.
    Dagger d(2, 1);
    d.build({0, 1, 2, 3}, {{0, 1}, {1, 2}, {2, 0}, {2, 3}});

    for (unsigned v = 0; v < 4; ++v) d.insert_vertex(v);   // all known: nothing may change
    CHECK(d.reachable(1, 0));
    CHECK(d.reachable(0, 3));
    CHECK_FALSE(d.reachable(3, 0));

    d.remove_vertex(1);                                    // breaks the cycle
    CHECK_FALSE(d.reachable(1, 1));
    CHECK_FALSE(d.reachable(0, 2));
    CHECK(d.reachable(2, 0));
    CHECK(d.reachable(2, 3));

    d.insert_edge(0, 1);                                   // creates 1 again, with no old edge
    CHECK(d.reachable(2, 1));
    CHECK_FALSE(d.reachable(1, 2));

    d.remove_vertex(9);                                    // never existed
    CHECK(d.reachable(2, 1));
}
