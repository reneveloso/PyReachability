#pragma once

#include "reachability/dynamic/graph.hpp"
#include "reachability/dynamic/index.hpp"
#include "reachability/dynamic/positive_cut.hpp"

#include <cstddef>
#include <cstdint>
#include <unordered_map>
#include <vector>

namespace reachability::dynamic {

// Feline-PK façade: maintains (DynamicGraph, Representative, DynIndex) under updates.
class FelinePK {
public:
    // Alg. 7: insert a disconnected vertex (O(1)). No-op if v already exists.
    void insert_vertex(vertex_t v);
    // Alg. 8 removes a vertex that is already disconnected, in O(1). A vertex that still has
    // edges loses them first, at the cost of one remove_edge each. No-op if v is unknown.
    void remove_vertex(vertex_t v);

    // Alg. 10: insert edge (u, v). Two branches: if the edge closes no cycle the X/Y order
    // is repaired in place; if it closes one, the cycle is folded into a single component.
    //
    // The repair deliberately departs from the thesis's Alg. 10 in two coupled ways — the
    // thesis's line 11 is unsound as written. See feline_pk.cpp and docs/fidelity.md.
    // Missing endpoints are created; re-inserting an edge is a no-op.
    void insert_edge(vertex_t u, vertex_t v);

    // Remove edge (u, v) from the digraph, updating r, E_DAG and the index. If (u,v) is
    // internal to a component, the component may split. No-op if the edge is absent.
    void remove_edge(vertex_t u, vertex_t v);

    // Dynamic reachability query. Maps both endpoints through r_ and asks the index about
    // their representatives; same representative means reachable (one SCC).
    bool reachable(vertex_t u, vertex_t v);

    // Estimated resident size of the index structures: DynIndex's coordinate maps,
    // Representative's parent/rank maps, the E_DAG multiplicity map, and the positive
    // cut's forest. Not part of the reference implementation — the reference had no such
    // method — but ReachabilityIndex requires the property. See the .cpp for what
    // "estimated" means here.
    std::size_t index_size_bytes() const;

    // (Re)build the exact positive cut over the current E_DAG, in O(|V_DAG| + |E_DAG|).
    // Nothing calls this automatically after an update: the cut is maintained by DECAY —
    // updates only ever drop labels — so a caller decides when paying for a fresh
    // labelling is worth it. Seeding an index and then calling this once is the intended
    // use; `positive_cut().labelled_count()` reports how much of it survives afterwards.
    void relabel_positive_cut();

    const DynamicGraph& graph() const { return g_; }
    Representative& rep() { return r_; }
    const DynIndex& index() const { return idx_; }
    const PositiveCut& positive_cut() const { return pc_; }

private:
    // Packed (tail, head) key for mult_. Both are representatives, so uint32 each.
    static uint64_t key(vertex_t a, vertex_t b) {
        return (static_cast<uint64_t>(a) << 32) | static_cast<uint64_t>(b);
    }

    void fold_cycle(vertex_t u, vertex_t v, const std::vector<vertex_t>& v_cycles);
    void reinsert_dag_edge(vertex_t u, vertex_t v);
    void split_component(vertex_t old_rep, vertex_t u, vertex_t v);

    DynamicGraph g_;
    Representative r_;
    DynIndex idx_;
    PositiveCut pc_;

    // How many DISTINCT E edges (u,v) satisfy r(u)==a and r(v)==b, for each E_DAG edge
    // (a,b) — so remove_edge can decide in O(1) whether the edge it just removed was the
    // last one holding a DAG edge up, instead of scanning the digraph for a survivor (the
    // "enumeration cost" design note in docs/architecture.md).
    //
    // ONLY THE EXCEPTIONS ARE STORED: an E_DAG edge with no entry here has a count of
    // exactly one. That is the overwhelmingly common case — a count above one needs two
    // distinct E edges running between the same pair of components, which cannot happen at
    // all until a fold builds a component with more than one member. Storing the implied
    // ones cost 16.5M entries on a condensed citation graph where every single count was 1,
    // and it showed: ~395 MB of index and 17% on the build. Read counts through
    // mult_of(), and change them only through bump_mult()/drop_mult(), which keep the
    // "absent means one" convention in one place.
    //
    // E is a SIMPLE digraph, so "distinct E edge" is what is counted: re-inserting an edge
    // that is already present must not bump the count, or the E_DAG edge could never be
    // drained. Folds sum the counts of the edges they collapse; splits recompute them for
    // the new representatives.
    std::unordered_map<uint64_t, int> mult_;

    // For each representative, the members it absorbed in a fold that still hang, in the
    // positive cut's forest, from a parent outside the component. Together with the
    // representative itself these are all the forest edges entering the component, so
    // remove_edge can detach each one that loses its E_DAG edge. Usually empty.
    std::unordered_map<vertex_t, std::vector<vertex_t>> absorbed_;

    bool hangs_from(vertex_t m, vertex_t a);  // is m's forest parent now in a's component?

    int mult_of(uint64_t k) const;            // count of an EXISTING E_DAG edge
    void bump_mult(vertex_t a, vertex_t b);   // one more E edge backs (a,b)
    bool drop_mult(vertex_t a, vertex_t b);   // one fewer; false once nothing backs it
};

} // namespace reachability::dynamic
