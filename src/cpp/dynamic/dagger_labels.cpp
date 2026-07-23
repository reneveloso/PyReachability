#include "reachability/dynamic/dagger_labels.hpp"

#include <algorithm>
#include <deque>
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

void DaggerLabels::enlarge_to_cover(vertex_t s, vertex_t t) {
    if (s == t) return;                          // covering itself is a no-op
    auto& ls = lab_.at(s);
    const auto& lt = lab_.at(t);
    for (int i = 0; i < k_; ++i) {
        ls[i] = std::min(ls[i], lt[i]);                    // b(s,i) = min(b(s,i), b(t,i))
        ls[k_ + i] = std::max(ls[k_ + i], lt[k_ + i] + 1);  // e(s,i) = max(e(s,i), e(t,i)+1)
        note_end(ls[k_ + i]);
    }
}

void DaggerLabels::propagate_up(const DynamicGraph& g, vertex_t s) {
    // Every `e`-coordinate this function writes goes through enlarge_to_cover below,
    // which already funnels through note_end -- so max_end_ tracks this climb's growth
    // for free, with no separate bookkeeping needed here.
    //
    // Simple convergent version (paper §5.1.2 "Label Maintenance"): once s's label has
    // grown, walk its ancestors and re-enlarge any parent that no longer subsumes one
    // of its DAG-successors. Growing a parent can in turn break subsumption between
    // that parent and *its* parents, so a changed parent's own predecessors are pushed
    // back onto the work queue. This terminates because b/e coordinates only ever grow
    // (enlarge_to_cover is a pointwise min/max) and are bounded by the counter range
    // fixed by assign_initial, so no branch can be re-enlarged forever; once a parent
    // already subsumes all its children the branch stops climbing.
    //
    // The paper (and DGRAIL's propagateUp/propagateUpStart/propagateUpEnd/pQueueProcess)
    // instead drive this with a priority queue keyed on each ancestor's pre-update end
    // value (processed per dimension), so a parent is popped — and thus finalized in one
    // shot — only after every one of its already-queued children has been finalized
    // first. That avoids the redundant re-enlargements this simple worklist can perform
    // when several of a node's children are queued independently; it is a performance
    // optimization only, not a correctness requirement, and is not implemented here.
    std::deque<vertex_t> work(g.dag_pred(s).begin(), g.dag_pred(s).end());
    std::unordered_set<vertex_t> queued(work.begin(), work.end());

    while (!work.empty()) {
        vertex_t p = work.front();
        work.pop_front();
        queued.erase(p);
        if (!has(p)) continue;   // defensive: unlabeled rep, nothing to enlarge

        bool changed = false;
        for (vertex_t c : g.dag_succ(p)) {
            if (!has(c) || subsumes(p, c)) continue;   // already covers c: this edge is fine
            enlarge_to_cover(p, c);
            changed = true;
        }
        if (!changed) continue;   // p already subsumed every child: stop climbing this branch

        for (vertex_t gp : g.dag_pred(p)) {
            if (queued.insert(gp).second) work.push_back(gp);
        }
    }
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
    // The real `e`-coordinate writes -- and thus max_end_'s bookkeeping -- happen
    // inside post_order_assign below, via its own note_end call.
    post_order_assign(g, reps, scc_size, seed, std::vector<int64_t>(static_cast<std::size_t>(k_), 0));
}

void DaggerLabels::relabel_split(const DynamicGraph& g, const std::vector<int64_t>& parent_start,
                                 const std::vector<vertex_t>& clist,
                                 const std::unordered_map<vertex_t, uint32_t>& scc_size,
                                 uint32_t seed) {
    // Reset (or create) an entry for every rep being relabelled; anything outside
    // `clist` is left completely untouched. The reset writes 0s, which can only ever
    // be <= max_end_'s current value, so it does not need its own note_end call --
    // the REAL end values post_order_assign computes below are what get tracked.
    for (vertex_t r : clist) lab_[r] = std::vector<int64_t>(2 * static_cast<std::size_t>(k_), 0);
    post_order_assign(g, clist, scc_size, seed, parent_start);
}

void DaggerLabels::add_singleton(vertex_t r, const std::vector<vertex_t>& out_reps,
                                 const std::unordered_map<vertex_t, uint32_t>& /*scc_size*/,
                                 int64_t global_end) {
    // scc_size is accepted for interface symmetry with the other label-mutating
    // operations (and possible future use by the caller's own bookkeeping); a size-1
    // SCC's label formula (paper §5.3) does not itself depend on the size.
    std::vector<int64_t> row(2 * static_cast<std::size_t>(k_), 0);
    if (out_reps.empty()) {
        for (int i = 0; i < k_; ++i) {
            row[i] = global_end;
            row[k_ + i] = global_end + 1;
            note_end(row[k_ + i]);
        }
    } else {
        for (int i = 0; i < k_; ++i) {
            int64_t mn = std::numeric_limits<int64_t>::max();
            int64_t mx = std::numeric_limits<int64_t>::min();
            for (vertex_t c : out_reps) {
                mn = std::min(mn, lab_.at(c)[i]);
                mx = std::max(mx, lab_.at(c)[k_ + i] + 1);
            }
            row[i] = mn;
            row[k_ + i] = mx;
            note_end(row[k_ + i]);
        }
    }
    lab_[r] = std::move(row);
}

void DaggerLabels::set_label_from(vertex_t dst, vertex_t src) {
    const auto& copied = (lab_[dst] = lab_.at(src));   // copy; creates dst's entry if it
                                                        // didn't already have one
    // Defense in depth: src's ends were already folded into max_end_ when THEY were
    // originally written, so this is logically redundant today -- but it keeps this
    // method self-sufficient against future changes to how/when src's label got here,
    // per the "no end-write path can miss updating max_end_" invariant.
    for (int i = 0; i < k_; ++i) note_end(copied[k_ + i]);
}

void DaggerLabels::erase(vertex_t r) {
    lab_.erase(r);
}

void DaggerLabels::post_order_assign(const DynamicGraph& g, const std::vector<vertex_t>& reps,
                                     const std::unordered_map<vertex_t, uint32_t>& scc_size,
                                     uint32_t seed, const std::vector<int64_t>& start_ctr) {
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
        int64_t ctr = start_ctr[i];   // 0 for assign_initial, parent's start for relabel_split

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
                note_end(mx);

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
