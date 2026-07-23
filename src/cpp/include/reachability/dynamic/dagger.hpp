#pragma once

#include "reachability/dynamic/dagger_labels.hpp"
#include "reachability/dynamic/graph.hpp"
#include "reachability/dynamic/representative.hpp"

#include <cstddef>
#include <cstdint>
#include <unordered_map>
#include <utility>
#include <vector>

namespace reachability::dynamic {

// DAGGER façade (Yıldırım, Chaoji, Zaki, arXiv:1301.0977): maintains (DynamicGraph,
// Representative, k-dim relaxed interval labels) plus a DAGGER-local E_DAG
// edge-multiplicity map, under updates (insert/remove edge/vertex, added in later
// tasks) and queries.
class Dagger {
public:
    explicit Dagger(int k = 2, uint32_t seed = 1) : lab_(k), k_(k), seed_(seed) {}

    // Initial construction (paper §4.1): condense `edges` over `vertices` into an SCC
    // DAG via Tarjan, then assign k relaxed interval labels over that condensation
    // (paper §4.2, via DaggerLabels::assign_initial).
    void build(const std::vector<vertex_t>& vertices,
              const std::vector<std::pair<vertex_t, vertex_t>>& edges);

    // Reachability query (paper §3.2). s == t (same SCC): true. !subsumes(s,t):
    // conclusively false (Property 1 -- No False Negative). Otherwise a pruned DFS
    // over the SCC DAG from s, cutting any branch whose label does not subsume t's.
    bool reachable(vertex_t u, vertex_t v);

    const DynamicGraph& graph() const { return g_; }
    const DaggerLabels& labels() const { return lab_; }

    // Estimated resident size of the index structures (labels + union-find). Not part
    // of the reference implementation; see FelinePK::index_size_bytes for the
    // estimate's caveats (no accounting for unordered_map/vector per-node overhead).
    std::size_t index_size_bytes() const;

    /* update ops (insert_edge, remove_edge, insert_vertex, remove_vertex) are added
       in later tasks. */

private:
    static uint64_t key(vertex_t a, vertex_t b) { return (uint64_t(a) << 32) | b; }

    DynamicGraph g_;
    Representative r_;
    DaggerLabels lab_;
    std::unordered_map<uint64_t, int> mult_;
    std::unordered_map<vertex_t, uint32_t> scc_size_;
    int k_;
    uint32_t seed_;
    int64_t global_end_ = 0;
};

} // namespace reachability::dynamic
