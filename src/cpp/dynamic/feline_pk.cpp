#include "reachability/dynamic/feline_pk.hpp"

#include "reachability/dynamic/query.hpp"
#include "reachability/dynamic/scc.hpp"

#include <algorithm>
#include <cassert>
#include <unordered_set>
#include <utility>
#include <vector>

namespace {
using namespace reachability::dynamic;

enum class Coord { X, Y };

static inline int64_t coord(const DynIndex& idx, Coord c, vertex_t r) {
    return c == Coord::X ? idx.x(r) : idx.y(r);
}

// Naive δ on coordinate `c`, per the thesis's original reorder scheme (no bidirectional
// closure). Two flavors, selected by `follow_pred`:
//   - Sig_B (follow_pred = true): {a} ∪ ancestors of `a` (via dag_pred) whose coord on
//     `c` is > lo. DFS from `start` = a, recursing into a predecessor p only if
//     coord(p) > lo.
//   - Sig_F (follow_pred = false): {b} ∪ descendants of `b` (via dag_succ) whose coord
//     on `c` is < hi. DFS from `start` = b, recursing into a successor s only if
//     coord(s) < hi.
// Explicit stack, no recursion; visited set dedupes.
//
// `out` is an out-parameter, and the visited/stack scratch is reused between calls, so a
// reorder does not allocate: this runs twice per violated axis on every edge insertion,
// and constructing a hash set each time cost more than the traversals themselves on the
// short bands that dominate. Reuse is safe because the traversal never nests — it
// returns before its caller touches the buffers again — and thread_local keeps
// concurrent FelinePK instances from sharing them.
static void collect_in_band(const DynamicGraph& g, const DynIndex& idx,
                            Coord c, vertex_t start, int64_t lo,
                            int64_t hi, bool follow_pred, std::vector<vertex_t>& out) {
    std::unordered_set<vertex_t> visited;   // per call: see the note above
    thread_local std::vector<vertex_t> stk;
    stk.clear();
    out.clear();

    visited.insert(start);
    stk.push_back(start);
    while (!stk.empty()) {
        vertex_t w = stk.back(); stk.pop_back();
        out.push_back(w);
        if (follow_pred) {
            for (vertex_t p : g.dag_pred(w))
                if (coord(idx, c, p) > lo && visited.insert(p).second) stk.push_back(p);
        } else {
            for (vertex_t s : g.dag_succ(w))
                if (coord(idx, c, s) < hi && visited.insert(s).second) stk.push_back(s);
        }
    }
}

// Structured merge rank on coordinate `c`: every Sig_B vertex ranks below every Sig_F
// vertex; within each group, ascending by current coord(idx, c, ·). Combined with
// DynIndex::permute (which reassigns δ to the sorted list of its OWN old slots on `c`,
// in this rank order), this sends δ_in = Sig_B to the lowest slots and δ_out = Sig_F to
// the highest slots, each preserving its members' relative old-coordinate order. That
// structure is what makes the naive (non-closure) δ safe: every δ_in vertex's slot only
// decreases and every δ_out vertex's slot only increases, so an edge from a δ_in vertex
// to a vertex OUTSIDE δ (which keeps its old slot, inside or above the band) can't be
// inverted, and symmetrically for δ_out -> outside edges.
static std::vector<uint32_t> merge_rank(const DynIndex& idx, Coord c,
                                        const std::vector<vertex_t>& delta,
                                        const std::unordered_set<vertex_t>& sigB) {
    std::vector<uint32_t> order(delta.size());
    for (uint32_t i = 0; i < delta.size(); ++i) order[i] = i;
    std::sort(order.begin(), order.end(), [&](uint32_t p, uint32_t q) {
        bool fp = !sigB.count(delta[p]); // false (0) = Sig_B, true (1) = Sig_F
        bool fq = !sigB.count(delta[q]);
        if (fp != fq) return fp < fq;
        return coord(idx, c, delta[p]) < coord(idx, c, delta[q]);
    });
    std::vector<uint32_t> rank(delta.size());
    for (uint32_t k = 0; k < order.size(); ++k) rank[order[k]] = k;
    return rank;
}

} // namespace

