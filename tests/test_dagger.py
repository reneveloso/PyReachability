import numpy as np
import pytest
from hypothesis import example, given, settings, strategies as st

from pyreachability import Graph, catalog
from pyreachability._oracle import reachable_set
from pyreachability.static import GRAIL
from pyreachability.dynamic import Dagger
from pyreachability.dynamic import base as dyn_base


def _oracle(n, edges, u, v):
    return v in reachable_set(n, edges)[u]


def test_is_registered_as_dynamic():
    assert "dagger" in catalog.methods(kind="dynamic")
    assert "dagger" not in catalog.methods(kind="static")


def test_declares_all_four_abilities():
    assert Dagger.supports == frozenset({
        dyn_base.EDGE_INSERT, dyn_base.EDGE_DELETE,
        dyn_base.VERTEX_INSERT, dyn_base.VERTEX_DELETE,
    })
    # Like Feline-PK, DAGGER has no dedicated batch-insertion algorithm --
    # insert_edges() is the inherited loop, not a declared ability.
    assert dyn_base.EDGE_INSERT_BATCH not in Dagger.supports


def test_query_before_build_raises():
    idx = Dagger()
    with pytest.raises(RuntimeError):
        idx.query(0, 1)
    with pytest.raises(RuntimeError):
        idx.query_batch(np.array([[0, 1]], np.int32))


def test_negative_vertex_id_is_rejected():
    g = Graph.from_edges(np.array([0], np.int32), np.array([1], np.int32), num_nodes=2)
    idx = Dagger()
    idx.build(g)
    with pytest.raises(IndexError):
        idx.query(-1, 0)
    with pytest.raises(IndexError):
        idx.insert_edge(-1, 0)
    with pytest.raises(IndexError):
        idx.remove_edge(0, -1)
    with pytest.raises(IndexError):
        idx.insert_vertex(-1)
    with pytest.raises(IndexError):
        idx.remove_vertex(-1)
    with pytest.raises(IndexError):
        idx.query_batch(np.array([[0, -1]], dtype=np.int32))


def test_query_on_never_inserted_id_returns_false():
    """Regression: Dagger::reachable had no existence guard (unlike
    FelinePK::reachable), so a query against an id the index never saw fell into
    Representative::find's assert-only guard -- compiled out in a Release build --
    and silently aliased the unknown id onto whatever SCC vertex 0 belongs to via
    std::unordered_map::operator[]'s default-insert. Matches FelinePK's own contract
    (test_feline_pk.py's
    test_query_batch_has_no_upper_bound_and_tolerates_bootstrapped_vertices): an
    unknown id must resolve to False, not raise and not alias onto an unrelated
    vertex's answer."""
    g = Graph.from_edges(np.array([1], np.int32), np.array([0], np.int32), num_nodes=2)
    idx = Dagger()
    idx.build(g)
    assert idx.query(1, 0) is True     # sanity: the real edge the aliasing would hijack
    assert idx.query(1, 999) is False  # 999 was never created anywhere
    assert idx.query(1, 999) is False  # idempotent: no state pollution from the first call


def test_query_batch_matches_query_loop():
    g = Graph.from_edges(np.array([0, 1, 3], np.int32), np.array([1, 2, 4], np.int32), num_nodes=5)
    idx = Dagger()
    idx.build(g)
    idx.remove_edge(1, 2)
    idx.insert_edge(2, 3)
    pairs = [(a, b) for a in range(5) for b in range(5)]
    batch = idx.query_batch(np.array(pairs, dtype=np.int32))
    loop = [idx.query(a, b) for a, b in pairs]
    assert list(batch) == loop
    assert batch.dtype == np.bool_


@settings(max_examples=30, deadline=None)
@given(
    n=st.integers(min_value=2, max_value=6),
    ops=st.lists(
        st.tuples(st.booleans(), st.integers(0, 5), st.integers(0, 5)),
        min_size=1, max_size=15,
    ),
)
def test_query_batch_agrees_with_query_through_updates(n, ops):
    """query_batch's own marshalling (dtype casts, reshape, min-check) is a
    second crossing of the Python/C++ boundary that scalar query() does not
    exercise -- check it stays in lockstep with query() through the same
    update sequences the time-axis oracle uses."""
    idx = Dagger()
    idx.build(Graph.from_edges(np.empty(0, np.int32), np.empty(0, np.int32), num_nodes=n))
    for inserting, u, v in ops:
        if u >= n or v >= n or u == v:
            continue
        if inserting:
            idx.insert_edge(u, v)
        else:
            idx.remove_edge(u, v)
    pairs = [(a, b) for a in range(n) for b in range(n)]
    batch = idx.query_batch(np.array(pairs, dtype=np.int32))
    loop = [idx.query(a, b) for a, b in pairs]
    assert list(batch) == loop


