#pragma once

#include "reachability/dynamic/graph.hpp"
#include "reachability/dynamic/index.hpp"
#include "reachability/dynamic/positive_cut.hpp"

#include <vector>

namespace reachability::dynamic {

// Dominance rectangle query: is representative b reachable from representative a,
// using X/Y negative-cut pruning + DFS over E_DAG. a, b must be representatives.
//
// `pc` is optional. When given, its exact positive cut is consulted after the dominance
// negative cut and again on every node the DFS expands, so a pair joined by a forest path
// is answered without traversing. The negative cut runs FIRST on purpose: a tree path
// implies dominance, so a pair the dominance test rejects would fail the positive one too,
// and checking it first would be wasted work on exactly the pairs that are cheapest today.
bool dyn_reachable(const DynamicGraph& g, const DynIndex& idx, vertex_t a, vertex_t b,
                   const PositiveCut* pc = nullptr);

// P(a, b): representatives on some a ->* b path that also fall inside the (a,b)
// dominance rectangle. Empty iff b is not reachable from a. Includes a and b otherwise.
std::vector<vertex_t> reduced_rectangle(const DynamicGraph& g, const DynIndex& idx,
                                        vertex_t a, vertex_t b);

} // namespace reachability::dynamic
