"""The update contract every dynamic method shares, checked against a plain BFS.

Vertex operations get the same treatment as edge ones: any sequence the public API accepts
must leave every pair right, after every update. The model below is the contract.
"""
import random

import numpy as np
import pytest
from hypothesis import given, settings, strategies as st

from pyreachability import Graph, catalog

METHODS = catalog.methods(kind="dynamic")
IDS = 8                       # ids the updates may use; the graph starts with fewer vertices
PAIRS = np.array([(u, v) for u in range(IDS) for v in range(IDS)], dtype=np.int32)


class Model:
    """A digraph as two sets, with reachability by search. Shares no code with the library."""

    def __init__(self, n=0, edges=()):
        self.vertices, self.edges = set(range(n)), set(edges)

    def insert_vertex(self, v):
        self.vertices.add(v)

    def insert_edge(self, u, v):
        self.vertices |= {u, v}
        self.edges.add((u, v))

    def remove_edge(self, u, v):
        self.edges.discard((u, v))

    def remove_vertex(self, v):
        self.vertices.discard(v)
        self.edges = {e for e in self.edges if v not in e}

    def relabel_positive_cut(self):
        """Feline-PK only: refreshes an accelerator, so the graph does not change."""

    def answers(self):
        reach = {}
        for s in self.vertices:
            seen, stack = {s}, [s]
            while stack:
                x = stack.pop()
                for a, b in self.edges:
                    if a == x and b not in seen:
                        seen.add(b)
                        stack.append(b)
            reach[s] = seen
        return [v in reach.get(u, ()) for u, v in PAIRS.tolist()]


def _graph(n, edges):
    e = np.array(list(edges), dtype=np.int32).reshape(-1, 2)
    return Graph.from_edges(e[:, 0], e[:, 1], num_nodes=n)


def _run(name, n, edges, updates):
    """Apply `updates`, comparing all pairs before the first one and after each."""
    idx, model = catalog.get(name)(), Model(n, edges)
    idx.build(_graph(n, edges))
    assert idx.query_batch(PAIRS).tolist() == model.answers(), "after build"
    for step, (op, *args) in enumerate(updates):
        getattr(idx, op)(*args)
        getattr(model, op)(*args)
        assert idx.query_batch(PAIRS).tolist() == model.answers(), (step, op, args)


CYCLE_AND_TAIL = [(0, 1), (1, 2), (2, 0), (2, 3)]


@pytest.mark.parametrize("name", METHODS)
@pytest.mark.parametrize("v", range(4))
def test_inserting_a_vertex_that_exists_changes_nothing(name, v):
    _run(name, 4, CYCLE_AND_TAIL, [("insert_vertex", v), ("remove_edge", 1, 2), ("insert_edge", 3, 0)])


@pytest.mark.parametrize("name", METHODS)
@pytest.mark.parametrize("v", range(4))
def test_removing_a_vertex_takes_its_edges_with_it(name, v):
    # Putting v and an old edge back exposes anything the removal left behind.
    _run(name, 4, CYCLE_AND_TAIL, [("remove_vertex", v), ("insert_vertex", v),
                                   ("insert_edge", v, (v + 1) % 4), ("insert_edge", (v + 1) % 4, v)])


@pytest.mark.parametrize("name", METHODS)
def test_removing_a_vertex_with_a_self_loop(name):
    _run(name, 3, [(0, 1), (1, 1), (1, 2)], [("remove_vertex", 1), ("insert_edge", 0, 1)])


@pytest.mark.parametrize("name", METHODS)
def test_inserting_an_edge_creates_its_missing_endpoints(name):
    _run(name, 3, [(0, 1)], [("insert_edge", 1, 7), ("insert_edge", 6, 0), ("insert_edge", 7, 6),
                             ("insert_edge", 5, 4)])


@pytest.mark.parametrize("name", METHODS)
def test_removing_what_is_not_there_changes_nothing(name):
    _run(name, 3, [(0, 1)], [("remove_vertex", 7), ("remove_edge", 0, 7), ("remove_edge", 1, 0)])


