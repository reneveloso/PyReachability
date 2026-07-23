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

    // Update (paper §5.1): add (u,v) to E. u,v must already be known vertices (added
    // via build(), or a later insert_vertex()) -- Representative::find asserts this in
    // debug builds. s=find(u), t=find(v); s==t is an internal edge (nothing to the
    // DAG/labels). Otherwise, per Remark 1, the insert merges SCCs iff t already
    // reaches s:
    //   - no cycle: (s,t) is added to E_DAG (bumping its multiplicity), and s's label
    //     is enlarged to cover t (then propagated to s's ancestors) if it doesn't
    //     already.
    //   - cycle: every rep genuinely on a real E_DAG path t -> ... -> s merges into the
    //     largest-by-size member (`center`); E_DAG is rewired so every edge that
    //     touched a merged member now touches `center` instead (multiplicities summed,
    //     now-internal edges/self-loops dropped); `center` inherits t's label (Remark
    //     2: L_t already subsumes every merged member) and that label is propagated to
    //     center's ancestors; the absorbed reps' labels are erased.
    //
    // remove_edge, insert_vertex, remove_vertex are added in later tasks.
    void insert_edge(vertex_t u, vertex_t v);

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
