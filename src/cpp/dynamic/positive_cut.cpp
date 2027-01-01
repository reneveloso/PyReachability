#include "reachability/dynamic/positive_cut.hpp"

#include <algorithm>

namespace reachability::dynamic {

void PositiveCut::clear() { node_.clear(); next_free_ = 0; }

bool PositiveCut::contains(vertex_t u, vertex_t v) const {
    auto iu = node_.find(u);
    if (iu == node_.end()) return false;
    auto iv = node_.find(v);
    if (iv == node_.end()) return false;
    return iu->second.middle <= iv->second.middle && iv->second.post <= iu->second.post;
}

bool PositiveCut::tree_parent(vertex_t r, vertex_t& out) const {
    auto it = node_.find(r);
    if (it == node_.end() || !it->second.has_parent) return false;
    out = it->second.parent;
    return true;
}

void PositiveCut::detach_from_parent(vertex_t r) {
    auto it = node_.find(r);
    if (it == node_.end() || !it->second.has_parent) return;
    auto ip = node_.find(it->second.parent);
    if (ip == node_.end()) return;
    auto& sib = ip->second.children;
    sib.erase(std::remove(sib.begin(), sib.end(), r), sib.end());
}

void PositiveCut::invalidate_subtree(vertex_t r) {
    auto it = node_.find(r);
    if (it == node_.end()) return;
    detach_from_parent(r);

    // Iterative walk: the forest can be as deep as the graph, so recursion is not safe.
    std::vector<vertex_t> stk{r};
    while (!stk.empty()) {
        vertex_t w = stk.back();
        stk.pop_back();
        auto iw = node_.find(w);
        if (iw == node_.end()) continue;
        for (vertex_t c : iw->second.children) stk.push_back(c);
        node_.erase(iw);
    }
}

void PositiveCut::detach_and_shift(vertex_t r) {
    auto it = node_.find(r);
    if (it == node_.end()) return;
    detach_from_parent(r);
    it->second.has_parent = false;

    // r's own window spans its whole subtree — a DFS enters r before every descendant and
    // leaves it after all of them — so one look at r gives the range to move.
    const int64_t delta = next_free_ - it->second.middle;
    const int64_t new_top = it->second.post + delta;

    std::vector<vertex_t> stk{r};
    while (!stk.empty()) {
        vertex_t w = stk.back();
        stk.pop_back();
        auto iw = node_.find(w);
        if (iw == node_.end()) continue;
        iw->second.middle += delta;
        iw->second.post += delta;
        for (vertex_t c : iw->second.children) stk.push_back(c);
    }
    next_free_ = new_top + 1;
}

void PositiveCut::erase_node(vertex_t r) {
    auto it = node_.find(r);
    if (it == node_.end()) return;

    const bool had_parent = it->second.has_parent;
    const vertex_t parent = it->second.parent;
    std::vector<vertex_t> orphans = std::move(it->second.children);
    detach_from_parent(r);
    node_.erase(r);

    // Splice the children onto r's own parent rather than cutting them loose. Their
    // claims are still true, but a later invalidate_subtree on an ancestor has to be able
    // to reach them — a hole in the forest would leave them stranded and, eventually,
    // stale.
    for (vertex_t c : orphans) {
        auto ic = node_.find(c);
        if (ic == node_.end()) continue;
        ic->second.has_parent = had_parent;
        ic->second.parent = parent;
        if (had_parent) {
            auto ip = node_.find(parent);
            if (ip != node_.end()) ip->second.children.push_back(c);
        }
    }
}

void PositiveCut::label_all(const DynamicGraph& g) {
    node_.clear();

    // Roots: representatives with no DAG predecessor. Sorted so the forest — and every
    // claim it licenses — is reproducible across runs.
    std::vector<vertex_t> roots;
    for (const auto& kv : g.dag_out_all())
        if (g.dag_pred(kv.first).empty()) roots.push_back(kv.first);
    std::sort(roots.begin(), roots.end());

    // A cyclic E_DAG would make this loop forever; it is a DAG by construction, and the
    // `seen` set makes the traversal safe against re-entry regardless.
    std::unordered_map<vertex_t, char> seen;
    int64_t counter = 0;

    struct Frame {
        vertex_t v;
        std::vector<vertex_t> nbrs;
        std::size_t idx;
    };
    std::vector<Frame> stack;

    auto push = [&](vertex_t v, bool has_parent, vertex_t parent) {
        seen[v] = 1;
        Node n;
        n.middle = counter;
        n.has_parent = has_parent;
        n.parent = parent;
        node_.emplace(v, std::move(n));
        if (has_parent) node_[parent].children.push_back(v);

        std::vector<vertex_t> nbrs(g.dag_succ(v).begin(), g.dag_succ(v).end());
        std::sort(nbrs.begin(), nbrs.end());   // deterministic forest
        stack.push_back(Frame{v, std::move(nbrs), 0});
    };

    // Every representative must be visited, including ones only reachable from a node
    // that is not a root (possible while the DAG has no in-degree-0 entry into them).
    std::vector<vertex_t> all;
    all.reserve(g.dag_out_all().size());
    for (const auto& kv : g.dag_out_all()) all.push_back(kv.first);
    std::sort(all.begin(), all.end());

    auto run_from = [&](vertex_t start) {
        if (seen.count(start)) return;
        push(start, /*has_parent=*/false, 0);
        while (!stack.empty()) {
            std::size_t top = stack.size() - 1;      // re-index: push() may reallocate
            if (stack[top].idx < stack[top].nbrs.size()) {
                vertex_t w = stack[top].nbrs[stack[top].idx++];
                if (!seen.count(w)) push(w, /*has_parent=*/true, stack[top].v);
                // a non-tree edge contributes nothing: this labelling is the exact
                // POSITIVE cut, so only tree paths may be claimed.
            } else {
                vertex_t v = stack[top].v;
                node_[v].post = ++counter;
                stack.pop_back();
            }
        }
    };

    for (vertex_t r : roots) run_from(r);
    for (vertex_t v : all) run_from(v);
    next_free_ = counter + 1;
}

std::size_t PositiveCut::size_bytes() const {
    // Estimate only, on the same terms as FelinePK::index_size_bytes: the payload plus
    // the bucket array, with no accounting for the allocator's own overhead.
    std::size_t child_bytes = 0;
    for (const auto& kv : node_) child_bytes += kv.second.children.capacity() * sizeof(vertex_t);
    return node_.size() * (sizeof(vertex_t) + sizeof(Node))
         + node_.bucket_count() * sizeof(void*) + child_bytes;
}

} // namespace reachability::dynamic
