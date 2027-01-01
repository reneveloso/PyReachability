"""Rebuilds, from the transcribed edges, the indexes the papers PRINT.

``test_runner.py`` compares the library with facts about reachability. Some papers also print
index contents that are not reachability facts (permutation labels, topological levels, an
instance table, coordinates). Recomputing them here from a stub's edges, with a few lines of
plain Python and never the library, shows that the figure was transcribed correctly.
The last tests then run EVERY catalogued method on every paper graph."""
import numpy as np
import pytest

from _schema import derive_reach
from pyreachability import Graph, catalog
from test_runner import _HERE, iter_stub_files, load_example


def _module(name):
    import importlib.util
    spec = importlib.util.spec_from_file_location(f"printed_{name}", _HERE / f"{name}.py")
    mod = importlib.util.module_from_spec(spec)
    spec.loader.exec_module(mod)
    return mod


def _levels(num_nodes, edges):
    """Longest path from a source, per vertex (DAG)."""
    preds = {v: [u for u, w in edges if w == v] for v in range(num_nodes)}
    memo = {}

    def level(v):
        if v not in memo:
            memo[v] = max((level(u) + 1 for u in preds[v]), default=0)
        return memo[v]
    return [level(v) for v in range(num_nodes)]


def test_dl_and_hl_transcribe_the_same_graph():
    """Both papers' figures draw G0; the two files were read from different figures."""
    assert set(_module("dl").EXAMPLE.edges) == set(_module("hl").EXAMPLE.edges)


def test_dl_example_5_1():
    """TC^-1(13) = TC^-1(7) + {11}, and TC(13) is a proper subset of TC(7)."""
    ex = _module("dl").EXAMPLE
    reach = ex.ground_truth()
    above = {h: {u for u in range(41) if h in reach[u]} | {h} for h in (7, 13)}
    assert above[13] - {13} == above[7] | {11}
    assert reach[13] | {13} < reach[7] | {7}


def test_ip_table_2_and_figure_2():
    m = _module("ip")
    ex, reach = m.EXAMPLE, m.EXAMPLE.ground_truth()
    for v in range(12):
        out = {v} | reach[v]
        into = {v} | {u for u in range(12) if v in reach[u]}
        assert set(sorted(m.PI[w] for w in out)[:m.K]) == m.TABLE2_LOUT[v]
        assert set(sorted(m.PI[w] for w in into)[:m.K]) == m.TABLE2_LIN[v]
    assert _levels(12, ex.edges) == m.LEVEL_DOWN
    assert _levels(12, [(v, u) for u, v in ex.edges]) == m.LEVEL_UP


def test_gripp_index_table():
    """Depth-first traversal in lexicographic order, one instance per incoming edge."""
    m = _module("gripp")
    children = {u: sorted(m.V[w] for x, w in m.EXAMPLE.edges if m.V[x] == u) for u in m.V}
    table, seen, clock = [], set(), iter(range(10 ** 6))

    def visit(node):
        row = [node, next(clock), None]
        table.append(row)
        if node not in seen:
            seen.add(node)
            for child in children[node]:
                visit(child)
        row[2] = next(clock)

    visit("r")
    assert [tuple(row) for row in table] == m.INDEX_TABLE


def test_preach_forward_levels():
    m = _module("preach")
    levels = _levels(18, m.EXAMPLE.edges)
    assert [{v for v in range(1, 18) if levels[v] == i} for i in range(4)] == m.FORWARD_LEVELS


def test_preach_labels_are_a_contraction_order():
    """Figure 1 labels vertices by contraction order, and Section 3.1 defines it: always
    contract a source or sink of the remaining graph of lowest degree in the input graph."""
    edges = _module("preach").EXAMPLE.edges
    degree = {v: sum(v in e for e in edges) for v in range(1, 18)}
    for v in range(1, 18):
        alive = [(a, b) for a, b in edges if a >= v and b >= v]
        ready = [w for w in range(v, 18)
                 if all(a != w for a, _ in alive) or all(b != w for _, b in alive)]
        assert v in ready and degree[v] == min(degree[w] for w in ready), v


@pytest.mark.parametrize("name", ["feline", "feline_fig9"])
def test_feline_algorithm_1_gives_the_printed_y(name):
    """Y = repeatedly take, among the current roots, the one of highest X."""
    m = _module(name)
    edges = [(m.V[u], m.V[v]) for u, v in m.EXAMPLE.edges]
    assert all(m.dominates(u, v) for u, v in edges)                 # Theorem 1
    left, order = set(m.V), []
    while left:
        roots = [v for v in left if not any(w == v and u in left for u, w in edges)]
        order.append(max(roots, key=lambda v: m.COORDS[v][0]))
        left.remove(order[-1])
    assert {v: y for y, v in enumerate(order, 1)} == {v: xy[1] for v, xy in m.COORDS.items()}


