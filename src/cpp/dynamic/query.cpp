#include "reachability/dynamic/query.hpp"

#include <algorithm>
#include <unordered_set>

namespace reachability::dynamic {

// Membership sets are constructed per call on purpose. Keeping one alive between calls
// and clearing it is O(bucket_count) — one wide traversal then taxes every narrow one
// after it — and keeping a generation-stamped map instead just moves the cost into
// unbounded growth, which measured worse still on a 3.77M-vertex graph. A small
// traversal wants a small container. The stacks are reused: clear() on a vector of
// trivial types is O(1), so there is no equivalent trap there.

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
    std::unordered_set<vertex_t> visited;   // per call
    stk.clear();

    stk.push_back(a);
    visited.insert(a);
    while (!stk.empty()) {
        vertex_t node = stk.back();
        stk.pop_back();
        for (vertex_t w : g.dag_succ(node)) {
            if (w == b) return true;
            if (visited.count(w)) continue;
            if (!dominates(idx, w, b)) continue;      // prune: w cannot reach b
            if (pc && pc->contains(w, b)) return true; // short-circuit: w reaches b by a tree path
            visited.insert(w);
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
    std::unordered_set<vertex_t> reaches_b;                 // memo of "can reach b", per call
    std::unordered_set<vertex_t> in_rect;                   // rectangle membership, per call
    thread_local std::vector<vertex_t> order;               // post-order for backward propagation
    thread_local std::vector<std::pair<vertex_t, bool>> stk; // (node, children_expanded)
    order.clear();
    stk.clear();

    stk.push_back({a, false});
    while (!stk.empty()) {
        auto [node, expanded] = stk.back();
        stk.pop_back();
        if (!expanded) {
            if (!in_rect.insert(node).second) continue;
            stk.push_back({node, true});
            for (vertex_t w : g.dag_succ(node)) {
                if (w == b) { reaches_b.insert(node); continue; }
                if (!dominates(idx, w, b)) continue;
                if (!in_rect.count(w)) stk.push_back({w, false});
            }
        } else {
            order.push_back(node);
        }
    }
    reaches_b.insert(b);
    // Propagate "reaches b" in reverse topological (post-order) order.
    for (vertex_t node : order) {
        if (reaches_b.count(node)) continue;
        for (vertex_t w : g.dag_succ(node)) {
            if (reaches_b.count(w)) { reaches_b.insert(node); break; }
        }
    }
    if (!reaches_b.count(a)) return result; // b not reachable from a

    // `order` holds exactly the rectangle's nodes, each once: a node reaches its
    // post-visit — and so `order` — precisely when in_rect admitted it. Iterating it
    // instead of the membership set costs nothing, since the result is sorted below.
    for (vertex_t node : order) {
        if (reaches_b.count(node)) result.push_back(node);
    }
    result.push_back(b);
    // Deduplicate (b may already be present if it was in the rectangle).
    std::sort(result.begin(), result.end());
    result.erase(std::unique(result.begin(), result.end()), result.end());
    return result;
}

} // namespace reachability::dynamic
