"""DAGGER: the k-dimensional relaxed-interval dynamic reachability index."""
import numpy as np

from .._core import _DaggerCore
from .. import catalog
from .base import (DynamicReachabilityIndex, EDGE_INSERT, EDGE_DELETE,
                    VERTEX_INSERT, VERTEX_DELETE)


@catalog.register
class Dagger(DynamicReachabilityIndex):
    """DAGGER: GRAIL's tree labels extended with a k-dimensional *relaxed*
    interval, maintained incrementally under graph updates.

    Like Feline-PK, DAGGER owns its own SCC condensation rather than relying on
    a one-shot Tarjan pass: an inserted edge that closes a cycle merges the
    affected components, and a removed edge that breaks one splits them. What
    sets DAGGER apart is the *relaxed* interval label — deliberately looser than
    GRAIL's tight tree interval, so that a component born from a split can keep
    sharing its former parent's coordinates instead of forcing a relabel.
    Reachability is a pruned DFS over the SCC DAG, cut wherever a branch's label
    fails to subsume the target's.

    Provenance: this is **not** one of the survey's Table 1 techniques — it is a
    preprint, H. Yıldırım, V. Chaoji, M. J. Zaki, *DAGGER: A Scalable Index for
    Reachability Queries in Large Dynamic Graphs*, arXiv:1301.0977, 2013, so it
    does not meet the survey's peer-review inclusion rule and enters, like
    Feline-PK, with its provenance declared. It was written **from the paper**;
    the authors' reference implementation (https://github.com/zakimjz/dagger-index,
    GPL v3, incompatible with this project's MIT licence) was consulted only as
    an *oracle* to check behaviour against — with the author's authorization —
    never read for its source text, and none of its code is reproduced or
    derived here.

    Examples
    --------
    >>> import numpy as np
    >>> from pyreachability import Graph
    >>> from pyreachability.dynamic import Dagger
    >>> g = Graph.from_edges(np.array([0, 1], np.int32),
    ...                      np.array([1, 2], np.int32), num_nodes=3)
    >>> idx = Dagger(); idx.build(g)
    >>> idx.query(0, 2)
    True
    >>> idx.insert_edge(2, 0)   # close the cycle 0->1->2->0
    >>> idx.query(2, 1)
    True
    >>> idx.remove_edge(0, 1)
    >>> idx.query(0, 2)
    False
    """

    name = "dagger"
    supports = frozenset({EDGE_INSERT, EDGE_DELETE, VERTEX_INSERT, VERTEX_DELETE})

    def __init__(self, d: int = 2, seed: int = 1):
        self._d = int(d)
        self._seed = int(seed)
        self._core = _DaggerCore(self._d, self._seed)
        self._built = False

    def build(self, graph) -> None:
        self._core.build(graph)
        self._built = True

    def insert_edge(self, u: int, v: int) -> None:
        self._core.insert_edge(int(u), int(v))

    def remove_edge(self, u: int, v: int) -> None:
        self._core.remove_edge(int(u), int(v))

    def insert_vertex(self, v: int) -> None:
        self._core.insert_vertex(int(v))

    def remove_vertex(self, v: int) -> None:
        self._core.remove_vertex(int(v))

    def query(self, u: int, v: int) -> bool:
        if not self._built:
            raise RuntimeError("index not built")
        return bool(self._core.query(int(u), int(v)))

    def query_batch(self, pairs) -> np.ndarray:
        if not self._built:
            raise RuntimeError("index not built")
        return self._core.query_batch(pairs)

    @property
    def index_size_bytes(self) -> int:
        """Estimated resident size of the maintained index, in bytes.

        An estimate, not a measurement: it sums the labels' payload and the
        union-find's bookkeeping, and cannot see the allocator's overhead or
        the per-node cost of the underlying hashmaps/vectors. The static half's
        figures are exact array sizes, so do not compare the two as if they
        were the same measurement.
        """
        return self._core.index_size_bytes()