def test_pathtree_edges_by_path_pair():
    """Section 2.1 lists the four paths; Section 2.2 and Fig. 3 (p. 7:10) list, pair by pair,
    every edge between them. Together they are the whole graph."""
    m = _module("pathtree")
    between = [
        (1, 4), (1, 7), (3, 4), (3, 7), (13, 11),                              # P1->P2 (text)
        (4, 6), (7, 6), (7, 14), (10, 13), (10, 14), (11, 14), (11, 15),       # P2->P1 (text)
        (2, 5), (4, 8), (8, 10), (8, 11), (9, 4), (9, 10), (12, 11),           # P2->P3, P3->P2, P4->P2
        (1, 5), (5, 9), (9, 8),                                                # P1->P3, P3->P4, P4->P3
    ]
    along = [step for p in m.PATHS for step in zip(p, p[1:])]
    assert sorted(m.EXAMPLE.edges) == sorted(between + along)


def test_optchain_figure_2_and_chain_count():
    """Fig. 2 lists each vertex's children; Fig. 1(c) covers the DAG with 3 chains."""
    m = _module("optchain")
    children = {"a": "bc", "f": "b", "b": "ic", "g": "dh", "c": "de", "h": "ei",
                "d": "", "e": "", "i": ""}
    assert {(m.V[u], m.V[v]) for u, v in m.EXAMPLE.edges} == {
        (u, v) for u, vs in children.items() for v in vs}
    idx = catalog.get("optchain")()
    idx.build(_graph(m.EXAMPLE))
    assert idx.num_chains() == len(m.CHAINS) == 3


@pytest.mark.parametrize("n", [3, 5, 10, 40])
def test_treecover_reaches_agrawal_optimum(n):
    """Figure 3.3, a family of graphs on a0..a(2n): the tree cover in (a) needs n^2 + n + 1
    intervals, "whereas the optimal spanning tree cover [...] requires only 3n intervals"."""
    edges = ([(0, i) for i in range(1, 2 * n, 2)]
             + [(i, i + 1) for i in range(1, 2 * n, 2)]
             + [(i, i + 2) for i in range(1, 2 * n - 1)])
    e = np.array(edges, dtype=np.int32)
    idx = catalog.get("treecover")()
    idx.build(Graph.from_edges(e[:, 0], e[:, 1], num_nodes=2 * n + 1))
    per_vertex = 4 + 4                       # postorder number + component id
    intervals, rest = divmod(idx.index_size_bytes - per_vertex * (2 * n + 1), 2 * 4)
    assert (intervals, rest) == (3 * n, 0)


def _graph(ex, edges=None):
    e = np.array(ex.edges if edges is None else edges, dtype=np.int32).reshape(-1, 2)
    return Graph.from_edges(e[:, 0], e[:, 1], num_nodes=ex.num_nodes)


def _wrong_answers(idx, n, reach):
    return [(u, v) for u in range(n) for v in range(n)
            if idx.query(u, v) != (u == v or v in reach[u])]


_STUBS = iter_stub_files()


@pytest.mark.parametrize("stub", _STUBS, ids=lambda p: p.stem)
@pytest.mark.parametrize("method", catalog.methods(kind="all"))
def test_every_method_on_every_paper_graph(method, stub):
    ex = load_example(stub)
    idx = catalog.get(method)()
    idx.build(_graph(ex))
    assert _wrong_answers(idx, ex.num_nodes, ex.ground_truth()) == []


@pytest.mark.parametrize("stub", _STUBS, ids=lambda p: p.stem)
@pytest.mark.parametrize("method", catalog.methods(kind="dynamic"))
def test_dynamic_methods_grow_and_dismantle_every_paper_graph(method, stub):
    """Insert the figure's edges one by one, then remove them in another order, checking all
    pairs after every single update (a stale index can recover by the end)."""
    ex = load_example(stub)
    idx = catalog.get(method)()
    idx.build(_graph(ex, edges=[]))
    present = []
    for e in ex.edges:
        idx.insert_edge(*e)
        present.append(e)
        assert _wrong_answers(idx, ex.num_nodes, derive_reach(ex.num_nodes, present)) == []
    for e in ex.edges[::2] + ex.edges[1::2]:
        idx.remove_edge(*e)
        present.remove(e)
        assert _wrong_answers(idx, ex.num_nodes, derive_reach(ex.num_nodes, present)) == []
