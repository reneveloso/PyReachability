#include "reachability/dynamic/dagger_labels.hpp"

#include <algorithm>
#include <limits>
#include <random>
#include <unordered_set>

namespace reachability::dynamic {

bool DaggerLabels::subsumes(vertex_t s, vertex_t t) const {
    if (s == t) return true;                    // reflexive, regardless of labeling
    if (!has(s) || !has(t)) return false;        // guard: unlabeled reps never subsume
    const auto& ls = lab_.at(s);
    const auto& lt = lab_.at(t);
    for (int i = 0; i < k_; ++i) {
        if (ls[i] > lt[i]) return false;              // b_s > b_t: fails on dim i
        if (lt[k_ + i] > ls[k_ + i]) return false;     // e_t > e_s: fails on dim i
    }
    return true;
}

namespace {

// One post-order DFS frame: the rep, its rep-only out-neighbours (already ordered for
// this pass), and how far the traversal has gotten through that list.
struct Frame {
    vertex_t v;
    std::vector<vertex_t> children;
    std::size_t idx = 0;
};

} // namespace

void DaggerLabels::assign_initial(const DynamicGraph& g, const std::vector<vertex_t>& reps,
                                  const std::unordered_map<vertex_t, uint32_t>& scc_size,
                                  uint32_t seed) {
    lab_.clear();
    for (vertex_t r : reps) lab_.emplace(r, std::vector<int64_t>(2 * static_cast<std::size_t>(k_), 0));

    const std::unordered_set<vertex_t> rep_set(reps.begin(), reps.end());

    // dag_succ(r) filtered down to neighbours that are themselves reps in `reps` — the
    // sub-DAG induced by `reps` (paper §4.2 operates on the SCC condensation, i.e. reps).
    auto rep_children = [&](vertex_t r) {
        std::vector<vertex_t> out;
        for (vertex_t c : g.dag_succ(r))
            if (rep_set.count(c)) out.push_back(c);
        std::sort(out.begin(), out.end());   // deterministic baseline; shuffled below for i>0
        return out;
    };

    // Sub-DAG roots: reps with no rep-predecessor within `reps`.
    std::vector<vertex_t> roots;
    for (vertex_t r : reps) {
        bool has_rep_pred = false;
        for (vertex_t p : g.dag_pred(r))
            if (rep_set.count(p)) { has_rep_pred = true; break; }
        if (!has_rep_pred) roots.push_back(r);
    }
    std::sort(roots.begin(), roots.end());

    for (int i = 0; i < k_; ++i) {
        std::mt19937 rng(seed + static_cast<uint32_t>(i));
        std::vector<vertex_t> pass_roots = roots;
        if (i > 0) std::shuffle(pass_roots.begin(), pass_roots.end(), rng);

        std::unordered_set<vertex_t> visited;   // post-visited (label finalized) this pass
        std::vector<Frame> stack;
        int64_t ctr = 0;

        for (vertex_t root : pass_roots) {
            if (visited.count(root)) continue;

            std::vector<vertex_t> ch = rep_children(root);
            if (i > 0) std::shuffle(ch.begin(), ch.end(), rng);
            stack.push_back(Frame{root, std::move(ch), 0});

            while (!stack.empty()) {
                // Index, not reference: the push_back below may reallocate `stack`.
                std::size_t topi = stack.size() - 1;
                if (stack[topi].idx < stack[topi].children.size()) {
                    vertex_t c = stack[topi].children[stack[topi].idx++];
                    if (!visited.count(c)) {
                        std::vector<vertex_t> cch = rep_children(c);
                        if (i > 0) std::shuffle(cch.begin(), cch.end(), rng);
                        stack.push_back(Frame{c, std::move(cch), 0});
                    }
                    continue;   // re-fetch topi fresh next iteration
                }

                // All children finalized (DAG: no back edges) — post-visit `r`.
                vertex_t r = stack[topi].v;
                const std::vector<vertex_t>& children = stack[topi].children;
                std::vector<int64_t>& row = lab_.at(r);

                if (children.empty()) {
                    row[i] = ctr;                              // b: counter before increment
                } else {
                    int64_t mn = std::numeric_limits<int64_t>::max();
                    for (vertex_t c : children) mn = std::min(mn, lab_.at(c)[i]);
                    row[i] = mn;
                }

                ctr += static_cast<int64_t>(scc_size.at(r));   // modified min-post (paper §4.2)

                int64_t mx = ctr;
                for (vertex_t c : children) mx = std::max(mx, lab_.at(c)[k_ + i] + 1);
                row[k_ + i] = mx;

                visited.insert(r);
                stack.pop_back();
            }
        }
    }
}

std::size_t DaggerLabels::size_bytes() const {
    // Estimate only: per-entry key bytes, the label vector's element bytes, and one
    // bucket pointer per bucket-array slot. Does not model unordered_map/vector's
    // internal per-node allocation overhead (control block, next-pointer, capacity
    // slack), which libstdc++/libc++ add on top of this (cf. Representative::size_bytes).
    std::size_t bytes = lab_.bucket_count() * sizeof(void*);
    for (const auto& [r, row] : lab_)
        bytes += sizeof(vertex_t) + row.size() * sizeof(int64_t);
    return bytes;
}

} // namespace reachability::dynamic
