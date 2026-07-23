#include "reachability/dynamic/dagger.hpp"

#include "reachability/dynamic/scc.hpp"

#include <algorithm>
#include <unordered_map>
#include <unordered_set>
#include <utility>

namespace reachability::dynamic {

namespace {

// Every rep genuinely on some real E_DAG path t -> ... -> s (paper §5.1, the set that
// merges under Remark 1): a forward DFS from `t` over dag_succ, where a child `w` is
// only explored if `subsumes(w, s)` holds (Property 1's contrapositive: subsumes is a
// NECESSARY condition for w to reach s, so this discards zero true positives) -- but a
// visited node is only kept in the returned set once the DFS actually CONFIRMS, via a
// post-order backtrack, that it (or one of its unpruned descendants) reaches `s`. The
// subsumption test only ever bounds the search; it is never itself the reason a node is
// *included*. That distinction matters: relaxed labels can produce real false positives
// on subsumes(w, s) (see test_dagger.cpp's "pruned DFS overrides a genuine relaxed-label
// false positive" case), and collecting every subsumption-surviving node without this
// confirmation step could smuggle an unrelated rep into the merged SCC -- a genuine
// soundness bug, not just an imprecision, since the merge treats its members as
// unconditionally mutually reachable from then on.
std::vector<vertex_t> collect_merge_set(const DynamicGraph& g, const DaggerLabels& lab,
                                        vertex_t t, vertex_t s) {
    struct Frame {
        vertex_t v;
        std::vector<vertex_t> children;
        std::size_t idx = 0;
        bool reaches_s = false;
    };

    auto make_frame = [&](vertex_t v) {
        Frame f{v, {}, 0, false};
        for (vertex_t c : g.dag_succ(v)) {
            if (c == s) { f.reaches_s = true; continue; }   // found s directly; no need to
                                                              // recurse into s's own successors
            if (!lab.subsumes(c, s)) continue;               // pruned: c provably cannot reach s
            f.children.push_back(c);
        }
        return f;
    };

    std::unordered_map<vertex_t, bool> resolved;   // finalized "does this rep reach s" verdict
    std::unordered_set<vertex_t> on_stack{t};
    std::vector<Frame> stack;
    stack.push_back(make_frame(t));

    while (!stack.empty()) {
        // Index, not reference: the push_back below may reallocate `stack` (same
        // hazard as dagger_labels.cpp's post_order_assign).
        std::size_t topi = stack.size() - 1;
        if (stack[topi].idx < stack[topi].children.size()) {
            vertex_t c = stack[topi].children[stack[topi].idx++];
            if (resolved.count(c)) {
                if (resolved[c]) stack[topi].reaches_s = true;
                continue;
            }
            if (on_stack.count(c)) continue;   // defensive: E_DAG is acyclic pre-merge
            on_stack.insert(c);
            stack.push_back(make_frame(c));
            continue;   // re-fetch topi fresh next iteration
        }

        vertex_t v = stack[topi].v;
        bool rs = stack[topi].reaches_s;
        resolved[v] = rs;
        stack.pop_back();
        on_stack.erase(v);
        if (!stack.empty() && rs) stack.back().reaches_s = true;   // pop_back never reallocates
    }

    std::vector<vertex_t> members{s};
    for (const auto& [w, ok] : resolved) if (ok) members.push_back(w);
    return members;
}

} // namespace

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

void Dagger::insert_edge(vertex_t u, vertex_t v) {
    // Vertices are assumed to already exist (added via build(), or a later
    // insert_vertex()); r_.find() below asserts this in debug builds, matching
    // Representative::find's own contract -- this façade does not yet have
    // insert_vertex (a later task), so there is no "auto-create" bootstrap to offer.
    g_.add_edge(u, v);
    vertex_t s = r_.find(u), t = r_.find(v);
    if (s == t) return;   // internal edge: nothing to the DAG/labels

    if (!reachable(t, s)) {
        // No cycle (Remark 1): (s,t) can be added to E_DAG without violating
        // acyclicity.
        auto& m = mult_[key(s, t)];
        if (m == 0) g_.dag_add_edge(s, t);
        ++m;
        if (!lab_.subsumes(s, t)) {
            lab_.enlarge_to_cover(s, t);
            lab_.propagate_up(g_, s);
        }
        return;
    }

    // Cycle (Remark 1): t already reaches s, so adding (s,t) would close a cycle --
    // every rep genuinely on a real path t -> ... -> s merges into one SCC.
    std::vector<vertex_t> members = collect_merge_set(g_, lab_, t, s);

    // Choose the largest member by scc_size_ as `center` (paper §5.1.1); ties broken by
    // smallest vertex id for determinism (the paper does not specify a tie-break, and
    // relying on unordered_map/unordered_set iteration order would make the outcome
    // implementation-defined).
    vertex_t center = members[0];
    for (vertex_t m : members) {
        uint32_t sz = scc_size_.at(m), csz = scc_size_.at(center);
        if (sz > csz || (sz == csz && m < center)) center = m;
    }

    r_.unite(members, center);

    uint32_t total = 0;
    for (vertex_t m : members) total += scc_size_.at(m);
    for (vertex_t m : members) if (m != center) scc_size_.erase(m);
    scc_size_[center] = total;

    // Rewire E_DAG: every DAG edge that touched a merged member now touches `center`
    // instead, with multiplicities summed across whatever collapsed onto the same
    // redirected pair; an edge whose BOTH ends redirect to `center` (internal to the
    // new SCC, or a self-loop) is dropped -- matching build()'s own convention that
    // mult_/E_DAG only ever track INTER-rep edges. Snapshot every touching edge first
    // (deduped, since an edge between two merged members would otherwise be seen once
    // via its tail's dag_succ and again via its head's dag_pred) so removing/re-adding
    // below never mutates a VertexSet out from under the collection loop.
    std::unordered_set<vertex_t> mset(members.begin(), members.end());
    std::vector<std::pair<vertex_t, vertex_t>> touching;
    {
        std::unordered_set<uint64_t> seen;
        for (vertex_t m : members) {
            for (vertex_t c : g_.dag_succ(m))
                if (seen.insert(key(m, c)).second) touching.emplace_back(m, c);
            for (vertex_t p : g_.dag_pred(m))
                if (seen.insert(key(p, m)).second) touching.emplace_back(p, m);
        }
    }

    std::unordered_map<uint64_t, int> new_mult;
    for (auto& [a, b] : touching) {
        uint64_t old_key = key(a, b);
        int old_m = mult_.count(old_key) ? mult_.at(old_key) : 0;
        g_.dag_remove_edge(a, b);
        mult_.erase(old_key);

        vertex_t na = mset.count(a) ? center : a;
        vertex_t nb = mset.count(b) ? center : b;
        if (na == nb) continue;   // now internal to the merged SCC, or a self-loop: drop
        new_mult[key(na, nb)] += old_m;
    }
    for (auto& [k, m] : new_mult) {
        vertex_t na = static_cast<vertex_t>(k >> 32);
        vertex_t nb = static_cast<vertex_t>(k & 0xffffffffu);
        g_.dag_add_edge(na, nb);
        mult_[k] = m;
    }

    for (vertex_t m : members) if (m != center) g_.dag_remove_vertex(m);
    g_.dag_add_vertex(center);   // idempotent; center was already a DAG vertex

    // Remark 2: L_t already subsumes the whole merged set (every member is, by
    // construction of `members`, reachable from t), so `center` inherits it directly
    // instead of an expensive from-scratch recompute.
    lab_.set_label_from(center, t);
    lab_.propagate_up(g_, center);

    for (vertex_t m : members) if (m != center) lab_.erase(m);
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
