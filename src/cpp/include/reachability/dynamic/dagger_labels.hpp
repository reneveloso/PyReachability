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

    std::size_t size_bytes() const;

private:
    int k_;
    std::unordered_map<vertex_t, std::vector<int64_t>> lab_;
};

} // namespace reachability::dynamic
