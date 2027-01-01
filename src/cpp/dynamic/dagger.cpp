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

    // (4) build E_DAG + the DAGGER-local multiplicity map from every DISTINCT E edge
    // that now crosses reps (an E edge internal to a folded SCC contributes nothing
    // here). Scanned from the DEDUPED digraph E (g_.out_all()), NOT the raw `edges`
    // input vector: E is a simple digraph (add_edge dedups via VertexSet::insert), so a
    // duplicate raw (u,v) pair is ONE edge in E and must count once toward mult_ --
    // iterating the raw vector directly (as this used to) inflated mult_[key(s,t)] by
    // one per LISTED occurrence, permanently overcounting whenever the caller's input
    // contained a duplicate (a real risk once the Cython layer feeds this from a CSR
    // Graph's possibly-duplicated edge arrays). remove_edge's own decrement then could
    // never fully drain that phantom count back to zero, since a raw edge can only ever
    // be removed once. Two DISTINCT raw edges that both map to the same (s,t) still
    // legitimately sum to 2 here, via two separate out_all() entries.
    for (const auto& [u, succ] : g_.out_all()) {
        for (vertex_t v : succ) {
            vertex_t s = r_.find(u), t = r_.find(v);
            if (s == t) continue;
            g_.dag_add_edge(s, t);      // idempotent: dag_add_edge inserts into a VertexSet
            mult_[key(s, t)]++;
        }
    }

    // (5) k relaxed interval labels over the condensation (paper §4.2). This also
    // establishes lab_'s own max_end() high-water mark (DaggerLabels::assign_initial
    // funnels every written end through its note_end helper) -- the childless-insert
    // floor insert_vertex() reads from directly, with no façade-side mirror to keep in
    // sync.
    std::unordered_set<vertex_t> rep_set;
    for (vertex_t v : vertices) rep_set.insert(r_.find(v));
    std::vector<vertex_t> reps(rep_set.begin(), rep_set.end());
    lab_.assign_initial(g_, reps, scc_size_, seed_);
}