@pytest.mark.parametrize("name", METHODS)
def test_building_again_forgets_the_previous_graph(name):
    idx = catalog.get(name)()
    for n, edges in ((6, [(0, 1), (1, 2), (2, 0), (2, 5)]), (4, [(3, 2), (2, 1)]), (0, [])):
        idx.build(_graph(n, edges))
        assert idx.query_batch(PAIRS).tolist() == Model(n, edges).answers()


@pytest.mark.parametrize("name", METHODS)
@pytest.mark.parametrize("edges, updates", [
    # The update folds 0 and 4 into one component, and the edge then removed entered it
    # through the member that is not the representative.
    ([(3, 0), (0, 4), (2, 4), (4, 1)], [("insert_edge", 4, 0), ("remove_edge", 2, 4)]),
    ([(3, 0), (5, 3), (3, 1), (2, 5)], [("insert_edge", 4, 5), ("insert_edge", 1, 4),
                                        ("remove_edge", 2, 5)]),
])
def test_removing_an_edge_into_a_folded_component(name, edges, updates):
    _run(name, 6, edges, updates)


_id = st.integers(0, IDS - 1)
# Start from a graph that already has edges: what a method precomputes in build (Feline-PK's
# positive cut, DAGGER's first labels) is empty otherwise, and then nothing can go stale.
_start = st.integers(1, IDS).flatmap(lambda n: st.tuples(
    st.just(n), st.sets(st.tuples(st.integers(0, n - 1), st.integers(0, n - 1)), max_size=14)))
_edge_op = st.tuples(st.sampled_from(["insert_edge", "insert_edge", "remove_edge"]), _id, _id)
_vertex_op = st.tuples(st.sampled_from(["insert_vertex", "remove_vertex"]), _id)


@pytest.mark.parametrize("name", METHODS)
@settings(max_examples=300, deadline=None)
@given(start=_start, updates=st.lists(st.one_of(_edge_op, _edge_op, _vertex_op), max_size=40))
def test_any_update_sequence_agrees_with_the_model(name, start, updates):
    _run(name, *start, updates)


@settings(max_examples=200, deadline=None)
@given(start=_start, updates=st.lists(st.one_of(_edge_op, _edge_op, _vertex_op,
                                                st.just(("relabel_positive_cut",))), max_size=40))
def test_relabelling_the_positive_cut_never_changes_an_answer(start, updates):
    _run("feline-pk", *start, updates)


def _closure(adjacency):
    reach = adjacency | np.eye(len(adjacency), dtype=bool)
    while True:
        wider = (reach.astype(np.float32) @ reach.astype(np.float32)) > 0
        if (wider == reach).all():
            return reach
        reach = wider


@pytest.mark.parametrize("name", METHODS)
def test_random_updates_on_graphs_large_enough_to_fold_and_split(name):
    """Size matters here. A stale claim in Feline-PK's positive cut took a fold, then the loss
    of an edge into one particular absorbed member: about 3% of sequences show it on 30
    vertices with as many edges, and almost none on the 4 to 9 vertices used elsewhere."""
    n, rng = 30, random.Random(20270101)
    pairs = np.array([(u, v) for u in range(n) for v in range(n)], dtype=np.int32)
    for sequence in range(300):
        adj = np.zeros((n, n), dtype=bool)
        for _ in range(n):
            adj[rng.randrange(n), rng.randrange(n)] = True
        idx = catalog.get(name)()
        idx.build(_graph(n, np.argwhere(adj)))
        present = np.ones(n, dtype=bool)
        for step in range(60):
            kind = rng.random()
            if kind < 0.05:
                v = rng.randrange(n)
                idx.remove_vertex(v)
                adj[v, :] = adj[:, v] = present[v] = False
            elif kind < 0.5 and adj.any():
                u, v = map(int, rng.choice(np.argwhere(adj)))
                idx.remove_edge(u, v)
                adj[u, v] = False
            else:
                u, v = rng.randrange(n), rng.randrange(n)
                idx.insert_edge(u, v)
                adj[u, v] = present[u] = present[v] = True
            truth = _closure(adj) & present[:, None] & present[None, :]
            wrong = np.argwhere(idx.query_batch(pairs).reshape(n, n) != truth)
            assert not len(wrong), (sequence, step, wrong[:5].tolist())
