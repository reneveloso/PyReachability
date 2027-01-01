// cpp_tests already defines main (see test_dyn_scc.cpp) — do NOT define it here.
//
// THE GATE (per the DAGGER plan's task-8 brief): small hand-written tests can pass on a
// structurally corrupt dynamic index, because the pruned-DFS/label cut is CONSERVATIVE —
// a broken label order degrades into extra traversal, not a wrong answer, on small fixed
// graphs. Only a long randomised update sequence, checked after EVERY single update
// against a genuinely independent oracle, plus a direct assertion of Property 1 (every
// E_DAG edge's parent label subsumes its child's), can catch that class of bug.
//
// Oracle independence: `Oracle` below is our OWN adjacency set
// (std::unordered_map<vertex_t, std::set<vertex_t>>), fed the identical operation
// sequence as `Dagger`, with reachability computed by a plain DFS over that adjacency —
// it shares NO code, state, or instance with `Dagger` (not even a second `DynamicGraph`).
// If DAGGER's SCC condensation, its E_DAG rewiring, or its relaxed-interval labels ever
// go wrong, this oracle cannot inherit the same mistake, because it does not perform any
// of those computations.
#include "doctest.h"
#include "reachability/dynamic/dagger.hpp"

#include <cstdint>
#include <optional>
#include <random>
#include <string>
#include <set>
#include <unordered_map>
#include <unordered_set>
#include <utility>
#include <vector>

using reachability::dynamic::Dagger;
using reachability::dynamic::vertex_t;

namespace {

// ---------------------------------------------------------------------------------------
// Independent ground truth: a bare adjacency set over E, with zero SCC/label/DAG
// machinery of any kind. Reachability is a plain stack-based DFS over this adjacency —
// not doctest's dagger.reachable(), not dagger.graph(), not a second DynamicGraph.
// ---------------------------------------------------------------------------------------
struct Oracle {
    std::unordered_map<vertex_t, std::set<vertex_t>> adj;
    std::set<vertex_t> alive;

    void insert_vertex(vertex_t v) {
        alive.insert(v);
        adj[v];   // ensure an entry exists, even with no out-edges yet
    }
    void remove_vertex(vertex_t v) {
        alive.erase(v);
        adj.erase(v);
        // v is only ever removed once isolated (precondition mirrors Dagger's own), so no
        // other adjacency entry can still list it.
    }
    void insert_edge(vertex_t u, vertex_t v) { adj[u].insert(v); }
    void remove_edge(vertex_t u, vertex_t v) {
        auto it = adj.find(u);
        if (it != adj.end()) it->second.erase(v);
    }
    bool reachable(vertex_t u, vertex_t v) const {
        if (u == v) return true;
        std::unordered_set<vertex_t> visited{u};
        std::vector<vertex_t> stack{u};
        while (!stack.empty()) {
            vertex_t cur = stack.back();
            stack.pop_back();
            auto it = adj.find(cur);
            if (it == adj.end()) continue;
            for (vertex_t w : it->second) {
                if (w == v) return true;
                if (visited.insert(w).second) stack.push_back(w);
            }
        }
        return false;
    }
};

// SCC groups of the CURRENT oracle graph, computed purely from oracle-side mutual
// reachability (transitively correct: mutual reachability is an equivalence relation).
// group[v] = the smallest vertex id mutually reachable with v. Used only to detect (for
// coverage reporting) when a risky situation occurs — never to decide a pass/fail
// verdict; the pass/fail verdict always comes from dagger.reachable()/labels() alone.
std::unordered_map<vertex_t, vertex_t> oracle_scc_groups(const Oracle& oracle) {
    std::unordered_map<vertex_t, vertex_t> group;
    for (vertex_t v : oracle.alive) {
        vertex_t best = v;
        for (vertex_t w : oracle.alive) {
            if (w < best && oracle.reachable(v, w) && oracle.reachable(w, v)) best = w;
        }
        group[v] = best;
    }
    return group;
}

// The set of vertex ids that are CURRENTLY live DAG representatives, read straight off
// the public dag_out_all() accessor (dag_add_vertex/dag_remove_vertex are always called
// in lockstep on that map, so its key set is exactly "is x currently find(x)==x").
std::set<vertex_t> live_reps(const Dagger& d) {
    std::set<vertex_t> reps;
    for (const auto& kv : d.graph().dag_out_all()) reps.insert(kv.first);
    return reps;
}

// The unique element of x's oracle-SCC group that is currently a live DAG rep, or
// nullopt if that isn't exactly one element (should not happen when the index is
// correct; treated defensively, not asserted, since this helper is coverage-only).
std::optional<vertex_t> rep_of_group(const std::unordered_map<vertex_t, vertex_t>& group,
                                      vertex_t x, const std::set<vertex_t>& reps) {
    auto git = group.find(x);
    if (git == group.end()) return std::nullopt;
    vertex_t gid = git->second;
    std::optional<vertex_t> found;
    int count = 0;
    for (const auto& [v, g] : group) {
        if (g == gid && reps.count(v)) {
            found = v;
            ++count;
        }
    }
    return count == 1 ? found : std::nullopt;
}

// Raw oracle edges whose tail's group is `ga` and whose head's group is `gb`.
std::vector<std::pair<vertex_t, vertex_t>> raw_edges_between(
    const Oracle& oracle, const std::unordered_map<vertex_t, vertex_t>& group, vertex_t ga,
    vertex_t gb) {
    std::vector<std::pair<vertex_t, vertex_t>> out;
    for (const auto& [a, succs] : oracle.adj) {
        auto ga_it = group.find(a);
        if (ga_it == group.end() || ga_it->second != ga) continue;
        for (vertex_t b : succs) {
            auto gb_it = group.find(b);
            if (gb_it != group.end() && gb_it->second == gb) out.emplace_back(a, b);
        }
    }
    return out;
}

// Accumulated evidence that the op mix actually exercised the three accumulated risks
// the DAGGER plan flagged (Task 5/6/8 carry-forwards). Checked with hard REQUIREs at the
// end of the stress TEST_CASE — this is not just narrative, the test fails if any of
// these situations never occurred across the whole run.
struct Coverage {
    int merges = 0;
    int center_ne_t = 0;
    int multi_edge_groups_formed = 0;
    int merge_then_remove_partial = 0;   // drains one contributor, group still nonempty
    int merge_then_remove_full = 0;      // drains the last contributor
    int splits = 0;
    int merge_then_split = 0;
};

} // namespace

