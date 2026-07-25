#include "reachability/dynamic/query.hpp"

#include <algorithm>
#include <cstdint>
#include <unordered_map>

namespace reachability::dynamic {

namespace {

// Reusable per-thread membership set for the traversals below.
//
// Both routines sit on hot paths — dyn_reachable runs once per query, reduced_rectangle
// once per edge insertion — and each used to construct its own hash containers per call,
// so a short traversal paid several allocations before it looked at a single edge. The
// containers now live across calls.
//
// Membership is a generation stamp rather than clear(): clearing an unordered_set is
// O(bucket_count), so one traversal over a large region would leave a big bucket array
// behind and tax every later small call. Bumping a counter is O(1) and leaves the
// buckets sized for the workload.
//
// Reuse is safe because none of these traversals nests inside another: each runs to
// completion before its caller does anything else, and thread_local keeps concurrent
// FelinePK instances on different threads from sharing a buffer.
struct StampSet {
    std::unordered_map<vertex_t, uint32_t> at;
    uint32_t gen = 0;

    void reset() {
        if (++gen == 0) { at.clear(); gen = 1; }  // wrapped: stale stamps would alias gen 0
    }
    bool seen(vertex_t v) const {
        auto it = at.find(v);
        return it != at.end() && it->second == gen;
    }
    void mark(vertex_t v) { at[v] = gen; }
};

} // namespace

// True iff a dominates b in the 2D plane (necessary condition for a ->* b).
static inline bool dominates(const DynIndex& idx, vertex_t a, vertex_t b) {
    return idx.x(a) <= idx.x(b) && idx.y(a) <= idx.y(b);
}

bool dyn_reachable(const DynamicGraph& g, const DynIndex& idx, vertex_t a, vertex_t b,
                   const PositiveCut* pc) {
    if (a == b) return true;
    if (!dominates(idx, a, b)) return false;          // negative cut (exact)
    if (pc && pc->contains(a, b)) return true;        // positive cut (exact)

    // Iterative DFS over E_DAG, pruning any node that does not dominate b.
    thread_local std::vector<vertex_t> stk;
    thread_local StampSet visited;
    stk.clear();
    visited.reset();

    stk.push_back(a);
    visited.mark(a);
    while (!stk.empty()) {
        vertex_t node = stk.back();
        stk.pop_back();
        for (vertex_t w : g.dag_succ(node)) {
            if (w == b) return true;
            if (visited.seen(w)) continue;
            if (!dominates(idx, w, b)) continue;      // prune: w cannot reach b
            if (pc && pc->contains(w, b)) return true; // short-circuit: w reaches b by a tree path
            visited.mark(w);
            stk.push_back(w);
        }
    }
    return false;
}

std::vector<vertex_t> reduced_rectangle(const DynamicGraph& g, const DynIndex& idx,
                                        vertex_t a, vertex_t b) {
    std::vector<vertex_t> result;
    if (a == b) { result.push_back(a); return result; }
    if (!dominates(idx, a, b)) return result;

    // Forward DFS from a, keeping only nodes that dominate b; collect those that
    // actually reach b (i.e., lie on an a ->* b path).
    thread_local StampSet reaches_b;                        // memo of "can reach b"
    thread_local StampSet in_rect;                          // nodes within the rectangle, visited
    thread_local std::vector<vertex_t> order;               // post-order for backward propagation
    thread_local std::vector<std::pair<vertex_t, bool>> stk; // (node, children_expanded)
    reaches_b.reset();
    in_rect.reset();
    order.clear();
    stk.clear();

    stk.push_back({a, false});
    while (!stk.empty()) {
        auto [node, expanded] = stk.back();
        stk.pop_back();
        if (!expanded) {
            if (in_rect.seen(node)) continue;
            in_rect.mark(node);
            stk.push_back({node, true});
            for (vertex_t w : g.dag_succ(node)) {
                if (w == b) { reaches_b.mark(node); continue; }
                if (!dominates(idx, w, b)) continue;
                if (!in_rect.seen(w)) stk.push_back({w, false});
            }
        } else {
            order.push_back(node);
        }
    }
    reaches_b.mark(b);
    // Propagate "reaches b" in reverse topological (post-order) order.
    for (vertex_t node : order) {
        if (reaches_b.seen(node)) continue;
        for (vertex_t w : g.dag_succ(node)) {
            if (reaches_b.seen(w)) { reaches_b.mark(node); break; }
        }
    }
    if (!reaches_b.seen(a)) return result; // b not reachable from a

    // `order` holds exactly the rectangle's nodes, each once: a node reaches its
    // post-visit — and so `order` — precisely when in_rect admitted it. Iterating it
    // instead of the membership set costs nothing, since the result is sorted below.
    for (vertex_t node : order) {
        if (reaches_b.seen(node)) result.push_back(node);
    }
    result.push_back(b);
    // Deduplicate (b may already be present if it was in the rectangle).
    std::sort(result.begin(), result.end());
    result.erase(std::unique(result.begin(), result.end()), result.end());
    return result;
}

} // namespace reachability::dynamic
