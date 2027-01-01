#pragma once

#include "reachability/dynamic/graph.hpp"

#include <cstddef>
#include <cstdint>
#include <unordered_map>
#include <vector>

namespace reachability::dynamic {

// An EXACT POSITIVE cut for the dynamic query: min-post entry/exit windows over a
// spanning forest of E_DAG, the same labelling the static FELINE uses through
// `min_post_label` (and GRAIL with d=1). If v's window nests inside u's, then v is a
// tree descendant of u, so the tree path u ->* v exists and u reaches v. The converse
// does not hold — a pair joined only by non-tree edges is missed — so this decides TRUE
// and never FALSE.
//
// WHY IT NEEDS ITS OWN MAINTENANCE RULES. The dominance cut this complements is
// *conservative*: corrupt it and queries do extra traversal, but the answers stay right.
// A stale positive cut answers TRUE when the truth is FALSE. So the invariant below is
// a correctness obligation, not a performance one, and every operation here errs toward
// dropping labels rather than keeping them.
//
//   (P) If u and v are both labelled and u's window contains v's, then u reaches v
//       IN THE CURRENT E_DAG.
//
// Preserving (P) under updates (see docs/superpowers/specs/2026-07-24-feline-pk-positive-cut-design.md):
//   - inserting an edge, with or without a fold, is FREE. Both only ever ADD
//     reachability, so no existing claim can turn false; and since no number moves, no
//     new claim appears either. Folds are the common structural event, so this matters.
//     Absorbed members keep their place in the forest, though, so the owner has to remember
//     them (FelinePK::absorbed_) for the next rule to see every forest edge.
//   - removing an edge is free unless it drops the LAST E edge backing a forest edge, or
//     several once their heads were folded together, which breaks the tree paths reaching
//     into the subtrees below. Those are cut by
//     sliding that subtree out of every ancestor's window (detach_and_shift), which costs
//     the same walk as dropping it and keeps the claims inside it.
//   - splitting a component is the dangerous mirror — it REMOVES reachability — and a
//     representative re-elected from a former member would otherwise resume with a stale
//     window, exactly as it resumes with its old X/Y coordinate.
//
// The cut is never repaired in place, only weakened, and `relabel_positive_cut()` is the
// caller's explicit way to buy a fresh one. How fast it weakens turns out to depend on the
// graph rather than the workload: a near-tree, where almost every edge is a forest edge
// carrying its own subtree, sheds labels quickly, while a denser graph barely sheds any.
// `labelled_count` is the instrument for that.
class PositiveCut {
public:
    // Label the current E_DAG from scratch, discarding any previous labelling. Roots are
    // the representatives with no DAG predecessor; ties are broken by ascending id so the
    // forest is deterministic and tests are reproducible.
    void label_all(const DynamicGraph& g);

    // The cut. False unless BOTH endpoints are currently labelled — an unlabelled node
    // makes no claims, which is what keeps decay sound.
    bool contains(vertex_t u, vertex_t v) const;

    bool labelled(vertex_t r) const { return node_.find(r) != node_.end(); }

    // Writes r's forest parent into `out`. False if r is unlabelled or is a forest root.
    bool tree_parent(vertex_t r, vertex_t& out) const;

    // Drop r's label and every label below it in the forest.
    void invalidate_subtree(vertex_t r);

    // Cut r loose from its parent and slide its whole subtree — by one constant — into a
    // coordinate range beyond every number currently in use. Preferred over
    // invalidate_subtree wherever it is sound, because it costs the same walk and keeps
    // the cut's power instead of throwing it away:
    //   - claims from OUTSIDE into the subtree die, which is the point: after the shift
    //     every outside window ends below where the subtree now begins, so none can
    //     contain it. Those are exactly the claims a lost tree edge falsified.
    //   - claims INSIDE the subtree survive, because a constant offset preserves nesting
    //     and the forest edges below r were not the ones that went away.
    //   - claims from inside the subtree to outside never existed: a claim's target is a
    //     tree descendant, and a subtree is closed under those.
    // Coordinates are int64 and only their relative order carries meaning, so the range
    // walking upward forever is free — the same reasoning DynIndex's gap-tolerant
    // coordinates rest on.
    void detach_and_shift(vertex_t r);

    // Drop r alone, splicing its children onto its own parent. Used when a vertex leaves
    // the graph: the children keep claims that are still true, but they must stay
    // reachable from a later invalidate_subtree walk, so the forest cannot be left with
    // a hole in it.
    void erase_node(vertex_t r);

    void clear();

    // How many representatives still carry a label. The decay instrument.
    std::size_t labelled_count() const { return node_.size(); }

    std::size_t size_bytes() const;

private:
    struct Node {
        int64_t middle = 0;        // DFS entry timestamp
        int64_t post = 0;          // post-order finish number
        vertex_t parent = 0;
        bool has_parent = false;
        std::vector<vertex_t> children;   // forest children, for subtree walks
    };

    void detach_from_parent(vertex_t r);

    std::unordered_map<vertex_t, Node> node_;

    // The first coordinate no label uses. detach_and_shift slides subtrees up past it, so
    // it only ever grows; label_all resets it to just past the fresh labelling.
    int64_t next_free_ = 0;
};

} // namespace reachability::dynamic
