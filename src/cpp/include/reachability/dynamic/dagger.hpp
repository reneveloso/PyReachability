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
// edge-multiplicity map, under updates (insert/remove edge, insert/remove vertex) and
// queries.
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
    // via build(), or insert_vertex()) -- Representative::find asserts this in debug
    // builds. s=find(u), t=find(v); s==t is an internal edge (nothing to the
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
    void insert_edge(vertex_t u, vertex_t v);

    // Update (paper §5.2): remove (u,v) from E. No-op if (u,v) is not in E. s=find(u),
    // t=find(v):
    //   - inter-SCC (s!=t): (u,v) was one of possibly several E edges contributing to
    //     the (s,t) DAG edge's multiplicity -- decrement it, and only drop the DAG edge
    //     (and its mult_ entry) once the count hits zero. Labels are left untouched
    //     (§5.2.2): removing an edge can only ever make a label too WIDE (a false
    //     positive on subsumes, which the pruned DFS in reachable() still resolves
    //     correctly), never too narrow, so Property 1 (no false negative) is preserved
    //     without any relabeling work here.
    //   - intra-SCC (s==t): the component may have just split. Its members are found by
    //     scanning the digraph for every vertex whose representative is s (union-find
    //     has no reverse index -- same O(|V|) trade-off documented for Feline-PK's own
    //     remove_edge/split_component). A plain tarjan_within over those members decides
    //     it: one partition means no split (labels/DAG untouched); more than one means a
    //     real split, and the old rep's E_DAG/mult_/label entries are torn down and
    //     rebuilt from scratch for the new reps (one per partition, paper §5.2.1) by
    //     re-scanning every E edge touching the old members. The new reps are then
    //     relabeled (paper §5.2.2's relabel_split, seeded from the old rep's own start so
    //     the split keeps coordinates inside the old range where possible), and any new
    //     rep whose end now overflows that old range is propagated up to its ancestors
    //     so Property 1 keeps holding above the split.
    //
    //     This uses PLAIN tarjan_within over the WHOLE old component, not the paper's
    //     pruned extractComponents (§5.2.1: early stop on reaching v, bottom-up parent
    //     queue) -- both yield the identical partition; the pruned version is a
    //     performance-only refinement, deferred (see docs/methods.md known limits).
    void remove_edge(vertex_t u, vertex_t v);

    // Update (paper §5.3): add a brand-new vertex `v` (isolated, no incident edges yet
    // -- the caller adds those afterwards via insert_edge(), exactly like build()).
    // Precondition: `v` is not already known (r_.contains(v) == false). Makes `v` its
    // own singleton set/DAG node/SCC (size 1), and gives it a fresh label: since it has
    // no children yet, it sits at the bottom-right of every dimension --
    // [lab_.max_end(), lab_.max_end()+1) at the time of the call -- past every existing
    // (or ever-existed) label, so Property 1 cannot be violated by a stale ancestor
    // failing to subsume it. lab_.max_end() is the label store's own high-water mark,
    // updated at every end-write site (including insert_edge's
    // enlarge_to_cover/propagate_up growth), so this floor can never go stale the way a
    // façade-side mirror could -- see .superpowers/sdd/task-7-report.md's "Fix:
    // global_end_ maintenance" section for the bug this replaced.
    void insert_vertex(vertex_t v);

    // Update (paper §5.3): remove vertex `v`. Precondition: `v` is isolated in E (no
    // incident edges -- mirrors FelinePK::remove_vertex; the Cython/Python layer drives
    // edge teardown first) and is therefore necessarily its own singleton
    // representative (an isolated vertex cannot have been merged into a larger SCC).
    // Drops its label, its DAG node, its union-find entry, its E node, and its
    // scc_size_ entry -- the reverse of insert_vertex. Querying a removed vertex
    // afterwards is out of scope here (guarded at the Python layer, same as
    // FelinePK::remove_vertex).
    void remove_vertex(vertex_t v);

private:
    static uint64_t key(vertex_t a, vertex_t b) { return (uint64_t(a) << 32) | b; }

    DynamicGraph g_;
    Representative r_;
    DaggerLabels lab_;
    std::unordered_map<uint64_t, int> mult_;
    std::unordered_map<vertex_t, uint32_t> scc_size_;
    int k_;
    uint32_t seed_;
};

} // namespace reachability::dynamic
