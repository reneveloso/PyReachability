#pragma once
#include "reachability/dynamic/graph.hpp"
#include <cstdint>
#include <unordered_map>
#include <vector>

namespace reachability::dynamic {

// k relaxed interval labels per representative (GRAIL-style, dynamic).
// Layout: lab_[r] has length 2k; dims [0,k) are starts b, [k,2k) are ends e.
class DaggerLabels {
public:
    explicit DaggerLabels(int k) : k_(k) {}
    int dim() const { return k_; }
    bool has(vertex_t r) const { return lab_.find(r) != lab_.end(); }
    int64_t b(vertex_t r, int i) const { return lab_.at(r)[i]; }
    int64_t e(vertex_t r, int i) const { return lab_.at(r)[k_ + i]; }

    // Property 1 test: L_s subsumes L_t in every dimension.
    bool subsumes(vertex_t s, vertex_t t) const;

    // k post-order traversals over the sub-DAG induced by `reps`; counter += scc_size.
    void assign_initial(const DynamicGraph& g, const std::vector<vertex_t>& reps,
                        const std::unordered_map<vertex_t, uint32_t>& scc_size, uint32_t seed);

    // Widen L_s, elementwise, to also cover L_t: b(s,i)=min(b(s,i),b(t,i)),
    // e(s,i)=max(e(s,i),e(t,i)+1) for all i (paper §5.1.2).
    void enlarge_to_cover(vertex_t s, vertex_t t);

    // Call after `s`'s label grew (e.g. via enlarge_to_cover): walk ancestors of `s`
    // via dag_pred, enlarging each parent to cover its children so Property 1 (every
    // DAG edge's label subsumption) holds again all the way to the sub-DAG roots.
    void propagate_up(const DynamicGraph& g, vertex_t s);

    // Re-run the post-order traversal over ONLY the reps in `clist` (a sub-DAG split
    // off from a parent SCC, with a single root and single leaf), seeding each
    // dimension's counter from the parent's own start `parent_start[i]` instead of 0
    // (paper §5.2.2) so the split components keep coordinates inside the parent's old
    // range where possible. Any end value that overflows the parent's old interval is
    // left for the caller to fix via propagate_up -- this function does not call it.
    void relabel_split(const DynamicGraph& g, const std::vector<int64_t>& parent_start,
                       const std::vector<vertex_t>& clist,
                       const std::unordered_map<vertex_t, uint32_t>& scc_size, uint32_t seed);

    // A new size-1 SCC `r`: for each dim i, b(r,i) = min over out_reps c of b(c,i),
    // e(r,i) = max over out_reps c of e(c,i)+1; if `out_reps` is empty, r sits at
    // [global_end, global_end+1] in every dimension (paper §5.3).
    void add_singleton(vertex_t r, const std::vector<vertex_t>& out_reps,
                       const std::unordered_map<vertex_t, uint32_t>& scc_size,
                       int64_t global_end);

    // Overwrite `dst`'s label with a copy of `src`'s (paper §5.1, Remark 2: after an
    // SCC merge, the chosen center inherits the label of the rep whose reachability
    // triggered the merge -- that rep's label already subsumes every member being
    // folded in, so this is cheaper than recomputing from scratch). `src` must already
    // have a label; `dst` need not (this also serves to give a rep its first label).
    void set_label_from(vertex_t dst, vertex_t src);

    // Drop `r`'s label (paper §5.3, vertex/SCC removal).
    void erase(vertex_t r);

    std::size_t size_bytes() const;

private:
    // Shared post-order pass used by both assign_initial and relabel_split: for each
    // of the k dimensions, DFS the sub-DAG induced by `reps` (dag_succ edges filtered
    // to `reps`), starting that dimension's counter at `start_ctr[i]`. Every rep in
    // `reps` must already have an entry in lab_ before this runs.
    void post_order_assign(const DynamicGraph& g, const std::vector<vertex_t>& reps,
                           const std::unordered_map<vertex_t, uint32_t>& scc_size,
                           uint32_t seed, const std::vector<int64_t>& start_ctr);

    int k_;
    std::unordered_map<vertex_t, std::vector<int64_t>> lab_;
};

} // namespace reachability::dynamic