TEST_CASE("dagger: randomised time-axis stress oracle") {
    Coverage cov;
    const int TRIALS = 200;
    const int STEPS_PER_TRIAL = 40;
    long total_primitive_ops = 0;
    long total_assertions_pairs = 0;

    std::mt19937 rng(20260723u);   // fixed seed: failures must reproduce

    for (int trial = 0; trial < TRIALS; ++trial) {
        std::uniform_int_distribution<uint32_t> ndist(8, 12);
        const vertex_t POOL = static_cast<vertex_t>(ndist(rng));
        std::uniform_int_distribution<int> kdist(1, 3);
        const int k = kdist(rng);
        std::uniform_int_distribution<uint32_t> seeddist(1, 1000000);
        const uint32_t dagger_seed = seeddist(rng);

        // Initial random edge set over the whole pool (moderate density: enough for
        // cycles/SCCs to exist from the very first build()).
        std::vector<std::pair<vertex_t, vertex_t>> init_edges;
        std::uniform_real_distribution<double> coin01(0.0, 1.0);
        for (vertex_t u = 0; u < POOL; ++u)
            for (vertex_t v = 0; v < POOL; ++v)
                if (u != v && coin01(rng) < 0.15) init_edges.emplace_back(u, v);

        std::vector<vertex_t> all_vertices;
        for (vertex_t v = 0; v < POOL; ++v) all_vertices.push_back(v);

        Dagger d(k, dagger_seed);
        d.build(all_vertices, init_edges);

        Oracle oracle;
        for (vertex_t v = 0; v < POOL; ++v) oracle.insert_vertex(v);
        for (auto& [u, v] : init_edges) oracle.insert_edge(u, v);

        std::set<vertex_t> alive(all_vertices.begin(), all_vertices.end());
        std::set<vertex_t> removed_pool;   // vertices currently NOT alive, reinsertable

        // Rep-vertex-ids that have, at some point in THIS trial, been the surviving
        // center of a real (>1-member) merge — used to detect "merge-then-split".
        std::set<vertex_t> ever_merge_survivor;
        // Known multiplicity>=2 raw-edge groups formed by a merge, with their remaining
        // contributing raw edges — used to detect "merge-then-remove".
        std::vector<std::set<std::pair<vertex_t, vertex_t>>> watch_groups;

        std::uniform_int_distribution<int> opdist(0, 99);

        // Full op history for this trial (rebuilt on every primitive op), printed on
        // failure so a divergence is reproducible by hand from the report alone.
        std::string history = "build(k=" + std::to_string(k) +
                               ",seed=" + std::to_string(dagger_seed) + ",V=" +
                               std::to_string(POOL) + ",E={";
        for (auto& [u, v] : init_edges)
            history += "(" + std::to_string(u) + "," + std::to_string(v) + "),";
        history += "});";

        // Checks EVERY currently-alive ordered pair against the independent oracle, and
        // asserts Property 1 directly over every live E_DAG edge. Called after EVERY
        // single primitive update — never batched, never deferred to trial end.
        auto check_after_update = [&](int step, int op_idx, const std::string& what) {
            for (const auto& [s, succs] : d.graph().dag_out_all()) {
                for (vertex_t t : succs) {
                    REQUIRE_MESSAGE(d.labels().subsumes(s, t),
                                    "trial=" << trial << " step=" << step << " op#" << op_idx
                                             << " (" << what
                                             << ") Property-1 violated: E_DAG edge (" << s << ","
                                             << t << ") not subsumed | k=" << k
                                             << " dagger_seed=" << dagger_seed
                                             << " POOL=" << POOL << " history=" << history);
                }
            }
            for (vertex_t u : alive) {
                for (vertex_t v : alive) {
                    bool dr = d.reachable(u, v);
                    bool orc = oracle.reachable(u, v);
                    ++total_assertions_pairs;
                    REQUIRE_MESSAGE(dr == orc, "trial=" << trial << " step=" << step << " op#"
                                                         << op_idx << " (" << what
                                                         << ") reachable(" << u << "," << v
                                                         << "): dagger=" << dr << " oracle=" << orc
                                                         << " | k=" << k
                                                         << " dagger_seed=" << dagger_seed
                                                         << " POOL=" << POOL
                                                         << " history=" << history);
                }
            }
        };

        // --- primitive ops (each is ONE update, immediately checked) ---

        auto do_insert_edge = [&](int step, int op_idx, vertex_t u, vertex_t v) {
            history += "insert_edge(" + std::to_string(u) + "," + std::to_string(v) + ");";
            std::set<vertex_t> reps_before = live_reps(d);
            auto pre_groups = oracle_scc_groups(oracle);
            std::optional<vertex_t> t_before = rep_of_group(pre_groups, v, reps_before);

            d.insert_edge(u, v);
            oracle.insert_edge(u, v);
            ++total_primitive_ops;

            std::set<vertex_t> reps_after = live_reps(d);
            if (reps_after.size() < reps_before.size()) {
                ++cov.merges;
                if (t_before && reps_after.count(*t_before) == 0) ++cov.center_ne_t;

                // Identify the merge's surviving center via the POST-op oracle groups
                // (v and u are now in the same group) and register any multi-edge
                // (multiplicity >= 2) DAG pair it participates in.
                auto post_groups = oracle_scc_groups(oracle);
                std::optional<vertex_t> center = rep_of_group(post_groups, v, reps_after);
                if (center) {
                    vertex_t cgid = post_groups.at(*center);
                    std::set<vertex_t> other_gids;
                    for (const auto& [vv, gg] : post_groups)
                        if (gg != cgid) other_gids.insert(gg);
                    for (vertex_t ogid : other_gids) {
                        auto out_edges = raw_edges_between(oracle, post_groups, cgid, ogid);
                        auto in_edges = raw_edges_between(oracle, post_groups, ogid, cgid);
                        if (out_edges.size() >= 2) {
                            watch_groups.emplace_back(out_edges.begin(), out_edges.end());
                            ++cov.multi_edge_groups_formed;
                        }
                        if (in_edges.size() >= 2) {
                            watch_groups.emplace_back(in_edges.begin(), in_edges.end());
                            ++cov.multi_edge_groups_formed;
                        }
                    }
                    ever_merge_survivor.insert(*center);
                }
            }

            check_after_update(step, op_idx, "insert_edge");
        };

        auto do_remove_edge = [&](int step, int op_idx, vertex_t u, vertex_t v) {
            history += "remove_edge(" + std::to_string(u) + "," + std::to_string(v) + ");";
            std::set<vertex_t> reps_before = live_reps(d);
            auto pre_groups = oracle_scc_groups(oracle);
            bool same_group = pre_groups.count(u) && pre_groups.count(v) &&
                               pre_groups.at(u) == pre_groups.at(v);
            std::optional<vertex_t> pre_rep =
                same_group ? rep_of_group(pre_groups, u, reps_before) : std::nullopt;
            bool candidate_merge_then_split =
                pre_rep && ever_merge_survivor.count(*pre_rep) > 0;

            // Watch-group bookkeeping: is (u,v) a tracked contributor of a known
            // multiplicity>=2 DAG pair formed earlier by a merge?
            for (auto& grp : watch_groups) {
                auto it = grp.find({u, v});
                if (it == grp.end()) continue;
                std::size_t before_sz = grp.size();
                grp.erase(it);
                if (before_sz >= 2) {
                    if (!grp.empty())
                        ++cov.merge_then_remove_partial;
                    else
                        ++cov.merge_then_remove_full;
                }
            }

            d.remove_edge(u, v);
            oracle.remove_edge(u, v);
            ++total_primitive_ops;

            std::set<vertex_t> reps_after = live_reps(d);
            if (reps_after.size() > reps_before.size()) {
                ++cov.splits;
                if (candidate_merge_then_split) ++cov.merge_then_split;
            }

            check_after_update(step, op_idx, "remove_edge");
        };

        auto do_insert_vertex = [&](int step, int op_idx, vertex_t v) {
            history += "insert_vertex(" + std::to_string(v) + ");";
            d.insert_vertex(v);
            oracle.insert_vertex(v);
            ++total_primitive_ops;
            alive.insert(v);
            removed_pool.erase(v);
            check_after_update(step, op_idx, "insert_vertex");
        };

        auto do_remove_vertex_isolated = [&](int step, vertex_t v) {
            // Precondition: v must be isolated in E first. Collect its incident edges from
            // the ORACLE (ground truth of what E currently contains) and remove each one
            // individually — every removal is its own primitive op, independently checked.
            history += "remove_vertex_isolated(" + std::to_string(v) + ");";
            std::vector<std::pair<vertex_t, vertex_t>> incident;
            auto oit = oracle.adj.find(v);
            if (oit != oracle.adj.end())
                for (vertex_t w : oit->second) incident.emplace_back(v, w);
            for (const auto& [a, succs] : oracle.adj)
                if (a != v && succs.count(v)) incident.emplace_back(a, v);

            int op_idx = 0;
            for (auto& [a, b] : incident) do_remove_edge(step, op_idx++, a, b);

            d.remove_vertex(v);
            oracle.remove_vertex(v);
            ++total_primitive_ops;
            alive.erase(v);
            removed_pool.insert(v);
            check_after_update(step, op_idx, "remove_vertex");
        };

        // --- the driver loop ---

        for (int step = 0; step < STEPS_PER_TRIAL; ++step) {
            int choice = opdist(rng);
            // insert_edge 35 / remove_edge 35 / insert_vertex 10 / remove_vertex 20
            if (choice < 35) {
                if (alive.size() < 2) continue;
                std::vector<vertex_t> pool(alive.begin(), alive.end());
                std::uniform_int_distribution<std::size_t> pick(0, pool.size() - 1);
                vertex_t u = pool[pick(rng)], v = pool[pick(rng)];
                if (u == v) continue;   // self-loops never change reachability
                do_insert_edge(step, 0, u, v);
            } else if (choice < 70) {
                if (alive.size() < 2) continue;
                std::vector<vertex_t> pool(alive.begin(), alive.end());
                std::uniform_int_distribution<std::size_t> pick(0, pool.size() - 1);
                vertex_t u = pool[pick(rng)], v = pool[pick(rng)];
                if (u == v) continue;
                do_remove_edge(step, 0, u, v);
            } else if (choice < 80) {
                if (removed_pool.empty()) continue;
                std::vector<vertex_t> pool(removed_pool.begin(), removed_pool.end());
                std::uniform_int_distribution<std::size_t> pick(0, pool.size() - 1);
                do_insert_vertex(step, 0, pool[pick(rng)]);
            } else {
                if (alive.size() <= 3) continue;   // keep the graph non-trivial
                std::vector<vertex_t> pool(alive.begin(), alive.end());
                std::uniform_int_distribution<std::size_t> pick(0, pool.size() - 1);
                do_remove_vertex_isolated(step, pool[pick(rng)]);
            }
        }
    }

    MESSAGE("dagger stress: " << TRIALS << " trials x up to " << STEPS_PER_TRIAL
                               << " logical steps, " << total_primitive_ops
                               << " primitive ops, " << total_assertions_pairs
                               << " all-pairs assertions");
    MESSAGE("dagger stress coverage: merges=" << cov.merges
                                               << " center_ne_t=" << cov.center_ne_t
                                               << " multi_edge_groups=" << cov.multi_edge_groups_formed
                                               << " merge_then_remove_partial="
                                               << cov.merge_then_remove_partial
                                               << " merge_then_remove_full=" << cov.merge_then_remove_full
                                               << " splits=" << cov.splits
                                               << " merge_then_split=" << cov.merge_then_split);

    // The three accumulated risks the DAGGER plan flagged MUST actually occur across the
    // run, or this stress test is not exercising what it claims to.
    REQUIRE_MESSAGE(cov.center_ne_t > 0,
                    "never observed a merge whose center != t across " << TRIALS << " trials");
    REQUIRE_MESSAGE(cov.merge_then_remove_partial > 0,
                    "never observed a merge-summed (multiplicity>=2) DAG edge surviving one of "
                    "its contributing removals across " << TRIALS << " trials");
    REQUIRE_MESSAGE(cov.merge_then_split > 0,
                    "never observed a previously-merged SCC later splitting across " << TRIALS
                                                                                      << " trials");
}