@settings(max_examples=50, deadline=None)
@given(
    n=st.integers(min_value=2, max_value=6),
    ops=st.lists(
        st.tuples(st.booleans(), st.integers(0, 5), st.integers(0, 5)),
        min_size=1, max_size=25,
    ),
)
# Pinned regression case: build a 3-cycle {1,2,3} with a tail (0->1, 2->4),
# closed by 3->1, then remove the closing edge so the SCC splits. Random
# search can miss this shape by chance within a bounded example budget, but
# it is exactly what exercises Dagger::remove_edge's intra-SCC split path
# (relabel_split + its overflow-triggered propagate_up) -- pinning it makes
# this test's discrimination of that path deterministic, not probabilistic.
# Confirmed by mutation (task 11): commenting out the relabel_split call in
# dagger.cpp turns this exact example into an uncaught IndexError from
# remove_edge (unordered_map::at on an unlabelled new rep) every run.
@example(n=5, ops=[(True, 0, 1), (True, 1, 2), (True, 2, 3), (True, 3, 1),
                    (True, 2, 4), (False, 3, 1)])
def test_update_sequences_agree_with_the_oracle(n, ops):
    """The oracle with a time axis: re-check every pair after every update.

    ``_oracle`` recomputes reachability from scratch from the (n, edges) this
    test tracks independently -- it never reads DAGGER's SCC/union-find/label
    state, so a bug that corrupts that internal state cannot also corrupt the
    ground truth it is checked against."""
    idx = Dagger()
    idx.build(Graph.from_edges(np.empty(0, np.int32), np.empty(0, np.int32), num_nodes=n))
    edges = []
    for inserting, u, v in ops:
        if u >= n or v >= n or u == v:
            continue
        if inserting:
            idx.insert_edge(u, v)
            if (u, v) not in edges:
                edges.append((u, v))
        else:
            idx.remove_edge(u, v)
            edges = [e for e in edges if e != (u, v)]
        for a in range(n):
            for b in range(n):
                assert idx.query(a, b) == _oracle(n, edges, a, b), (
                    f"after {'insert' if inserting else 'remove'} {u}->{v}: {a}->{b}"
                )


@settings(max_examples=30, deadline=None)
@given(
    n=st.integers(min_value=2, max_value=6),
    ops=st.lists(
        st.tuples(st.booleans(), st.integers(0, 5), st.integers(0, 5)),
        min_size=1, max_size=15,
    ),
)
# Same pinned split-then-query regression case as the time-axis oracle test
# above -- see its comment for why pinning it matters.
@example(n=5, ops=[(True, 0, 1), (True, 1, 2), (True, 2, 3), (True, 3, 1),
                    (True, 2, 4), (False, 3, 1)])
def test_dagger_agrees_with_a_fresh_static_grail_after_updates(n, ops):
    """A second, independent end-to-end oracle: after a random update
    sequence, build a brand-new static GRAIL on the CURRENT graph (a plain
    Graph built from the edge list this test tracks itself -- not from
    anything DAGGER exposes) and confirm it agrees with DAGGER on every pair.

    This is independent of DAGGER's own machinery (unlike a self-consistency
    check) AND independent of the ``_oracle`` BFS used above (a different
    implementation entirely: GRAIL's Cython/C++ interval-labelling, built
    fresh from zero, with no incremental state carried over from DAGGER's
    updates). GRAIL condenses SCCs internally when built -- see
    test_grail.py's test_cycle_via_scc, which builds GRAIL directly on a
    graph containing a cycle and gets correct same-SCC answers -- so this
    works directly on cyclic and acyclic graphs alike; no explicit
    SCC-condensation step is needed here."""
    idx = Dagger()
    idx.build(Graph.from_edges(np.empty(0, np.int32), np.empty(0, np.int32), num_nodes=n))
    edges = []
    for inserting, u, v in ops:
        if u >= n or v >= n or u == v:
            continue
        if inserting:
            idx.insert_edge(u, v)
            if (u, v) not in edges:
                edges.append((u, v))
        else:
            idx.remove_edge(u, v)
            edges = [e for e in edges if e != (u, v)]

    if edges:
        src = np.array([e[0] for e in edges], dtype=np.int32)
        dst = np.array([e[1] for e in edges], dtype=np.int32)
    else:
        src = np.empty(0, np.int32)
        dst = np.empty(0, np.int32)
    grail = GRAIL()
    grail.build(Graph.from_edges(src, dst, num_nodes=n))

    for a in range(n):
        for b in range(n):
            assert idx.query(a, b) == grail.query(a, b), (
                f"DAGGER vs fresh static GRAIL disagree on {a}->{b}"
            )