namespace reachability::dynamic {

// Rank of each `delta[i]` by its OWN current position on coordinate `c`, ascending.
// Feeding this back as the "new" rank for that axis into DynIndex::permute is a
// no-op: permute reassigns delta to the sorted list of its own old slots on that
// axis, in this exact order, which reproduces each vertex's original position.
static std::vector<uint32_t> identity_rank(const DynIndex& idx, Coord c,
                                           const std::vector<vertex_t>& delta) {
    std::vector<uint32_t> order(delta.size());
    for (uint32_t i = 0; i < delta.size(); ++i) order[i] = i;
    std::sort(order.begin(), order.end(), [&](uint32_t p, uint32_t q) {
        return coord(idx, c, delta[p]) < coord(idx, c, delta[q]);
    });
    std::vector<uint32_t> rank(delta.size());
    for (uint32_t k = 0; k < order.size(); ++k) rank[order[k]] = k;
    return rank;
}

// Builds δ and reorders it. Precondition: a = r(u), b = r(v), a != b, edge does not
// create a cycle (b does not reach a). Adds (a,b) to E_DAG and permutes δ in X and Y.
//
// Thesis-faithful reorder: for each violated axis, δ is the NAIVE union of δ_in =
// Sig_B = {a} ∪ ancestors-of-a in the (coord(b), coord(a)] band and δ_out = Sig_F =
// {b} ∪ descendants-of-b in the [coord(b), coord(a)) band — no bidirectional closure.
// The merge-rank sends every δ_in vertex to the lowest slots of the band and every
// δ_out vertex to the highest, each group preserving its members' old relative order
// (see merge_rank's comment for why this makes the naive δ safe).
//
// X and Y are reordered in two INDEPENDENT phases, each with its own δ filtered on
// a single coordinate. Combining both coordinates into one shared δ (filtered by
// "x(w) > x(b) || y(w) > y(b)") and permuting X and Y together from that shared δ is
// unsound: a vertex can enter δ solely because it violates Y while its X position is
// unrelated to the fix, yet DynIndex::permute() would still reuse its X slot as part
// of the shared pool — corrupting X order for an unrelated live edge whose endpoint
// happens to sit inside that slot range (confirmed by a random-DAG stress test: with
// edge (11,7) where x(11)<x(7) already (x_bad=false) but y(11)>y(7) (y_bad=true), a
// combined δ still moved vertex 8 to a smaller X slot than vertex 5, breaking the
// live edge 5->8 on X even though X was never violated). Splitting into two
// single-axis phases — each leaving the other axis untouched via identity_rank() —
// keeps every δ within the classical bounded ancestor/descendant band per axis.
static void reorder_axis(DynamicGraph& g, DynIndex& idx, Coord c, vertex_t a, vertex_t b) {
    int64_t lo = coord(idx, c, b), hi = coord(idx, c, a);
    // Distinct buffers: the second traversal must not clobber the first one's result.
    thread_local std::vector<vertex_t> sig_b, sig_f, delta;
    std::unordered_set<vertex_t> sigB_membership;   // per call
    collect_in_band(g, idx, c, a, lo, hi, /*follow_pred=*/true, sig_b);
    collect_in_band(g, idx, c, b, lo, hi, /*follow_pred=*/false, sig_f);

    sigB_membership.insert(sig_b.begin(), sig_b.end());
    delta = sig_b;
    for (vertex_t w : sig_f)
        if (!sigB_membership.count(w)) delta.push_back(w); // dedupe: keep as Sig_B if overlap

    XYOrdering sub;
    if (c == Coord::X) {
        sub.x_rank = merge_rank(idx, Coord::X, delta, sigB_membership);
        sub.y_rank = identity_rank(idx, Coord::Y, delta); // leave Y untouched
    } else {
        sub.y_rank = merge_rank(idx, Coord::Y, delta, sigB_membership);
        sub.x_rank = identity_rank(idx, Coord::X, delta); // leave X untouched
    }
    idx.permute(delta, sub);
}

// Reorder for an edge a->b that ALREADY exists in E_DAG. Reorders each axis where
// the edge violates the current order (x(a) > x(b) or y(a) > y(b)); leaves a
// satisfied axis untouched. Does NOT add the edge — the caller guarantees it exists.
static void reorder_for_edge(DynamicGraph& g, DynIndex& idx, vertex_t a, vertex_t b) {
    bool x_bad = idx.x(a) > idx.x(b);
    bool y_bad = idx.y(a) > idx.y(b);
    if (x_bad) reorder_axis(g, idx, Coord::X, a, b);
    if (y_bad) reorder_axis(g, idx, Coord::Y, a, b);
}

// Multiplicity accessors. All three encode the same convention in one place: an E_DAG
// edge that is absent from mult_ is backed by exactly one E edge. Nothing else may read
// or write mult_ directly.
int FelinePK::mult_of(uint64_t k) const {
    auto it = mult_.find(k);
    return it == mult_.end() ? 1 : it->second;
}

void FelinePK::bump_mult(vertex_t a, vertex_t b) {
    const uint64_t k = key(a, b);
    auto it = mult_.find(k);
    if (it == mult_.end()) mult_.emplace(k, 2);   // was the implied one
    else ++it->second;
}

bool FelinePK::drop_mult(vertex_t a, vertex_t b) {
    const uint64_t k = key(a, b);
    auto it = mult_.find(k);
    if (it == mult_.end()) return false;          // was the implied one: nothing left
    if (--it->second <= 1) mult_.erase(it);       // back to the implied one
    return true;
}

// Adds the DAG edge and repairs the order. Returns whether the edge was CREATED, which
// the caller needs in order to tell a first backing E edge from an additional one.
// A reorder is only needed on an axis where the new edge violates the current order,
// i.e., x(a) > x(b) or y(a) > y(b); if both already hold, reorder_for_edge is a no-op.
static bool reorder_acyclic(DynamicGraph& g, DynIndex& idx, vertex_t a, vertex_t b) {
    const bool created = g.dag_add_edge(a, b);
    reorder_for_edge(g, idx, a, b);
    return created;
}

void FelinePK::insert_vertex(vertex_t v) {
    // Re-inserting must be a no-op: make_set would pull v out of its component, and
    // append_isolated would move its coordinates past those of its successors.
    if (r_.contains(v)) return;
    // Alg. 7: add to V, r(v) = v, append end of X / front of Y.
    g_.add_vertex(v);
    g_.dag_add_vertex(v);
    r_.make_set(v);
    idx_.append_isolated(v);
}

void FelinePK::remove_vertex(vertex_t v) {
    if (!r_.contains(v)) return;
    // Take the incident edges down first, through remove_edge, so that components split and
    // E_DAG shrinks as they would for a caller removing them one by one. Snapshots: each call
    // edits the very sets being walked. The second is taken after the first loop, so a
    // self-loop is not visited twice.
    const std::vector<vertex_t> out(g_.succ(v).begin(), g_.succ(v).end());
    for (vertex_t w : out) remove_edge(v, w);
    const std::vector<vertex_t> in(g_.pred(v).begin(), g_.pred(v).end());
    for (vertex_t w : in) remove_edge(w, v);

    // Alg. 8: reverse of Alg. 7, which needs v isolated in E and its own representative.
    // v is isolated, so any forest edge it once carried already lost its backing through
    // remove_edge, which invalidated below it — erase_node only has to close the hole v
    // leaves in the forest so later subtree walks still reach whatever hangs under it.
    pc_.erase_node(v);
    idx_.remove(v);
    r_.erase(v);
    g_.dag_remove_vertex(v);
    g_.remove_vertex(v);
}

bool FelinePK::reachable(vertex_t u, vertex_t v) {
    if (!r_.contains(u) || !r_.contains(v)) return false;
    vertex_t a = r_.find(u), b = r_.find(v);
    if (a == b) return true; // same SCC
    return dyn_reachable(g_, idx_, a, b, &pc_);
}

void FelinePK::relabel_positive_cut() {
    pc_.label_all(g_);      // labels representatives only, so no absorbed member has one
    absorbed_.clear();
}

bool FelinePK::hangs_from(vertex_t m, vertex_t a) {
    // The recorded parent is compared through find(), because a fold may have absorbed it
    // since the labelling was built.
    vertex_t tp;
    return pc_.tree_parent(m, tp) && r_.contains(tp) && r_.find(tp) == a;
}

void FelinePK::insert_edge(vertex_t u, vertex_t v) {
    // Endpoints are auto-created if absent, so edges are self-bootstrapping.
    if (!r_.contains(u)) insert_vertex(u);
    if (!r_.contains(v)) insert_vertex(v);
    // E is a simple digraph: re-inserting an edge that is already there is a no-op, and
    // must stay one. Without this guard mult_ would be bumped twice for a single E edge,
    // and the E_DAG edge could never be drained back to zero by remove_edge.
    if (g_.has_edge(u, v)) return;
    g_.add_edge(u, v);
    vertex_t a = r_.find(u), b = r_.find(v);
    if (a == b) return; // internal SCC edge: no E_DAG edge, so nothing to count

    // Does adding a->b close a cycle? Only if b already reaches a in E_DAG.
    std::vector<vertex_t> v_cycles = reduced_rectangle(g_, idx_, b, a);
    if (v_cycles.empty()) {
        // SCC unchanged. A newly created E_DAG edge is backed by exactly this one E edge,
        // which the "absent means one" convention records by storing nothing at all.
        if (!reorder_acyclic(g_, idx_, a, b)) bump_mult(a, b);
    } else {
        // The new edge closes a cycle, so a and b end up in one component and (u,v)
        // becomes internal — it never backs an E_DAG edge. fold_cycle transfers the
        // counts of the edges the fold collapses.
        fold_cycle(u, v, v_cycles);      // SCC changed
    }
}

void FelinePK::fold_cycle(vertex_t u, vertex_t v, const std::vector<vertex_t>& v_cycles) {
    // Elect representative r' deterministically: r(v).
    vertex_t rprime = r_.find(v);

    std::unordered_set<vertex_t> cyc(v_cycles.begin(), v_cycles.end());
    cyc.insert(r_.find(u)); // ensure both endpoints' reps are in the folded set
    cyc.insert(r_.find(v));

    // I = DAG predecessors of the set outside it; O = DAG successors outside it.
    std::unordered_set<vertex_t> I, O;
    for (vertex_t c : cyc) {
        for (vertex_t p : g_.dag_pred(c)) if (!cyc.count(p)) I.insert(p);
        for (vertex_t s : g_.dag_succ(c)) if (!cyc.count(s)) O.insert(s);
    }
    // SCC-convexity invariant: I and O must be disjoint, or the contracted DAG
    // (I -> r' -> O) would contain a cycle and break build_suborder's DAG assumption.
    for (vertex_t x : I) assert(!O.count(x) && "fold_cycle: I and O overlap => broken reachable=>dominates invariant");

    // Remove all DAG edges touching folded reps. Collect edges first to avoid
    // mutating while iterating.
    std::vector<std::pair<vertex_t, vertex_t>> to_remove;
    for (vertex_t c : cyc) {
        for (vertex_t s : g_.dag_succ(c)) to_remove.push_back({c, s});
        for (vertex_t p : g_.dag_pred(c)) to_remove.push_back({p, c});
    }

    // Transfer the multiplicities of the collapsing edges onto the edges that replace
    // them. An edge with BOTH endpoints in the fold becomes internal and its count is
    // dropped; otherwise the folded endpoint is rewritten to r'. Counts are SUMMED,
    // because two distinct E_DAG edges can collapse onto the same (r', s) or (p, r').
    // `to_remove` lists an edge internal to `cyc` twice (once via succ, once via pred),
    // so the packed key is deduped first — counting it twice would inflate the sum.
    std::unordered_map<uint64_t, int> folded;
    std::unordered_set<uint64_t> seen;
    for (auto [a, b] : to_remove) {
        uint64_t k = key(a, b);
        if (!seen.insert(k).second) continue;
        const int m = mult_of(k);                    // absent means one, not zero
        mult_.erase(k);
        const bool a_in = cyc.count(a) != 0, b_in = cyc.count(b) != 0;
        if (a_in && b_in) continue;                  // now internal to the component
        if (a_in) folded[key(rprime, b)] += m;
        else      folded[key(a, rprime)] += m;
    }
    // Store only what the convention cannot imply: a surviving count of one is the
    // default, so writing it would put back exactly the entries this representation
    // exists to avoid. Every key here was erased above, so assignment is safe.
    for (const auto& kv : folded)
        if (kv.second > 1) mult_[kv.first] = kv.second;

    for (auto [a, b] : to_remove) g_.dag_remove_edge(a, b);

    // Union r: all folded reps map to r'.
    std::vector<vertex_t> members(cyc.begin(), cyc.end());
    r_.unite(members, rprime);

    // Remove folded reps (except r') from the DAG vertex set. r' stays; the folded
    // members are absorbed via union-find (r.find() maps them to r').
    for (vertex_t c : cyc) {
        if (c == rprime) continue;
        g_.dag_remove_vertex(c);
    }
    g_.dag_add_vertex(rprime);

    // No claim of the positive cut turns false here, but the absorbed members stay in its
    // forest, and a forest edge that entered one of them now stands for an E_DAG edge into
    // r'. Remember those members, so that remove_edge can find every forest edge behind the
    // E_DAG edge it drops. One whose parent is inside the component needs no record: only a
    // split can falsify that edge, and a split drops the labels of all members.
    std::vector<vertex_t> entered;
    for (vertex_t c : cyc) {
        auto it = absorbed_.find(c);
        if (it != absorbed_.end()) {
            if (it->second.size() > entered.size()) entered.swap(it->second);
            entered.insert(entered.end(), it->second.begin(), it->second.end());
            absorbed_.erase(it);
        }
        if (c != rprime) entered.push_back(c);
    }
    entered.erase(std::remove_if(entered.begin(), entered.end(), [&](vertex_t m) {
        vertex_t tp;
        return !pc_.tree_parent(m, tp) || hangs_from(m, rprime);
    }), entered.end());
    if (!entered.empty()) absorbed_[rprime] = std::move(entered);

    // Rewire E_DAG: I -> r' and r' -> O (skip self-loops).
    for (vertex_t p : I) if (p != rprime) g_.dag_add_edge(p, rprime);
    for (vertex_t s : O) if (s != rprime) g_.dag_add_edge(rprime, s);

    // Localized SCC-fold reposition (Alg. 10 lines 21-22): move r' locally instead
    // of rebuilding the whole index.
    //
    // Folded members leave the DAG but KEEP their coordinates. This is REQUIRED for
    // correctness, not just performance: if an edge removal later splits this component,
    // split_component re-elects representatives from these members and never assigns them
    // a fresh coordinate — erasing them here would make edge removal throw from inside a
    // reorder. Their coordinates are inert while they are not representatives (queries map
    // through r_.find() first; reorders only walk E_DAG neighbours, always representatives).

    // Reposition r' so every incident E_DAG edge is satisfied, reusing the
    // thesis-faithful acyclic reorder (reorder_for_edge) on the already-present
    // I -> r' and r' -> O edges. Snapshot I and O into local vectors so the
    // permute() calls (which never touch the edge sets) can't disturb iteration.
    std::vector<vertex_t> preds, succs;
    for (vertex_t p : I) if (p != rprime) preds.push_back(p);
    for (vertex_t s : O) if (s != rprime) succs.push_back(s);

    auto all_satisfied = [&]() {
        for (vertex_t p : preds)
            if (!(idx_.x(p) < idx_.x(rprime) && idx_.y(p) < idx_.y(rprime))) return false;
        for (vertex_t s : succs)
            if (!(idx_.x(rprime) < idx_.x(s) && idx_.y(rprime) < idx_.y(s))) return false;
        return true;
    };

    // A single pred-then-succ pass may leave a residual violation in rare
    // interleavings; repeat until r' has no violated incident edge (safety cap).
    const int kMaxPasses = 8;
    int pass = 0;
    for (; pass < kMaxPasses && !all_satisfied(); ++pass) {
        for (vertex_t p : preds) reorder_for_edge(g_, idx_, p, rprime);
        for (vertex_t s : succs) reorder_for_edge(g_, idx_, rprime, s);
    }
    assert(all_satisfied() && "fold_cycle: r' reposition hit safety cap without satisfying all incident edges");
}

// Re-establish the E_DAG edge for an existing E edge (u,v) whose endpoints'
// representatives may have just changed. No cycle test is needed: the caller has just
// run Tarjan, so a re-inserted edge can never close a cycle. Reorders only the axes the
// edge actually violates; if it violates none, this is a no-op.
void FelinePK::reinsert_dag_edge(vertex_t u, vertex_t v) {
    vertex_t a = r_.find(u), b = r_.find(v);
    if (a == b) return;   // internal to a component: it has no DAG edge
    // The caller guarantees each distinct E edge arrives here once, so a DAG edge that
    // already exists is being backed by an additional one.
    if (!g_.dag_add_edge(a, b)) bump_mult(a, b);
    reorder_for_edge(g_, idx_, a, b);
}

void FelinePK::split_component(vertex_t old_rep, vertex_t u, vertex_t v) {
    // Collect the component's members. Enumerating by scanning the digraph is O(|V|);
    // union-find alone cannot list a set's members. Revisit if profiling shows it dominates.
    std::vector<vertex_t> C;
    for (const auto& kv : g_.out_all()) {
        vertex_t w = kv.first;
        if (r_.contains(w) && r_.find(w) == old_rep) C.push_back(w);
    }
    const std::unordered_set<vertex_t> C_set(C.begin(), C.end());

    // Does u still reach v without leaving the component? If so, nothing changed.
    if (reachable_within(g_, C_set, u, v)) return;

    // The component broke apart, so this is the second — and more dangerous — of the two
    // events that can invalidate the positive cut's (P): a split REMOVES reachability.
    // Every member is invalidated together with everything below it in the forest, and it
    // has to be every member, not just old_rep. Two distinct hazards need that:
    //   - a representative re-elected from a former member would otherwise resume with a
    //     stale window, exactly as it resumes with its old X/Y coordinate;
    //   - a claim between two nodes OUTSIDE the component breaks when its tree path ran
    //     THROUGH a member — and that member need not be old_rep, so invalidating only
    //     old_rep's subtree would leave the claim standing and wrong.
    // It costs nothing asymptotically: collecting C above is already O(|V|).
    for (vertex_t w : C) pc_.invalidate_subtree(w);
    absorbed_.erase(old_rep);   // none of them is labelled any more

    // Disconnect the old representative from the DAG.
    std::vector<std::pair<vertex_t, vertex_t>> to_remove;
    for (vertex_t s : g_.dag_succ(old_rep)) to_remove.push_back({old_rep, s});
    for (vertex_t p : g_.dag_pred(old_rep)) to_remove.push_back({p, old_rep});
    // Every E_DAG edge touching the component is about to be rebuilt against the new
    // representatives, so its old count is stale. Erasing exactly these keys is O(degree)
    // — scanning mult_ for entries mentioning old_rep would not be.
    for (const auto& e : to_remove) mult_.erase(key(e.first, e.second));
    for (const auto& e : to_remove) g_.dag_remove_edge(e.first, e.second);
    g_.dag_remove_vertex(old_rep);

    // Re-partition the component and elect a representative per partition.
    std::vector<std::vector<vertex_t>> parts = tarjan_within(g_, C);
    r_.repartition(parts);
    for (const auto& p : parts) g_.dag_add_vertex(r_.find(p[0]));

    // split_component REQUIRES that folded members kept their coordinates (see fold_cycle):
    // a re-elected representative is never append_isolated'd, so its coordinate must already
    // exist or the reorders below would throw from inside DynIndex.
    for (const auto& p : parts) assert(idx_.has(r_.find(p[0])) && "re-elected representative lost its coordinate");

    // Re-insert every E edge touching the component, in both directions. Members kept
    // their coordinates, so a re-elected representative resumes near its old position
    // and most of these re-insertions need no reorder at all.
    // A single pass suffices here — unlike fold_cycle's fixpoint loop — because each
    // reinsert_dag_edge call adds exactly one edge to an otherwise index-consistent DAG,
    // which is precisely reorder_for_edge's proven single-edge contract; fold_cycle instead
    // adds many edges before any reorder runs, so one pass there is not guaranteed enough.
    // An E edge whose two endpoints land in DIFFERENT partitions is discovered twice —
    // once as a successor of its tail, once as a predecessor of its head — so the packed
    // key is deduped. Without this each such edge would be counted twice in mult_, and
    // the E_DAG edge would survive a removal that should have dropped it.
    std::unordered_set<uint64_t> seen_e;
    for (vertex_t w : C) {
        for (vertex_t k : g_.succ(w)) if (seen_e.insert(key(w, k)).second) reinsert_dag_edge(w, k);
        for (vertex_t p : g_.pred(w)) if (seen_e.insert(key(p, w)).second) reinsert_dag_edge(p, w);
    }
}

void FelinePK::remove_edge(vertex_t u, vertex_t v) {
    if (!g_.has_edge(u, v)) return;   // no-op: the edge is not there
    g_.remove_edge(u, v);
    if (!r_.contains(u) || !r_.contains(v)) return;

    vertex_t a = r_.find(u), b = r_.find(v);
    if (a != b) {
        // Different components: r does not change, and removing an edge can never
        // invalidate a topological order, so the coordinates do not change either.
        // The DAG edge goes only when the last E edge backing it is gone — which the
        // multiplicity counter answers in O(1), with no scan of the digraph.
        if (!drop_mult(a, b)) {
            // Nothing backs the E_DAG edge any more, so it goes. Every forest edge it stood
            // for goes with it, and the claims reaching from above INTO the subtree below
            // lose their tree path — this is one of the only two events that can
            // invalidate (P). Sliding the subtree out of every ancestor's window kills
            // exactly those, at the same cost as dropping it and without discarding the
            // claims inside it, which the removal did not touch. There may be several such
            // forest edges: one into b itself, and one into each member b has absorbed.
            if (hangs_from(b, a)) pc_.detach_and_shift(b);
            auto it = absorbed_.find(b);
            if (it != absorbed_.end()) {
                auto& entered = it->second;
                entered.erase(std::remove_if(entered.begin(), entered.end(), [&](vertex_t m) {
                    vertex_t tp;
                    if (!pc_.tree_parent(m, tp)) return true;   // label dropped meanwhile
                    if (!hangs_from(m, a)) return false;
                    pc_.detach_and_shift(m);
                    return true;
                }), entered.end());
                if (entered.empty()) absorbed_.erase(it);
            }
            g_.dag_remove_edge(a, b);
        }
        return;
    }
    split_component(a, u, v);
}

std::size_t FelinePK::index_size_bytes() const {
    // Estimate only — no exact accounting of unordered_map's internal per-node
    // overhead. The reference implementation has no equivalent method (it was a
    // research tool, not a benchmarked catalog entry); this exists because
    // ReachabilityIndex requires the property and the benchmark harness reads it.
    const std::size_t mult_bytes =
        mult_.size() * (sizeof(uint64_t) + sizeof(int)) + mult_.bucket_count() * sizeof(void*);
    std::size_t absorbed_bytes =
        absorbed_.size() * (sizeof(vertex_t) + sizeof(std::vector<vertex_t>))
        + absorbed_.bucket_count() * sizeof(void*);
    for (const auto& kv : absorbed_) absorbed_bytes += kv.second.capacity() * sizeof(vertex_t);
    return idx_.size_bytes() + r_.size_bytes() + mult_bytes + absorbed_bytes + pc_.size_bytes();
}

} // namespace reachability::dynamic
