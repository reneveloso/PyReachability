#include "reachability/dynamic/dagger.hpp"

#include "reachability/dynamic/scc.hpp"

#include <algorithm>
#include <unordered_set>

namespace reachability::dynamic {

void Dagger::build(const std::vector<vertex_t>& vertices,
                   const std::vector<std::pair<vertex_t, vertex_t>>& edges) {
    // (1) every vertex starts as its own singleton set / DAG node, in both E and E_DAG.
    for (vertex_t v : vertices) {
        r_.make_set(v);
        g_.add_vertex(v);
        g_.dag_add_vertex(v);
    }

    // (2) load the digraph E.
    for (const auto& [u, v] : edges) g_.add_edge(u, v);

    // (3) initial condensation (paper §4.1): plain Tarjan over the whole vertex set,
    // then fold each nontrivial partition into its first member; singletons keep the
    // find() they already have from make_set (size 1).
    std::vector<std::vector<vertex_t>> partitions = tarjan_within(g_, vertices);
    for (const auto& part : partitions) {
        vertex_t rep = (part.size() > 1) ? r_.unite(part, part[0]) : part[0];
        scc_size_[rep] = static_cast<uint32_t>(part.size());
    }

    // (4) build E_DAG + the DAGGER-local multiplicity map from every E edge that now
    // crosses reps (an E edge internal to a folded SCC contributes nothing here).
    for (const auto& [u, v] : edges) {
        vertex_t s = r_.find(u), t = r_.find(v);
        if (s == t) continue;
        g_.dag_add_edge(s, t);      // idempotent: dag_add_edge inserts into a VertexSet
        mult_[key(s, t)]++;
    }

    // (5) k relaxed interval labels over the condensation (paper §4.2).
    std::unordered_set<vertex_t> rep_set;
    for (vertex_t v : vertices) rep_set.insert(r_.find(v));
    std::vector<vertex_t> reps(rep_set.begin(), rep_set.end());
    lab_.assign_initial(g_, reps, scc_size_, seed_);

    global_end_ = 0;
    for (vertex_t rep : reps)
        for (int i = 0; i < k_; ++i)
            global_end_ = std::max(global_end_, lab_.e(rep, i));
}

bool Dagger::reachable(vertex_t u, vertex_t v) {
    vertex_t s = r_.find(u), t = r_.find(v);
    if (s == t) return true;                 // same SCC (or literally the same rep)
    if (!lab_.subsumes(s, t)) return false;   // Property 1: conclusive negative

    // Pruned DFS over the SCC DAG (paper §3.2): a branch whose label does not subsume
    // t's cannot reach t (Property 1's contrapositive), so it is cut without visiting
    // its children.
    std::unordered_set<vertex_t> visited{s};
    std::vector<vertex_t> stack{s};
    while (!stack.empty()) {
        vertex_t w = stack.back();
        stack.pop_back();
        for (vertex_t c : g_.dag_succ(w)) {
            if (c == t) return true;
            if (visited.count(c)) continue;
            if (!lab_.subsumes(c, t)) continue;   // prune: c cannot reach t
            visited.insert(c);
            stack.push_back(c);
        }
    }
    return false;
}

std::size_t Dagger::index_size_bytes() const {
    // Estimate only (mirrors FelinePK::index_size_bytes's caveats: no accounting for
    // unordered_map's internal per-node overhead). Covers the label store, the
    // union-find, and this façade's own DAGGER-local bookkeeping -- the edge
    // multiplicity map and the per-rep SCC-size map -- since both are genuinely part
    // of the resident index footprint, not scratch state.
    std::size_t bytes = lab_.size_bytes() + r_.size_bytes();
    bytes += mult_.size() * (sizeof(uint64_t) + sizeof(int)) + mult_.bucket_count() * sizeof(void*);
    bytes += scc_size_.size() * (sizeof(vertex_t) + sizeof(uint32_t)) + scc_size_.bucket_count() * sizeof(void*);
    return bytes;
}

} // namespace reachability::dynamic
