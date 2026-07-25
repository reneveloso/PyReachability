#pragma once

#include "reachability/dynamic/graph.hpp"
#include "reachability/dynamic/index.hpp"

#include <cstddef>
#include <cstdint>
#include <unordered_map>
#include <vector>

namespace reachability::dynamic {

// Feline-PK façade: maintains (DynamicGraph, Representative, DynIndex) under updates.
class FelinePK {
public:
    // Alg. 7: insert a disconnected vertex (O(1)).
    void insert_vertex(vertex_t v);
    // Alg. 8: remove a disconnected vertex (O(1)); v must be isolated in E.
    void remove_vertex(vertex_t v);

    // Alg. 10: insert edge (u, v). Two branches: if the edge closes no cycle the X/Y order
    // is repaired in place; if it closes one, the cycle is folded into a single component.
    //
    // The repair deliberately departs from the thesis's Alg. 10 in two coupled ways — the
    // thesis's line 11 is unsound as written. See feline_pk.cpp and docs/fidelity.md.
    void insert_edge(vertex_t u, vertex_t v);

    // Remove edge (u, v) from the digraph, updating r, E_DAG and the index. If (u,v) is
    // internal to a component, the component may split. No-op if the edge is absent.
    void remove_edge(vertex_t u, vertex_t v);

    // Dynamic reachability query. Maps both endpoints through r_ and asks the index about
    // their representatives; same representative means reachable (one SCC).
    bool reachable(vertex_t u, vertex_t v);

    // Estimated resident size of the index structures (DynIndex's coordinate maps,
    // Representative's parent/rank maps, and the E_DAG multiplicity map). Not part of the
    // reference implementation — the reference had no such method — but ReachabilityIndex
    // requires the property. See the .cpp for what "estimated" means here.
    std::size_t index_size_bytes() const;

    const DynamicGraph& graph() const { return g_; }
    Representative& rep() { return r_; }
    const DynIndex& index() const { return idx_; }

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

    // How many DISTINCT E edges (u,v) currently satisfy r(u)==a and r(v)==b, for each
    // E_DAG edge (a,b). An E_DAG edge exists exactly while its count is positive, so
    // remove_edge decides whether to drop it in O(1) instead of scanning the digraph for
    // a surviving link (the "enumeration cost" design note in docs/architecture.md).
    // E is a SIMPLE digraph, so "distinct E edge" is what is counted: re-inserting an
    // edge that is already present must not bump the count, or the E_DAG edge could never
    // be drained. Component merges sum the counts of the edges they collapse; splits
    // recompute them for the new representatives.
    std::unordered_map<uint64_t, int> mult_;
};

} // namespace reachability::dynamic
