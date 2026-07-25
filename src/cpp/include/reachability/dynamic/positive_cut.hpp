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
//   - removing an edge is free unless it drops the LAST E edge backing a forest edge,
//     which breaks the tree path below it: the subtree there must be invalidated.
//   - splitting a component is the dangerous mirror — it REMOVES reachability — and a
//     representative re-elected from a former member would otherwise resume with a stale
//     window, exactly as it resumes with its old X/Y coordinate.
//
// This is the "monotone decay" design: labels are only ever dropped, never repaired, so
// the cut weakens as the graph evolves and is rebuilt only when a caller asks. That is
// deliberate for a first cut — it is the simplest shape that cannot be unsound, and it
// is instrumented (see `labelled_count`) so the decay rate can be measured before any
// rebuild policy is designed.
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
};

} // namespace reachability::dynamic