bool Dagger::reachable(vertex_t u, vertex_t v) {
    // Existence guard (mirrors FelinePK::reachable): Representative::find's own
    // contract only ever guards with `assert(contains(v))`, which is compiled OUT
    // in a Release (NDEBUG) build. Without this check, find() on a never-inserted
    // id falls into `parent_[root]`'s operator[], which SILENTLY default-inserts
    // (id, 0) -- aliasing the unknown id onto whatever SCC vertex-id 0 belongs to
    // (an implementation accident, not a real answer) and permanently polluting
    // parent_ with that bogus entry. Returning false here, before any find() call,
    // keeps an unknown id's query answer consistent with FelinePK's and leaves
    // parent_ untouched.
    if (!r_.contains(u) || !r_.contains(v)) return false;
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
    // Missing endpoints are created, as in FelinePK::insert_edge. Without this, find() below
    // would default-construct parent_[u] = 0 in a release build, making u an alias of
    // vertex 0 and its component.
    if (!r_.contains(u)) insert_vertex(u);
    if (!r_.contains(v)) insert_vertex(v);

    // No-op if (u,v) is already in E (mirrors remove_edge's own `if
    // (!g_.has_edge(u,v)) return;` symmetrically). E is a SIMPLE digraph (VertexSet
    // dedups), so mult_[key(s,t)] is only ever meant to count DISTINCT raw (u,v) pairs
    // that resolve to the same rep pair -- re-inserting the SAME already-present pair
    // is not a new contributing edge. Without this guard, a repeated insert_edge(u,v)
    // on an unchanged raw edge still bumped mult_ every call; since a raw edge can only
    // ever be removed ONCE (a second remove_edge(u,v) hits g_.has_edge's own no-op
    // guard and never decrements), that phantom extra multiplicity could never be
    // drained back to zero by any sequence of remove_edge calls -- a permanent
    // reachability leak (found by this task's randomised stress oracle -- see
    // test_dagger_stress.cpp/task-8-report.md -- via exactly this
    // insert_edge(u,v);...;insert_edge(u,v);...;remove_edge(u,v) sequence).
    if (g_.has_edge(u, v)) return;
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

void Dagger::remove_edge(vertex_t u, vertex_t v) {
    if (!g_.has_edge(u, v)) return;   // no-op: the edge is not there
    g_.remove_edge(u, v);
    vertex_t s = r_.find(u), t = r_.find(v);

    if (s != t) {
        // Inter-SCC (paper §5.2.2): (u,v) was one of possibly several E edges
        // contributing to the (s,t) DAG edge's multiplicity -- decrement it, and drop
        // the DAG edge itself only once every contributing E edge is gone. Labels are
        // left untouched: shrinking the DAG can at worst leave a label too wide (a false
        // positive subsumes() the pruned DFS in reachable() still resolves correctly),
        // never too narrow, so Property 1 (no false negative) needs no repair here.
        auto it = mult_.find(key(s, t));
        if (it == mult_.end()) return;   // defensive: matches the invariant (established
                                          // by build(), preserved by insert_edge) that
                                          // every live DAG edge has a mult_ entry
        if (--it->second <= 0) {
            g_.dag_remove_edge(s, t);
            mult_.erase(it);
        }
        return;
    }

    // Intra-SCC: the component may have just split. Collect its members by scanning the
    // digraph -- union-find alone cannot list a set's members (same O(|V|) trade-off as
    // FelinePK::split_component; a per-component member list would make this O(1) but is
    // not implemented until profiling asks for it).
    std::vector<vertex_t> M;
    for (const auto& kv : g_.out_all()) {
        vertex_t w = kv.first;
        if (r_.contains(w) && r_.find(w) == s) M.push_back(w);
    }

    std::vector<std::vector<vertex_t>> partitions = tarjan_within(g_, M);
    if (partitions.size() == 1) return;   // still one SCC: labels/DAG/mult_ untouched

    // Split. Snapshot the old rep's label interval BEFORE any mutation: relabel_split
    // seeds the new reps' counters from parent_start (paper §5.2.2, keeping the split
    // components inside the parent's old coordinate range where possible), and the
    // propagate_up-trigger check below needs the old end to compare against.
    std::vector<int64_t> parent_start(static_cast<std::size_t>(k_));
    std::vector<int64_t> parent_end(static_cast<std::size_t>(k_));
    for (int i = 0; i < k_; ++i) {
        parent_start[i] = lab_.b(s, i);
        parent_end[i] = lab_.e(s, i);
    }

    r_.repartition(partitions);   // each partition re-rooted at its first element
                                   // (postcondition: find(m) == partition[0] for every m)

    scc_size_.erase(s);
    std::vector<vertex_t> new_reps;
    new_reps.reserve(partitions.size());
    for (const auto& part : partitions) {
        vertex_t rep = part[0];
        scc_size_[rep] = static_cast<uint32_t>(part.size());
        new_reps.push_back(rep);
    }

    lab_.erase(s);   // the old rep is no longer a rep of anything (paper §5.2.2)

    // Drop every stale E_DAG edge/mult_ entry that touched the old rep `s` -- the whole
    // component funneled through the single rep `s` before the split (M = {x:
    // find(x)==s} by construction), so these are the only entries that could possibly be
    // wrong now. Snapshot first: dag_remove_edge below would otherwise mutate the
    // VertexSet out from under this loop (same hazard insert_edge's merge rewiring
    // guards against).
    std::vector<vertex_t> old_succ(g_.dag_succ(s).begin(), g_.dag_succ(s).end());
    std::vector<vertex_t> old_pred(g_.dag_pred(s).begin(), g_.dag_pred(s).end());
    for (vertex_t c : old_succ) { g_.dag_remove_edge(s, c); mult_.erase(key(s, c)); }
    for (vertex_t p : old_pred) { g_.dag_remove_edge(p, s); mult_.erase(key(p, s)); }
    g_.dag_remove_vertex(s);

    for (vertex_t rep : new_reps) g_.dag_add_vertex(rep);

    // Rebuild E_DAG among the new reps and between them and the rest, from scratch, by
    // re-scanning every E edge touching M (mirrors build()'s own step 4: an E edge whose
    // two endpoints now resolve to different reps contributes one to that pair's
    // multiplicity). Scanning succ+pred of every member of M finds every such edge
    // exactly once each -- except an edge with BOTH endpoints in M, which succ(tail) and
    // pred(head) would otherwise both report, hence the `seen` dedup (same pattern as
    // insert_edge's merge-rewiring snapshot).
    std::unordered_set<uint64_t> seen;
    std::unordered_map<uint64_t, int> new_mult;
    for (vertex_t x : M) {
        for (vertex_t w : g_.succ(x)) {
            if (!seen.insert(key(x, w)).second) continue;
            vertex_t na = r_.find(x), nb = r_.find(w);
            if (na != nb) new_mult[key(na, nb)]++;
        }
        for (vertex_t p : g_.pred(x)) {
            if (!seen.insert(key(p, x)).second) continue;
            vertex_t na = r_.find(p), nb = r_.find(x);
            if (na != nb) new_mult[key(na, nb)]++;
        }
    }
    for (auto& [nk, cnt] : new_mult) {
        vertex_t na = static_cast<vertex_t>(nk >> 32);
        vertex_t nb = static_cast<vertex_t>(nk & 0xffffffffu);
        g_.dag_add_edge(na, nb);
        mult_[nk] = cnt;
    }

    // Relabel the new reps (paper §5.2.2): a fresh post-order pass over just `new_reps`,
    // seeded from the parent's own old start so the split components keep coordinates
    // inside the parent's old range where possible.
    lab_.relabel_split(g_, parent_start, new_reps, scc_size_, seed_);

    // relabel_split's post-order is restricted to the sub-DAG INDUCED BY new_reps (its
    // own children-lookup filters dag_succ down to clist -- see post_order_assign's
    // rep_children helper) -- so it never looks at a new rep's DAG children that lie
    // OUTSIDE the split: pre-existing successors the E_DAG rebuild above reattached to
    // this rep unchanged, unrelated to what split. Nothing else re-covers those, so a new
    // rep's freshly relabelled interval can end up too narrow for its own real DAG edges
    // (found by this task's own randomised stress oracle -- see
    // test_dagger_stress.cpp/task-8-report.md -- a genuine Property-1 violation, not just
    // the ancestor-propagation gap the loop below alone was written for). Re-cover the
    // real (unfiltered) child set directly, mirroring insert_edge's own
    // enlarge_to_cover pairing.
    for (vertex_t rep : new_reps) {
        for (vertex_t c : g_.dag_succ(rep)) {
            if (!lab_.has(c) || lab_.subsumes(rep, c)) continue;
            lab_.enlarge_to_cover(rep, c);
        }
    }

    // Any new rep whose end now overflows the parent's old interval -- whether from the
    // self-cover growth just above, or purely from relabel_split's own internal-only
    // post-order sum (the propagate_up-on-overflow trigger Task 6 flagged as otherwise
    // unreachable) -- needs its ancestors re-enlarged to keep Property 1 holding all the
    // way up.
    for (vertex_t rep : new_reps) {
        bool exceeds = false;
        for (int i = 0; i < k_; ++i)
            if (lab_.e(rep, i) > parent_end[i]) { exceeds = true; break; }
        if (exceeds) lab_.propagate_up(g_, rep);
    }
}

void Dagger::insert_vertex(vertex_t v) {
    // Re-inserting must be a no-op: r_.make_set below would otherwise silently re-root an
    // existing vertex's union-find entry (make_set unconditionally sets parent_[v]=v),
    // corrupting whatever SCC it used to belong to.
    if (r_.contains(v)) return;
    r_.make_set(v);
    g_.add_vertex(v);
    g_.dag_add_vertex(v);
    scc_size_[v] = 1;

    // Childless new vertex: paper §5.3 places it at the bottom-right of every
    // dimension, past every existing label, so no ancestor needs re-enlarging (nothing
    // points to `v` yet -- edges are added afterwards via insert_edge, which handles
    // its own enlarge_to_cover/propagate_up when that happens). The floor is read
    // straight from lab_.max_end() -- the label store's own high-water mark, updated at
    // every end-write site (assign_initial, enlarge_to_cover/propagate_up,
    // relabel_split, add_singleton, set_label_from) -- instead of a façade-side mirror
    // that would need to be kept in sync with every one of those sites by hand.
    // add_singleton's own write below folds v's freshly-placed end back into
    // lab_.max_end() (via its own note_end call), so the very next insert_vertex()
    // automatically floors past this one -- no separate bump needed here.
    lab_.add_singleton(v, /*out_reps=*/{}, scc_size_, lab_.max_end());
}

void Dagger::remove_vertex(vertex_t v) {
    if (!r_.contains(v)) return;
    // Take the incident edges down first, through remove_edge, so that components split and
    // E_DAG shrinks as they would for a caller removing them one by one. Snapshots: each call
    // edits the very sets being walked. The second is taken after the first loop, so a
    // self-loop is not visited twice.
    const std::vector<vertex_t> out(g_.succ(v).begin(), g_.succ(v).end());
    for (vertex_t w : out) remove_edge(v, w);
    const std::vector<vertex_t> in(g_.pred(v).begin(), g_.pred(v).end());
    for (vertex_t w : in) remove_edge(w, v);

    // v is now isolated in E, so the splits above left it as its own singleton
    // representative, and Representative::erase's "singleton set only" precondition
    // holds. Order mirrors FelinePK::remove_vertex (index/label state torn down before
    // the underlying union-find/graph nodes it was keyed on).
    lab_.erase(v);
    g_.dag_remove_vertex(v);
    r_.erase(v);
    g_.remove_vertex(v);
    scc_size_.erase(v);
    // A genuinely isolated singleton rep has no E_DAG edges (dag_succ/dag_pred were
    // already empty before dag_remove_vertex above), so it can never have contributed a
    // mult_ entry -- nothing to clean up there.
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
