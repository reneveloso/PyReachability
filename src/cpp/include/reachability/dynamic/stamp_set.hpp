#pragma once

#include "reachability/dynamic/representative.hpp"   // vertex_t

#include <cstdint>
#include <unordered_map>

namespace reachability::dynamic {

// A reusable membership set for the short traversals on Feline-PK's hot paths.
//
// These traversals — the query DFS, the cycle test, the reorder band — run once or twice
// per operation and usually touch a handful of vertices. Constructing a hash set per call
// makes them pay an allocation before looking at a single edge; but the obvious fix of
// keeping one around and calling clear() is WORSE, and measurably so: clear() is
// O(bucket_count), so a single traversal over a large region leaves a big bucket array
// behind and taxes every small call after it. Doing that in the reorder band cost 2x on
// edge insertion (1.72 -> 3.36 us/edge on a 39.6k-edge graph) with a telltale bimodal
// spread — the runs that happened to stay small were still fast.
//
// So membership is a generation stamp instead: reset() bumps a counter in O(1) and every
// entry from an earlier generation is simply not current. The buckets stay sized for the
// workload and are never walked.
//
// Reuse is only safe because none of these traversals nests inside another — each runs to
// completion before its caller touches the buffer again — so every user holds its own
// thread_local instance and never shares one across two live traversals.
struct StampSet {
    std::unordered_map<vertex_t, uint32_t> at;
    uint32_t gen = 0;

    void reset() {
        if (++gen == 0) { at.clear(); gen = 1; }   // wrapped: stale stamps would alias gen 0
    }
    bool seen(vertex_t v) const {
        auto it = at.find(v);
        return it != at.end() && it->second == gen;
    }
    void mark(vertex_t v) { at[v] = gen; }
    // Marks v and reports whether it was newly marked, for callers that dedupe in one step.
    bool mark_new(vertex_t v) {
        uint32_t& s = at[v];
        if (s == gen) return false;
        s = gen;
        return true;
    }
};

} // namespace reachability::dynamic
