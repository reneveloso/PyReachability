# distutils: language = c++
# cython: language_level=3
cimport numpy as cnp
import numpy as np
import gzip
import array as _pyarray
from libcpp.vector cimport vector
from libcpp.utility cimport pair
from ._core cimport CSRGraph, vid_t, bfs_reaches, Condensation, scc_condense, Grail, Feline, PLL, TC, TreeCover, BFL, ChainCover, PReaCH, TwoHop, TFLabel, TOL, HL, OReach, ThreeHop, PathHop, Ferrari, DualLabeling, TreeSSPI, GRIPP, PathTree, IP, OptimalChainCover, FelinePK, PositiveCut, vertex_t, Dagger

cnp.import_array()


def ping():
    return "pong"


cdef class Graph:
    """A directed graph stored internally as CSR (Compressed Sparse Row).

    Build a graph with :meth:`from_edges` (NumPy arrays) or :meth:`from_file`
    (edge-list text). Self-loops are dropped and parallel edges deduplicated,
    since neither affects reachability. Vertex ids are 0-based ``int32``.

    Pass a ``Graph`` to a method's ``build`` (e.g. :class:`~pyreachability.BFSDFS`).
    """
    cdef CSRGraph* _g

    def __cinit__(self):
        self._g = NULL

    def __dealloc__(self):
        if self._g != NULL:
            del self._g

    cdef CSRGraph* _ptr(self):
        return self._g

    @staticmethod
    def from_edges(src, dst=None, num_nodes=None):
        """Build a graph from edges, in either of two forms.

        Two-array form::

            Graph.from_edges(src, dst, num_nodes)

        Single-array form (an ``(E, 2)`` array of ``[u, v]`` rows)::

            Graph.from_edges(edges, num_nodes=...)

        Parameters
        ----------
        src : array_like of int
            Either the per-edge source ids (two-array form) or, when ``dst`` is
            omitted, an ``(E, 2)`` array whose rows are ``[u, v]`` edges.
        dst : array_like of int, optional
            Per-edge destination ids (two-array form). Must have the same length
            as ``src``. Omit it to use the single-array form.
        num_nodes : int
            Number of vertices (required, keyword-friendly). All ids must lie in
            ``[0, num_nodes)``.

        Returns
        -------
        Graph

        Raises
        ------
        TypeError
            If ``num_nodes`` is not given.
        ValueError
            If ``src`` and ``dst`` have different lengths, or the single-array
            form is not shaped ``(E, 2)``.
        IndexError
            If any endpoint is outside ``[0, num_nodes)``.
        """
        if num_nodes is None:
            raise TypeError("from_edges() requires num_nodes")
        if dst is None:
            edges = np.ascontiguousarray(src, dtype=np.int32)
            if edges.ndim != 2 or edges.shape[1] != 2:
                raise ValueError(
                    "single-array form requires an (E, 2) int array; "
                    "otherwise pass both src and dst")
            src = edges[:, 0]
            dst = edges[:, 1]
        cdef cnp.ndarray[cnp.int32_t, ndim=1] s = np.ascontiguousarray(src, dtype=np.int32)
        cdef cnp.ndarray[cnp.int32_t, ndim=1] d = np.ascontiguousarray(dst, dtype=np.int32)
        if s.shape[0] != d.shape[0]:
            raise ValueError("src and dst must have equal length")
        cdef int n = int(num_nodes)
        cdef Py_ssize_t m = s.shape[0], i
        for i in range(m):
            if s[i] < 0 or s[i] >= n or d[i] < 0 or d[i] >= n:
                raise IndexError("edge endpoint out of range [0, num_nodes)")
        cdef vector[vid_t] cs, cd
        cs.reserve(m); cd.reserve(m)
        for i in range(m):
            cs.push_back(s[i]); cd.push_back(d[i])
        cdef Graph g = Graph()
        g._g = new CSRGraph(n, cs, cd)
        return g

    @staticmethod
    def from_file(path, fmt="edgelist"):
        """Build a graph by reading it from a file.

        Files ending in ``.gz`` are transparently decompressed.

        Parameters
        ----------
        path : str
            Path to the file (optionally gzipped).
        fmt : str, optional
            Input format:

            - ``"edgelist"`` (default): one edge per line as ``u v``
              (whitespace-separated). Blank lines and ``#`` comments are
              ignored; ``num_nodes`` is inferred as ``max(id) + 1``.
            - ``"gra"``: the GRAIL/GREACH adjacency format — an optional
              ``graph_for_greach`` header line, then the vertex count, then
              one line per vertex ``id: succ1 succ2 ... #``. The declared
              vertex count is used (so isolated/sink vertices are kept).

        Returns
        -------
        Graph

        Raises
        ------
        ValueError
            If ``fmt`` is unsupported, or the file is malformed.
        """
        opener = gzip.open if str(path).endswith(".gz") else open
        if fmt == "edgelist":
            srcs = []; dsts = []; n = 0
            with opener(path, "rt") as fh:
                for lineno, raw in enumerate(fh, start=1):
                    line = raw.strip()
                    if not line or line.startswith("#"):
                        continue
                    parts = line.split()
                    if len(parts) < 2:
                        raise ValueError(f"malformed edge at line {lineno}: {raw!r}")
                    try:
                        u = int(parts[0]); v = int(parts[1])
                    except ValueError:
                        raise ValueError(f"malformed edge at line {lineno}: {raw!r}")
                    srcs.append(u); dsts.append(v)
                    n = max(n, u + 1, v + 1)
            return Graph.from_edges(np.asarray(srcs, dtype=np.int32),
                                    np.asarray(dsts, dtype=np.int32), num_nodes=n)
        elif fmt == "gra":
            # array('i') keeps memory compact on the large graphs this format is used for.
            srcs = _pyarray.array("i"); dsts = _pyarray.array("i")
            n = -1
            with opener(path, "rt") as fh:
                for raw in fh:
                    line = raw.strip()
                    if not line:
                        continue
                    if n < 0:
                        if line.isdigit():        # vertex count
                            n = int(line)
                        # else: header marker (e.g. "graph_for_greach") -> skip
                        continue
                    head, sep, rest = line.partition(":")
                    if not sep:
                        continue
                    try:
                        u = int(head)
                    except ValueError:
                        raise ValueError(f"malformed .gra adjacency line: {raw!r}")
                    for tok in rest.split():
                        if tok == "#":
                            break
                        srcs.append(u); dsts.append(int(tok))
            if n < 0:
                raise ValueError("missing vertex count in .gra file")
            return Graph.from_edges(np.frombuffer(srcs, dtype=np.int32),
                                    np.frombuffer(dsts, dtype=np.int32), num_nodes=n)
        else:
            raise ValueError(f"unsupported fmt: {fmt!r}")

    def to_edges(self):
        """Return the graph's edges as two int32 arrays ``(src, dst)``.

        Reconstructed from the internal CSR, so edges are deduplicated, free of
        self-loops, and grouped/sorted by source. Inverse of :meth:`from_edges`.

        Returns
        -------
        tuple of numpy.ndarray
            ``(src, dst)``, each of length ``num_edges`` and dtype ``int32``.
        """
        cdef int n = self._g.num_nodes()
        cdef size_t m = self._g.num_edges()
        cdef cnp.ndarray[cnp.int32_t, ndim=1] src = np.empty(m, dtype=np.int32)
        cdef cnp.ndarray[cnp.int32_t, ndim=1] dst = np.empty(m, dtype=np.int32)
        cdef size_t idx = 0
        cdef int u
        cdef const vid_t* it
        cdef const vid_t* end
        for u in range(n):
            it = self._g.out_begin(u)
            end = self._g.out_end(u)
            while it != end:
                src[idx] = u
                dst[idx] = it[0]
                it += 1
                idx += 1
        return src, dst

    @property
    def num_nodes(self):
        """int: Number of vertices in the graph."""
        return self._g.num_nodes()

    @property
    def num_edges(self):
        """int: Number of edges after dropping self-loops and duplicates."""
        return self._g.num_edges()


cdef class _BFSDFSCore:
    cdef Graph _graph

    def __cinit__(self):
        self._graph = None

    def build(self, Graph graph):
        self._graph = graph

    def query(self, int u, int v):
        if self._graph is None:
            raise RuntimeError("index not built")
        cdef int n = self._graph._g.num_nodes()
        if u < 0 or u >= n or v < 0 or v >= n:
            raise IndexError("vertex id out of range")
        return bfs_reaches(self._graph._g[0], u, v)

    def query_batch(self, pairs):
        if self._graph is None:
            raise RuntimeError("index not built")
        cdef cnp.ndarray[cnp.int32_t, ndim=2, mode="c"] p = \
            np.ascontiguousarray(pairs, dtype=np.int32).reshape(-1, 2)
        cdef Py_ssize_t m = p.shape[0], i
        cdef cnp.ndarray[cnp.uint8_t, ndim=1] out = np.empty(m, dtype=np.uint8)
        cdef int n = self._graph._g.num_nodes()
        if m and (int(p.min()) < 0 or int(p.max()) >= n):
            raise IndexError("vertex id out of range")
        cdef cnp.int32_t[:, ::1] pv = p
        cdef cnp.uint8_t[::1] ov = out
        cdef CSRGraph* g = self._graph._g
        with nogil:
            for i in range(m):
                ov[i] = 1 if bfs_reaches(g[0], pv[i, 0], pv[i, 1]) else 0
        return out.view(np.bool_)


cdef class _GRAILCore:
    cdef Grail* _grail
    cdef vector[vid_t] _comp
    cdef int _d
    cdef unsigned int _seed
    cdef bint _bidir
    cdef bint _built

    def __cinit__(self, int d=5, unsigned int seed=1, bint bidirectional=False):
        self._grail = new Grail()
        self._d = d
        self._seed = seed
        self._bidir = bidirectional
        self._built = False

    def __dealloc__(self):
        if self._grail != NULL:
            del self._grail

    def build(self, Graph graph):
        cdef Condensation cond = scc_condense(graph._g[0])
        self._comp = cond.comp
        self._grail.build(cond.dag, self._d, self._seed, self._bidir)
        self._built = True

    def query(self, int u, int v):
        if not self._built:
            raise RuntimeError("index not built")
        cdef int n = <int>self._comp.size()
        if u < 0 or u >= n or v < 0 or v >= n:
            raise IndexError("vertex id out of range")
        cdef vid_t cu = self._comp[u]
        cdef vid_t cv = self._comp[v]
        if cu == cv:
            return True
        return self._grail.reaches(cu, cv)

    def query_batch(self, pairs):
        if not self._built:
            raise RuntimeError("index not built")
        cdef cnp.ndarray[cnp.int32_t, ndim=2, mode="c"] p = \
            np.ascontiguousarray(pairs, dtype=np.int32).reshape(-1, 2)
        cdef Py_ssize_t m = p.shape[0], i
        cdef cnp.ndarray[cnp.uint8_t, ndim=1] out = np.empty(m, dtype=np.uint8)
        cdef int n = <int>self._comp.size()
        if m and (int(p.min()) < 0 or int(p.max()) >= n):
            raise IndexError("vertex id out of range")
        cdef cnp.int32_t[:, ::1] pv = p
        cdef cnp.uint8_t[::1] ov = out
        cdef vector[vid_t]* comp = &self._comp
        cdef Grail* gr = self._grail
        cdef vid_t cu, cv
        with nogil:
            for i in range(m):
                cu = comp[0][pv[i, 0]]; cv = comp[0][pv[i, 1]]
                if cu == cv:
                    ov[i] = 1
                else:
                    ov[i] = 1 if gr.reaches(cu, cv) else 0
        return out.view(np.bool_)

    def index_size_bytes(self):
        return self._grail.index_size_bytes() + self._comp.size() * sizeof(int)


cdef class _FelineCore:
    cdef Feline* _feline
    cdef vector[vid_t] _comp
    cdef bint _bidir
    cdef bint _built

    def __cinit__(self, bint bidirectional=False):
        self._feline = new Feline()
        self._bidir = bidirectional
        self._built = False

    def __dealloc__(self):
        if self._feline != NULL:
            del self._feline

    def build(self, Graph graph):
        cdef Condensation cond = scc_condense(graph._g[0])
        self._comp = cond.comp
        self._feline.build(cond.dag, self._bidir)
        self._built = True

    def query(self, int u, int v):
        if not self._built:
            raise RuntimeError("index not built")
        cdef int n = <int>self._comp.size()
        if u < 0 or u >= n or v < 0 or v >= n:
            raise IndexError("vertex id out of range")
        cdef vid_t cu = self._comp[u]
        cdef vid_t cv = self._comp[v]
        if cu == cv:
            return True
        return self._feline.reaches(cu, cv)

    def query_batch(self, pairs):
        if not self._built:
            raise RuntimeError("index not built")
        cdef cnp.ndarray[cnp.int32_t, ndim=2, mode="c"] p = \
            np.ascontiguousarray(pairs, dtype=np.int32).reshape(-1, 2)
        cdef Py_ssize_t m = p.shape[0], i
        cdef cnp.ndarray[cnp.uint8_t, ndim=1] out = np.empty(m, dtype=np.uint8)
        cdef int n = <int>self._comp.size()
        if m and (int(p.min()) < 0 or int(p.max()) >= n):
            raise IndexError("vertex id out of range")
        cdef cnp.int32_t[:, ::1] pv = p
        cdef cnp.uint8_t[::1] ov = out
        cdef vector[vid_t]* comp = &self._comp
        cdef Feline* fe = self._feline
        cdef vid_t cu, cv
        with nogil:
            for i in range(m):
                cu = comp[0][pv[i, 0]]; cv = comp[0][pv[i, 1]]
                if cu == cv:
                    ov[i] = 1
                else:
                    ov[i] = 1 if fe.reaches(cu, cv) else 0
        return out.view(np.bool_)

    def index_size_bytes(self):
        return self._feline.index_size_bytes() + self._comp.size() * sizeof(int)


cdef class _PLLCore:
    cdef PLL* _pll
    cdef vector[vid_t] _comp
    cdef bint _built

    def __cinit__(self):
        self._pll = new PLL()
        self._built = False

    def __dealloc__(self):
        if self._pll != NULL:
            del self._pll

    def build(self, Graph graph):
        cdef Condensation cond = scc_condense(graph._g[0])
        self._comp = cond.comp
        self._pll.build(cond.dag)
        self._built = True

    def query(self, int u, int v):
        if not self._built:
            raise RuntimeError("index not built")
        cdef int n = <int>self._comp.size()
        if u < 0 or u >= n or v < 0 or v >= n:
            raise IndexError("vertex id out of range")
        cdef vid_t cu = self._comp[u]
        cdef vid_t cv = self._comp[v]
        if cu == cv:
            return True
        return self._pll.query(cu, cv)

    def query_batch(self, pairs):
        if not self._built:
            raise RuntimeError("index not built")
        cdef cnp.ndarray[cnp.int32_t, ndim=2, mode="c"] p = \
            np.ascontiguousarray(pairs, dtype=np.int32).reshape(-1, 2)
        cdef Py_ssize_t m = p.shape[0], i
        cdef cnp.ndarray[cnp.uint8_t, ndim=1] out = np.empty(m, dtype=np.uint8)
        cdef int n = <int>self._comp.size()
        if m and (int(p.min()) < 0 or int(p.max()) >= n):
            raise IndexError("vertex id out of range")
        cdef cnp.int32_t[:, ::1] pv = p
        cdef cnp.uint8_t[::1] ov = out
        cdef vector[vid_t]* comp = &self._comp
        cdef PLL* pl = self._pll
        cdef vid_t cu, cv
        with nogil:
            for i in range(m):
                cu = comp[0][pv[i, 0]]; cv = comp[0][pv[i, 1]]
                if cu == cv:
                    ov[i] = 1
                else:
                    ov[i] = 1 if pl.query(cu, cv) else 0
        return out.view(np.bool_)

    def index_size_bytes(self):
        return self._pll.index_size_bytes() + self._comp.size() * sizeof(int)


cdef class _TCCore:
    cdef TC* _tc
    cdef vector[vid_t] _comp
    cdef bint _built

    def __cinit__(self):
        self._tc = new TC()
        self._built = False

    def __dealloc__(self):
        if self._tc != NULL:
            del self._tc

    def build(self, Graph graph):
        cdef Condensation cond = scc_condense(graph._g[0])
        self._comp = cond.comp
        self._tc.build(cond.dag)
        self._built = True

    def query(self, int u, int v):
        if not self._built:
            raise RuntimeError("index not built")
        cdef int n = <int>self._comp.size()
        if u < 0 or u >= n or v < 0 or v >= n:
            raise IndexError("vertex id out of range")
        cdef vid_t cu = self._comp[u]
        cdef vid_t cv = self._comp[v]
        if cu == cv:
            return True
        return self._tc.query(cu, cv)

    def query_batch(self, pairs):
        if not self._built:
            raise RuntimeError("index not built")
        cdef cnp.ndarray[cnp.int32_t, ndim=2, mode="c"] p = \
            np.ascontiguousarray(pairs, dtype=np.int32).reshape(-1, 2)
        cdef Py_ssize_t m = p.shape[0], i
        cdef cnp.ndarray[cnp.uint8_t, ndim=1] out = np.empty(m, dtype=np.uint8)
        cdef int n = <int>self._comp.size()
        if m and (int(p.min()) < 0 or int(p.max()) >= n):
            raise IndexError("vertex id out of range")
        cdef cnp.int32_t[:, ::1] pv = p
        cdef cnp.uint8_t[::1] ov = out
        cdef vector[vid_t]* comp = &self._comp
        cdef TC* tc = self._tc
        cdef vid_t cu, cv
        with nogil:
            for i in range(m):
                cu = comp[0][pv[i, 0]]; cv = comp[0][pv[i, 1]]
                if cu == cv:
                    ov[i] = 1
                else:
                    ov[i] = 1 if tc.query(cu, cv) else 0
        return out.view(np.bool_)

    def index_size_bytes(self):
        return self._tc.index_size_bytes() + self._comp.size() * sizeof(int)


cdef class _TreeCoverCore:
    cdef TreeCover* _tcv
    cdef vector[vid_t] _comp
    cdef bint _built

    def __cinit__(self):
        self._tcv = new TreeCover()
        self._built = False

    def __dealloc__(self):
        if self._tcv != NULL:
            del self._tcv

    def build(self, Graph graph):
        cdef Condensation cond = scc_condense(graph._g[0])
        self._comp = cond.comp
        self._tcv.build(cond.dag)
        self._built = True

    def query(self, int u, int v):
        if not self._built:
            raise RuntimeError("index not built")
        cdef int n = <int>self._comp.size()
        if u < 0 or u >= n or v < 0 or v >= n:
            raise IndexError("vertex id out of range")
        cdef vid_t cu = self._comp[u]
        cdef vid_t cv = self._comp[v]
        if cu == cv:
            return True
        return self._tcv.query(cu, cv)

    def query_batch(self, pairs):
        if not self._built:
            raise RuntimeError("index not built")
        cdef cnp.ndarray[cnp.int32_t, ndim=2, mode="c"] p = \
            np.ascontiguousarray(pairs, dtype=np.int32).reshape(-1, 2)
        cdef Py_ssize_t m = p.shape[0], i
        cdef cnp.ndarray[cnp.uint8_t, ndim=1] out = np.empty(m, dtype=np.uint8)
        cdef int n = <int>self._comp.size()
        if m and (int(p.min()) < 0 or int(p.max()) >= n):
            raise IndexError("vertex id out of range")
        cdef cnp.int32_t[:, ::1] pv = p
        cdef cnp.uint8_t[::1] ov = out
        cdef vector[vid_t]* comp = &self._comp
        cdef TreeCover* tcv = self._tcv
        cdef vid_t cu, cv
        with nogil:
            for i in range(m):
                cu = comp[0][pv[i, 0]]; cv = comp[0][pv[i, 1]]
                if cu == cv:
                    ov[i] = 1
                else:
                    ov[i] = 1 if tcv.query(cu, cv) else 0
        return out.view(np.bool_)

    def index_size_bytes(self):
        return self._tcv.index_size_bytes() + self._comp.size() * sizeof(int)


cdef class _BFLCore:
    cdef BFL* _bfl
    cdef vector[vid_t] _comp
    cdef int _k
    cdef unsigned int _seed
    cdef bint _built

    def __cinit__(self, int k=5, unsigned int seed=1):
        self._bfl = new BFL()
        self._k = k
        self._seed = seed
        self._built = False

    def __dealloc__(self):
        if self._bfl != NULL:
            del self._bfl

    def build(self, Graph graph):
        cdef Condensation cond = scc_condense(graph._g[0])
        self._comp = cond.comp
        self._bfl.build(cond.dag, self._k, self._seed)
        self._built = True

    def query(self, int u, int v):
        if not self._built:
            raise RuntimeError("index not built")
        cdef int n = <int>self._comp.size()
        if u < 0 or u >= n or v < 0 or v >= n:
            raise IndexError("vertex id out of range")
        cdef vid_t cu = self._comp[u]
        cdef vid_t cv = self._comp[v]
        if cu == cv:
            return True
        return self._bfl.reaches(cu, cv)

    def query_batch(self, pairs):
        if not self._built:
            raise RuntimeError("index not built")
        cdef cnp.ndarray[cnp.int32_t, ndim=2, mode="c"] p = \
            np.ascontiguousarray(pairs, dtype=np.int32).reshape(-1, 2)
        cdef Py_ssize_t m = p.shape[0], i
        cdef cnp.ndarray[cnp.uint8_t, ndim=1] out = np.empty(m, dtype=np.uint8)
        cdef int n = <int>self._comp.size()
        if m and (int(p.min()) < 0 or int(p.max()) >= n):
            raise IndexError("vertex id out of range")
        cdef cnp.int32_t[:, ::1] pv = p
        cdef cnp.uint8_t[::1] ov = out
        cdef vector[vid_t]* comp = &self._comp
        cdef BFL* bl = self._bfl
        cdef vid_t cu, cv
        with nogil:
            for i in range(m):
                cu = comp[0][pv[i, 0]]; cv = comp[0][pv[i, 1]]
                if cu == cv:
                    ov[i] = 1
                else:
                    ov[i] = 1 if bl.reaches(cu, cv) else 0
        return out.view(np.bool_)

    def index_size_bytes(self):
        return self._bfl.index_size_bytes() + self._comp.size() * sizeof(int)


cdef class _ChainCoverCore:
    cdef ChainCover* _cc
    cdef vector[vid_t] _comp
    cdef bint _built

    def __cinit__(self):
        self._cc = new ChainCover()
        self._built = False

    def __dealloc__(self):
        if self._cc != NULL:
            del self._cc

    def build(self, Graph graph):
        cdef Condensation cond = scc_condense(graph._g[0])
        self._comp = cond.comp
        self._cc.build(cond.dag)
        self._built = True

    def query(self, int u, int v):
        if not self._built:
            raise RuntimeError("index not built")
        cdef int n = <int>self._comp.size()
        if u < 0 or u >= n or v < 0 or v >= n:
            raise IndexError("vertex id out of range")
        cdef vid_t cu = self._comp[u]
        cdef vid_t cv = self._comp[v]
        if cu == cv:
            return True
        return self._cc.query(cu, cv)

    def query_batch(self, pairs):
        if not self._built:
            raise RuntimeError("index not built")
        cdef cnp.ndarray[cnp.int32_t, ndim=2, mode="c"] p = \
            np.ascontiguousarray(pairs, dtype=np.int32).reshape(-1, 2)
        cdef Py_ssize_t m = p.shape[0], i
        cdef cnp.ndarray[cnp.uint8_t, ndim=1] out = np.empty(m, dtype=np.uint8)
        cdef int n = <int>self._comp.size()
        if m and (int(p.min()) < 0 or int(p.max()) >= n):
            raise IndexError("vertex id out of range")
        cdef cnp.int32_t[:, ::1] pv = p
        cdef cnp.uint8_t[::1] ov = out
        cdef vector[vid_t]* comp = &self._comp
        cdef ChainCover* cc = self._cc
        cdef vid_t cu, cv
        with nogil:
            for i in range(m):
                cu = comp[0][pv[i, 0]]; cv = comp[0][pv[i, 1]]
                if cu == cv:
                    ov[i] = 1
                else:
                    ov[i] = 1 if cc.query(cu, cv) else 0
        return out.view(np.bool_)

    def index_size_bytes(self):
        return self._cc.index_size_bytes() + self._comp.size() * sizeof(int)


cdef class _PReaCHCore:
    cdef PReaCH* _pr
    cdef vector[vid_t] _comp
    cdef bint _built

    def __cinit__(self):
        self._pr = new PReaCH()
        self._built = False

    def __dealloc__(self):
        if self._pr != NULL:
            del self._pr

    def build(self, Graph graph):
        cdef Condensation cond = scc_condense(graph._g[0])
        self._comp = cond.comp
        self._pr.build(cond.dag)
        self._built = True

    def query(self, int u, int v):
        if not self._built:
            raise RuntimeError("index not built")
        cdef int n = <int>self._comp.size()
        if u < 0 or u >= n or v < 0 or v >= n:
            raise IndexError("vertex id out of range")
        cdef vid_t cu = self._comp[u]
        cdef vid_t cv = self._comp[v]
        if cu == cv:
            return True
        return self._pr.reaches(cu, cv)

    def query_batch(self, pairs):
        if not self._built:
            raise RuntimeError("index not built")
        cdef cnp.ndarray[cnp.int32_t, ndim=2, mode="c"] p = \
            np.ascontiguousarray(pairs, dtype=np.int32).reshape(-1, 2)
        cdef Py_ssize_t m = p.shape[0], i
        cdef cnp.ndarray[cnp.uint8_t, ndim=1] out = np.empty(m, dtype=np.uint8)
        cdef int n = <int>self._comp.size()
        if m and (int(p.min()) < 0 or int(p.max()) >= n):
            raise IndexError("vertex id out of range")
        cdef cnp.int32_t[:, ::1] pv = p
        cdef cnp.uint8_t[::1] ov = out
        cdef vector[vid_t]* comp = &self._comp
        cdef PReaCH* pr = self._pr
        cdef vid_t cu, cv
        with nogil:
            for i in range(m):
                cu = comp[0][pv[i, 0]]; cv = comp[0][pv[i, 1]]
                if cu == cv:
                    ov[i] = 1
                else:
                    ov[i] = 1 if pr.reaches(cu, cv) else 0
        return out.view(np.bool_)

    def index_size_bytes(self):
        return self._pr.index_size_bytes() + self._comp.size() * sizeof(int)


cdef class _TwoHopCore:
    cdef TwoHop* _th
    cdef vector[vid_t] _comp
    cdef bint _built

    def __cinit__(self):
        self._th = new TwoHop()
        self._built = False

    def __dealloc__(self):
        if self._th != NULL:
            del self._th

    def build(self, Graph graph):
        cdef Condensation cond = scc_condense(graph._g[0])
        self._comp = cond.comp
        self._th.build(cond.dag)
        self._built = True

    def query(self, int u, int v):
        if not self._built:
            raise RuntimeError("index not built")
        cdef int n = <int>self._comp.size()
        if u < 0 or u >= n or v < 0 or v >= n:
            raise IndexError("vertex id out of range")
        cdef vid_t cu = self._comp[u]
        cdef vid_t cv = self._comp[v]
        if cu == cv:
            return True
        return self._th.query(cu, cv)

    def query_batch(self, pairs):
        if not self._built:
            raise RuntimeError("index not built")
        cdef cnp.ndarray[cnp.int32_t, ndim=2, mode="c"] p = \
            np.ascontiguousarray(pairs, dtype=np.int32).reshape(-1, 2)
        cdef Py_ssize_t m = p.shape[0], i
        cdef cnp.ndarray[cnp.uint8_t, ndim=1] out = np.empty(m, dtype=np.uint8)
        cdef int n = <int>self._comp.size()
        if m and (int(p.min()) < 0 or int(p.max()) >= n):
            raise IndexError("vertex id out of range")
        cdef cnp.int32_t[:, ::1] pv = p
        cdef cnp.uint8_t[::1] ov = out
        cdef vector[vid_t]* comp = &self._comp
        cdef TwoHop* th = self._th
        cdef vid_t cu, cv
        with nogil:
            for i in range(m):
                cu = comp[0][pv[i, 0]]; cv = comp[0][pv[i, 1]]
                if cu == cv:
                    ov[i] = 1
                else:
                    ov[i] = 1 if th.query(cu, cv) else 0
        return out.view(np.bool_)

    def index_size_bytes(self):
        return self._th.index_size_bytes() + self._comp.size() * sizeof(int)


cdef class _TFLabelCore:
    cdef TFLabel* _tf
    cdef vector[vid_t] _comp
    cdef bint _built

    def __cinit__(self):
        self._tf = new TFLabel()
        self._built = False

    def __dealloc__(self):
        if self._tf != NULL:
            del self._tf

    def build(self, Graph graph):
        cdef Condensation cond = scc_condense(graph._g[0])
        self._comp = cond.comp
        self._tf.build(cond.dag)
        self._built = True

    def query(self, int u, int v):
        if not self._built:
            raise RuntimeError("index not built")
        cdef int n = <int>self._comp.size()
        if u < 0 or u >= n or v < 0 or v >= n:
            raise IndexError("vertex id out of range")
        cdef vid_t cu = self._comp[u]
        cdef vid_t cv = self._comp[v]
        if cu == cv:
            return True
        return self._tf.query(cu, cv)

    def query_batch(self, pairs):
        if not self._built:
            raise RuntimeError("index not built")
        cdef cnp.ndarray[cnp.int32_t, ndim=2, mode="c"] p = \
            np.ascontiguousarray(pairs, dtype=np.int32).reshape(-1, 2)
        cdef Py_ssize_t m = p.shape[0], i
        cdef cnp.ndarray[cnp.uint8_t, ndim=1] out = np.empty(m, dtype=np.uint8)
        cdef int n = <int>self._comp.size()
        if m and (int(p.min()) < 0 or int(p.max()) >= n):
            raise IndexError("vertex id out of range")
        cdef cnp.int32_t[:, ::1] pv = p
        cdef cnp.uint8_t[::1] ov = out
        cdef vector[vid_t]* comp = &self._comp
        cdef TFLabel* tf = self._tf
        cdef vid_t cu, cv
        with nogil:
            for i in range(m):
                cu = comp[0][pv[i, 0]]; cv = comp[0][pv[i, 1]]
                if cu == cv:
                    ov[i] = 1
                else:
                    ov[i] = 1 if tf.query(cu, cv) else 0
        return out.view(np.bool_)

    def index_size_bytes(self):
        return self._tf.index_size_bytes() + self._comp.size() * sizeof(int)


cdef class _TOLCore:
    cdef TOL* _to
    cdef vector[vid_t] _comp
    cdef bint _built

    def __cinit__(self):
        self._to = new TOL()
        self._built = False

    def __dealloc__(self):
        if self._to != NULL:
            del self._to

    def build(self, Graph graph):
        cdef Condensation cond = scc_condense(graph._g[0])
        self._comp = cond.comp
        self._to.build(cond.dag)
        self._built = True

    def query(self, int u, int v):
        if not self._built:
            raise RuntimeError("index not built")
        cdef int n = <int>self._comp.size()
        if u < 0 or u >= n or v < 0 or v >= n:
            raise IndexError("vertex id out of range")
        cdef vid_t cu = self._comp[u]
        cdef vid_t cv = self._comp[v]
        if cu == cv:
            return True
        return self._to.query(cu, cv)

    def query_batch(self, pairs):
        if not self._built:
            raise RuntimeError("index not built")
        cdef cnp.ndarray[cnp.int32_t, ndim=2, mode="c"] p = \
            np.ascontiguousarray(pairs, dtype=np.int32).reshape(-1, 2)
        cdef Py_ssize_t m = p.shape[0], i
        cdef cnp.ndarray[cnp.uint8_t, ndim=1] out = np.empty(m, dtype=np.uint8)
        cdef int n = <int>self._comp.size()
        if m and (int(p.min()) < 0 or int(p.max()) >= n):
            raise IndexError("vertex id out of range")
        cdef cnp.int32_t[:, ::1] pv = p
        cdef cnp.uint8_t[::1] ov = out
        cdef vector[vid_t]* comp = &self._comp
        cdef TOL* to = self._to
        cdef vid_t cu, cv
        with nogil:
            for i in range(m):
                cu = comp[0][pv[i, 0]]; cv = comp[0][pv[i, 1]]
                if cu == cv:
                    ov[i] = 1
                else:
                    ov[i] = 1 if to.query(cu, cv) else 0
        return out.view(np.bool_)

    def index_size_bytes(self):
        return self._to.index_size_bytes() + self._comp.size() * sizeof(int)


cdef class _HLCore:
    cdef HL* _hl
    cdef vector[vid_t] _comp
    cdef bint _built
    cdef int _eps

    def __cinit__(self, int eps=2):
        self._hl = new HL()
        self._built = False
        self._eps = eps

    def __dealloc__(self):
        if self._hl != NULL:
            del self._hl

    def build(self, Graph graph):
        cdef Condensation cond = scc_condense(graph._g[0])
        self._comp = cond.comp
        self._hl.build(cond.dag, self._eps)
        self._built = True

    def query(self, int u, int v):
        if not self._built:
            raise RuntimeError("index not built")
        cdef int n = <int>self._comp.size()
        if u < 0 or u >= n or v < 0 or v >= n:
            raise IndexError("vertex id out of range")
        cdef vid_t cu = self._comp[u]
        cdef vid_t cv = self._comp[v]
        if cu == cv:
            return True
        return self._hl.query(cu, cv)

    def query_batch(self, pairs):
        if not self._built:
            raise RuntimeError("index not built")
        cdef cnp.ndarray[cnp.int32_t, ndim=2, mode="c"] p = \
            np.ascontiguousarray(pairs, dtype=np.int32).reshape(-1, 2)
        cdef Py_ssize_t m = p.shape[0], i
        cdef cnp.ndarray[cnp.uint8_t, ndim=1] out = np.empty(m, dtype=np.uint8)
        cdef int n = <int>self._comp.size()
        if m and (int(p.min()) < 0 or int(p.max()) >= n):
            raise IndexError("vertex id out of range")
        cdef cnp.int32_t[:, ::1] pv = p
        cdef cnp.uint8_t[::1] ov = out
        cdef vector[vid_t]* comp = &self._comp
        cdef HL* hl = self._hl
        cdef vid_t cu, cv
        with nogil:
            for i in range(m):
                cu = comp[0][pv[i, 0]]; cv = comp[0][pv[i, 1]]
                if cu == cv:
                    ov[i] = 1
                else:
                    ov[i] = 1 if hl.query(cu, cv) else 0
        return out.view(np.bool_)

    def index_size_bytes(self):
        return self._hl.index_size_bytes() + self._comp.size() * sizeof(int)

    def labels(self):
        """(comp, Lin_lists, Lout_lists) — labels are in condensed-DAG id space."""
        if not self._built:
            raise RuntimeError("index not built")
        cdef const TwoHopLabels* L = &self._hl.labels()
        cdef Py_ssize_t n_comp = L.Lout.size()
        cdef Py_ssize_t c
        lin = [set(L.Lin[c]) for c in range(n_comp)]
        lout = [set(L.Lout[c]) for c in range(n_comp)]
        comp = np.asarray([self._comp[i] for i in range(self._comp.size())],
                          dtype=np.int32)
        return comp, lin, lout


cdef class _OReachCore:
    cdef OReach* _or
    cdef vector[vid_t] _comp
    cdef int _k
    cdef int _p
    cdef int _h
    cdef int _t
    cdef unsigned int _seed
    cdef bint _built

    def __cinit__(self, int k=16, int p=75, int h=8, int t=4, unsigned int seed=1):
        self._or = new OReach()
        self._k = k
        self._p = p
        self._h = h
        self._t = t
        self._seed = seed
        self._built = False

    def __dealloc__(self):
        if self._or != NULL:
            del self._or

    def build(self, Graph graph):
        cdef Condensation cond = scc_condense(graph._g[0])
        self._comp = cond.comp
        self._or.build(cond.dag, self._k, self._p, self._h, self._t, self._seed)
        self._built = True

    def query(self, int u, int v):
        if not self._built:
            raise RuntimeError("index not built")
        cdef int n = <int>self._comp.size()
        if u < 0 or u >= n or v < 0 or v >= n:
            raise IndexError("vertex id out of range")
        cdef vid_t cu = self._comp[u]
        cdef vid_t cv = self._comp[v]
        if cu == cv:
            return True
        return self._or.reaches(cu, cv)

    def query_batch(self, pairs):
        if not self._built:
            raise RuntimeError("index not built")
        cdef cnp.ndarray[cnp.int32_t, ndim=2, mode="c"] p = \
            np.ascontiguousarray(pairs, dtype=np.int32).reshape(-1, 2)
        cdef Py_ssize_t m = p.shape[0], i
        cdef cnp.ndarray[cnp.uint8_t, ndim=1] out = np.empty(m, dtype=np.uint8)
        cdef int n = <int>self._comp.size()
        if m and (int(p.min()) < 0 or int(p.max()) >= n):
            raise IndexError("vertex id out of range")
        cdef cnp.int32_t[:, ::1] pv = p
        cdef cnp.uint8_t[::1] ov = out
        cdef vector[vid_t]* comp = &self._comp
        cdef OReach* orr = self._or
        cdef vid_t cu, cv
        with nogil:
            for i in range(m):
                cu = comp[0][pv[i, 0]]; cv = comp[0][pv[i, 1]]
                if cu == cv:
                    ov[i] = 1
                else:
                    ov[i] = 1 if orr.reaches(cu, cv) else 0
        return out.view(np.bool_)

    def index_size_bytes(self):
        return self._or.index_size_bytes() + self._comp.size() * sizeof(int)


cdef class _ThreeHopCore:
    cdef ThreeHop* _th
    cdef vector[vid_t] _comp
    cdef bint _built

    def __cinit__(self):
        self._th = new ThreeHop()
        self._built = False

    def __dealloc__(self):
        if self._th != NULL:
            del self._th

    def build(self, Graph graph):
        cdef Condensation cond = scc_condense(graph._g[0])
        self._comp = cond.comp
        self._th.build(cond.dag)
        self._built = True

    def query(self, int u, int v):
        if not self._built:
            raise RuntimeError("index not built")
        cdef int n = <int>self._comp.size()
        if u < 0 or u >= n or v < 0 or v >= n:
            raise IndexError("vertex id out of range")
        cdef vid_t cu = self._comp[u]
        cdef vid_t cv = self._comp[v]
        if cu == cv:
            return True
        return self._th.query(cu, cv)

    def query_batch(self, pairs):
        if not self._built:
            raise RuntimeError("index not built")
        cdef cnp.ndarray[cnp.int32_t, ndim=2, mode="c"] p = \
            np.ascontiguousarray(pairs, dtype=np.int32).reshape(-1, 2)
        cdef Py_ssize_t m = p.shape[0], i
        cdef cnp.ndarray[cnp.uint8_t, ndim=1] out = np.empty(m, dtype=np.uint8)
        cdef int n = <int>self._comp.size()
        if m and (int(p.min()) < 0 or int(p.max()) >= n):
            raise IndexError("vertex id out of range")
        cdef cnp.int32_t[:, ::1] pv = p
        cdef cnp.uint8_t[::1] ov = out
        cdef vector[vid_t]* comp = &self._comp
        cdef ThreeHop* th = self._th
        cdef vid_t cu, cv
        with nogil:
            for i in range(m):
                cu = comp[0][pv[i, 0]]; cv = comp[0][pv[i, 1]]
                if cu == cv:
                    ov[i] = 1
                else:
                    ov[i] = 1 if th.query(cu, cv) else 0
        return out.view(np.bool_)

    def index_size_bytes(self):
        return self._th.index_size_bytes() + self._comp.size() * sizeof(int)

cdef class _PathHopCore:
    cdef PathHop* _ph
    cdef vector[vid_t] _comp
    cdef bint _built

    def __cinit__(self):
        self._ph = new PathHop()
        self._built = False

    def __dealloc__(self):
        if self._ph != NULL:
            del self._ph

    def build(self, Graph graph):
        cdef Condensation cond = scc_condense(graph._g[0])
        self._comp = cond.comp
        self._ph.build(cond.dag)
        self._built = True

    def query(self, int u, int v):
        if not self._built:
            raise RuntimeError("index not built")
        cdef int n = <int>self._comp.size()
        if u < 0 or u >= n or v < 0 or v >= n:
            raise IndexError("vertex id out of range")
        cdef vid_t cu = self._comp[u]
        cdef vid_t cv = self._comp[v]
        if cu == cv:
            return True
        return self._ph.query(cu, cv)

    def query_batch(self, pairs):
        if not self._built:
            raise RuntimeError("index not built")
        cdef cnp.ndarray[cnp.int32_t, ndim=2, mode="c"] p = \
            np.ascontiguousarray(pairs, dtype=np.int32).reshape(-1, 2)
        cdef Py_ssize_t m = p.shape[0], i
        cdef cnp.ndarray[cnp.uint8_t, ndim=1] out = np.empty(m, dtype=np.uint8)
        cdef int n = <int>self._comp.size()
        if m and (int(p.min()) < 0 or int(p.max()) >= n):
            raise IndexError("vertex id out of range")
        cdef cnp.int32_t[:, ::1] pv = p
        cdef cnp.uint8_t[::1] ov = out
        cdef vector[vid_t]* comp = &self._comp
        cdef PathHop* ph = self._ph
        cdef vid_t cu, cv
        with nogil:
            for i in range(m):
                cu = comp[0][pv[i, 0]]; cv = comp[0][pv[i, 1]]
                if cu == cv:
                    ov[i] = 1
                else:
                    ov[i] = 1 if ph.query(cu, cv) else 0
        return out.view(np.bool_)

    def index_size_bytes(self):
        return self._ph.index_size_bytes() + self._comp.size() * sizeof(int)

cdef class _FerrariCore:
    cdef Ferrari* _fr
    cdef vector[vid_t] _comp
    cdef int _k
    cdef int _c
    cdef int _seeds
    cdef bint _built

    def __cinit__(self, int k=2, int c=4, int seeds=32):
        self._fr = new Ferrari()
        self._k = k
        self._c = c
        self._seeds = seeds
        self._built = False

    def __dealloc__(self):
        if self._fr != NULL:
            del self._fr

    def build(self, Graph graph):
        cdef Condensation cond = scc_condense(graph._g[0])
        self._comp = cond.comp
        self._fr.build(cond.dag, self._k, self._c, self._seeds)
        self._built = True

    def query(self, int u, int v):
        if not self._built:
            raise RuntimeError("index not built")
        cdef int n = <int>self._comp.size()
        if u < 0 or u >= n or v < 0 or v >= n:
            raise IndexError("vertex id out of range")
        cdef vid_t cu = self._comp[u]
        cdef vid_t cv = self._comp[v]
        if cu == cv:
            return True
        return self._fr.reaches(cu, cv)

    def query_batch(self, pairs):
        if not self._built:
            raise RuntimeError("index not built")
        cdef cnp.ndarray[cnp.int32_t, ndim=2, mode="c"] p = \
            np.ascontiguousarray(pairs, dtype=np.int32).reshape(-1, 2)
        cdef Py_ssize_t m = p.shape[0], i
        cdef cnp.ndarray[cnp.uint8_t, ndim=1] out = np.empty(m, dtype=np.uint8)
        cdef int n = <int>self._comp.size()
        if m and (int(p.min()) < 0 or int(p.max()) >= n):
            raise IndexError("vertex id out of range")
        cdef cnp.int32_t[:, ::1] pv = p
        cdef cnp.uint8_t[::1] ov = out
        cdef vector[vid_t]* comp = &self._comp
        cdef Ferrari* fr = self._fr
        cdef vid_t cu, cv
        with nogil:
            for i in range(m):
                cu = comp[0][pv[i, 0]]; cv = comp[0][pv[i, 1]]
                if cu == cv:
                    ov[i] = 1
                else:
                    ov[i] = 1 if fr.reaches(cu, cv) else 0
        return out.view(np.bool_)

    def index_size_bytes(self):
        return self._fr.index_size_bytes() + self._comp.size() * sizeof(int)

cdef class _DualLabelingCore:
    cdef DualLabeling* _dl
    cdef vector[vid_t] _comp
    cdef bint _built

    def __cinit__(self):
        self._dl = new DualLabeling()
        self._built = False

    def __dealloc__(self):
        if self._dl != NULL:
            del self._dl

    def build(self, Graph graph):
        cdef Condensation cond = scc_condense(graph._g[0])
        self._comp = cond.comp
        self._dl.build(cond.dag)
        self._built = True

    def query(self, int u, int v):
        if not self._built:
            raise RuntimeError("index not built")
        cdef int n = <int>self._comp.size()
        if u < 0 or u >= n or v < 0 or v >= n:
            raise IndexError("vertex id out of range")
        cdef vid_t cu = self._comp[u]
        cdef vid_t cv = self._comp[v]
        if cu == cv:
            return True
        return self._dl.query(cu, cv)

    def query_batch(self, pairs):
        if not self._built:
            raise RuntimeError("index not built")
        cdef cnp.ndarray[cnp.int32_t, ndim=2, mode="c"] p = \
            np.ascontiguousarray(pairs, dtype=np.int32).reshape(-1, 2)
        cdef Py_ssize_t m = p.shape[0], i
        cdef cnp.ndarray[cnp.uint8_t, ndim=1] out = np.empty(m, dtype=np.uint8)
        cdef int n = <int>self._comp.size()
        if m and (int(p.min()) < 0 or int(p.max()) >= n):
            raise IndexError("vertex id out of range")
        cdef cnp.int32_t[:, ::1] pv = p
        cdef cnp.uint8_t[::1] ov = out
        cdef vector[vid_t]* comp = &self._comp
        cdef DualLabeling* dl = self._dl
        cdef vid_t cu, cv
        with nogil:
            for i in range(m):
                cu = comp[0][pv[i, 0]]; cv = comp[0][pv[i, 1]]
                if cu == cv:
                    ov[i] = 1
                else:
                    ov[i] = 1 if dl.query(cu, cv) else 0
        return out.view(np.bool_)

    def index_size_bytes(self):
        return self._dl.index_size_bytes() + self._comp.size() * sizeof(int)

cdef class _TreeSSPICore:
    cdef TreeSSPI* _ts
    cdef vector[vid_t] _comp
    cdef bint _built

    def __cinit__(self):
        self._ts = new TreeSSPI()
        self._built = False

    def __dealloc__(self):
        if self._ts != NULL:
            del self._ts

    def build(self, Graph graph):
        cdef Condensation cond = scc_condense(graph._g[0])
        self._comp = cond.comp
        self._ts.build(cond.dag)
        self._built = True

    def query(self, int u, int v):
        if not self._built:
            raise RuntimeError("index not built")
        cdef int n = <int>self._comp.size()
        if u < 0 or u >= n or v < 0 or v >= n:
            raise IndexError("vertex id out of range")
        cdef vid_t cu = self._comp[u]
        cdef vid_t cv = self._comp[v]
        if cu == cv:
            return True
        return self._ts.reaches(cu, cv)

    def query_batch(self, pairs):
        if not self._built:
            raise RuntimeError("index not built")
        cdef cnp.ndarray[cnp.int32_t, ndim=2, mode="c"] p = \
            np.ascontiguousarray(pairs, dtype=np.int32).reshape(-1, 2)
        cdef Py_ssize_t m = p.shape[0], i
        cdef cnp.ndarray[cnp.uint8_t, ndim=1] out = np.empty(m, dtype=np.uint8)
        cdef int n = <int>self._comp.size()
        if m and (int(p.min()) < 0 or int(p.max()) >= n):
            raise IndexError("vertex id out of range")
        cdef cnp.int32_t[:, ::1] pv = p
        cdef cnp.uint8_t[::1] ov = out
        cdef vector[vid_t]* comp = &self._comp
        cdef TreeSSPI* ts = self._ts
        cdef vid_t cu, cv
        with nogil:
            for i in range(m):
                cu = comp[0][pv[i, 0]]; cv = comp[0][pv[i, 1]]
                if cu == cv:
                    ov[i] = 1
                else:
                    ov[i] = 1 if ts.reaches(cu, cv) else 0
        return out.view(np.bool_)

    def index_size_bytes(self):
        return self._ts.index_size_bytes() + self._comp.size() * sizeof(int)

cdef class _GRIPPCore:
    cdef GRIPP* _gp
    cdef vector[vid_t] _comp
    cdef bint _built

    def __cinit__(self):
        self._gp = new GRIPP()
        self._built = False

    def __dealloc__(self):
        if self._gp != NULL:
            del self._gp

    def build(self, Graph graph):
        cdef Condensation cond = scc_condense(graph._g[0])
        self._comp = cond.comp
        self._gp.build(cond.dag)
        self._built = True

    def query(self, int u, int v):
        if not self._built:
            raise RuntimeError("index not built")
        cdef int n = <int>self._comp.size()
        if u < 0 or u >= n or v < 0 or v >= n:
            raise IndexError("vertex id out of range")
        cdef vid_t cu = self._comp[u]
        cdef vid_t cv = self._comp[v]
        if cu == cv:
            return True
        return self._gp.reaches(cu, cv)

    def query_batch(self, pairs):
        if not self._built:
            raise RuntimeError("index not built")
        cdef cnp.ndarray[cnp.int32_t, ndim=2, mode="c"] p = \
            np.ascontiguousarray(pairs, dtype=np.int32).reshape(-1, 2)
        cdef Py_ssize_t m = p.shape[0], i
        cdef cnp.ndarray[cnp.uint8_t, ndim=1] out = np.empty(m, dtype=np.uint8)
        cdef int n = <int>self._comp.size()
        if m and (int(p.min()) < 0 or int(p.max()) >= n):
            raise IndexError("vertex id out of range")
        cdef cnp.int32_t[:, ::1] pv = p
        cdef cnp.uint8_t[::1] ov = out
        cdef vector[vid_t]* comp = &self._comp
        cdef GRIPP* gp = self._gp
        cdef vid_t cu, cv
        with nogil:
            for i in range(m):
                cu = comp[0][pv[i, 0]]; cv = comp[0][pv[i, 1]]
                if cu == cv:
                    ov[i] = 1
                else:
                    ov[i] = 1 if gp.reaches(cu, cv) else 0
        return out.view(np.bool_)

    def index_size_bytes(self):
        return self._gp.index_size_bytes() + self._comp.size() * sizeof(int)

cdef class _PathTreeCore:
    cdef PathTree* _pt
    cdef vector[vid_t] _comp
    cdef bint _built

    def __cinit__(self):
        self._pt = new PathTree()
        self._built = False

    def __dealloc__(self):
        if self._pt != NULL:
            del self._pt

    def build(self, Graph graph):
        cdef Condensation cond = scc_condense(graph._g[0])
        self._comp = cond.comp
        self._pt.build(cond.dag)
        self._built = True

    def query(self, int u, int v):
        if not self._built:
            raise RuntimeError("index not built")
        cdef int n = <int>self._comp.size()
        if u < 0 or u >= n or v < 0 or v >= n:
            raise IndexError("vertex id out of range")
        cdef vid_t cu = self._comp[u]
        cdef vid_t cv = self._comp[v]
        if cu == cv:
            return True
        return self._pt.query(cu, cv)

    def query_batch(self, pairs):
        if not self._built:
            raise RuntimeError("index not built")
        cdef cnp.ndarray[cnp.int32_t, ndim=2, mode="c"] p = \
            np.ascontiguousarray(pairs, dtype=np.int32).reshape(-1, 2)
        cdef Py_ssize_t m = p.shape[0], i
        cdef cnp.ndarray[cnp.uint8_t, ndim=1] out = np.empty(m, dtype=np.uint8)
        cdef int n = <int>self._comp.size()
        if m and (int(p.min()) < 0 or int(p.max()) >= n):
            raise IndexError("vertex id out of range")
        cdef cnp.int32_t[:, ::1] pv = p
        cdef cnp.uint8_t[::1] ov = out
        cdef vector[vid_t]* comp = &self._comp
        cdef PathTree* pt = self._pt
        cdef vid_t cu, cv
        with nogil:
            for i in range(m):
                cu = comp[0][pv[i, 0]]; cv = comp[0][pv[i, 1]]
                if cu == cv:
                    ov[i] = 1
                else:
                    ov[i] = 1 if pt.query(cu, cv) else 0
        return out.view(np.bool_)

    def index_size_bytes(self):
        return self._pt.index_size_bytes() + self._comp.size() * sizeof(int)

cdef class _IPCore:
    cdef IP* _ip
    cdef vector[vid_t] _comp
    cdef int _k
    cdef int _np
    cdef int _h
    cdef int _mu
    cdef unsigned int _seed
    cdef bint _built

    def __cinit__(self, int k=2, int np_=2, int h=5, int mu=100, unsigned int seed=1):
        self._ip = new IP()
        self._k = k
        self._np = np_
        self._h = h
        self._mu = mu
        self._seed = seed
        self._built = False

    def __dealloc__(self):
        if self._ip != NULL:
            del self._ip

    def build(self, Graph graph):
        cdef Condensation cond = scc_condense(graph._g[0])
        self._comp = cond.comp
        self._ip.build(cond.dag, self._k, self._np, self._h, self._mu, self._seed)
        self._built = True

    def query(self, int u, int v):
        if not self._built:
            raise RuntimeError("index not built")
        cdef int n = <int>self._comp.size()
        if u < 0 or u >= n or v < 0 or v >= n:
            raise IndexError("vertex id out of range")
        cdef vid_t cu = self._comp[u]
        cdef vid_t cv = self._comp[v]
        if cu == cv:
            return True
        return self._ip.reaches(cu, cv)

    def query_batch(self, pairs):
        if not self._built:
            raise RuntimeError("index not built")
        cdef cnp.ndarray[cnp.int32_t, ndim=2, mode="c"] p = \
            np.ascontiguousarray(pairs, dtype=np.int32).reshape(-1, 2)
        cdef Py_ssize_t m = p.shape[0], i
        cdef cnp.ndarray[cnp.uint8_t, ndim=1] out = np.empty(m, dtype=np.uint8)
        cdef int n = <int>self._comp.size()
        if m and (int(p.min()) < 0 or int(p.max()) >= n):
            raise IndexError("vertex id out of range")
        cdef cnp.int32_t[:, ::1] pv = p
        cdef cnp.uint8_t[::1] ov = out
        cdef vector[vid_t]* comp = &self._comp
        cdef IP* ip = self._ip
        cdef vid_t cu, cv
        with nogil:
            for i in range(m):
                cu = comp[0][pv[i, 0]]; cv = comp[0][pv[i, 1]]
                if cu == cv:
                    ov[i] = 1
                else:
                    ov[i] = 1 if ip.reaches(cu, cv) else 0
        return out.view(np.bool_)

    def index_size_bytes(self):
        return self._ip.index_size_bytes() + self._comp.size() * sizeof(int)

cdef class _OptimalChainCoverCore:
    cdef OptimalChainCover* _oc
    cdef vector[vid_t] _comp
    cdef bint _built

    def __cinit__(self):
        self._oc = new OptimalChainCover()
        self._built = False

    def __dealloc__(self):
        if self._oc != NULL:
            del self._oc

    def build(self, Graph graph):
        cdef Condensation cond = scc_condense(graph._g[0])
        self._comp = cond.comp
        self._oc.build(cond.dag)
        self._built = True

    def query(self, int u, int v):
        if not self._built:
            raise RuntimeError("index not built")
        cdef int n = <int>self._comp.size()
        if u < 0 or u >= n or v < 0 or v >= n:
            raise IndexError("vertex id out of range")
        cdef vid_t cu = self._comp[u]
        cdef vid_t cv = self._comp[v]
        if cu == cv:
            return True
        return self._oc.query(cu, cv)

    def query_batch(self, pairs):
        if not self._built:
            raise RuntimeError("index not built")
        cdef cnp.ndarray[cnp.int32_t, ndim=2, mode="c"] p = \
            np.ascontiguousarray(pairs, dtype=np.int32).reshape(-1, 2)
        cdef Py_ssize_t m = p.shape[0], i
        cdef cnp.ndarray[cnp.uint8_t, ndim=1] out = np.empty(m, dtype=np.uint8)
        cdef int n = <int>self._comp.size()
        if m and (int(p.min()) < 0 or int(p.max()) >= n):
            raise IndexError("vertex id out of range")
        cdef cnp.int32_t[:, ::1] pv = p
        cdef cnp.uint8_t[::1] ov = out
        cdef vector[vid_t]* comp = &self._comp
        cdef OptimalChainCover* oc = self._oc
        cdef vid_t cu, cv
        with nogil:
            for i in range(m):
                cu = comp[0][pv[i, 0]]; cv = comp[0][pv[i, 1]]
                if cu == cv:
                    ov[i] = 1
                else:
                    ov[i] = 1 if oc.query(cu, cv) else 0
        return out.view(np.bool_)

    def index_size_bytes(self):
        return self._oc.index_size_bytes() + self._comp.size() * sizeof(int)

    def num_chains(self):
        if not self._built:
            raise RuntimeError("index not built")
        return self._oc.num_chains()


cdef class _FelinePKCore:
    """Cython core for Feline-PK, the dynamic reachability index.

    Unlike every static core above, ``build`` does NOT call ``scc_condense``:
    Feline-PK maintains its own condensation incrementally (folding a cycle on
    an edge insertion, splitting a component on an edge removal that breaks
    one). Calling ``scc_condense`` here would defeat the entire method — the
    seed just inserts every vertex, then every edge, straight into the
    C++ ``FelinePK``.
    """
    cdef FelinePK* _pk
    cdef bint _built

    def __cinit__(self):
        self._pk = new FelinePK()
        self._built = False

    def __dealloc__(self):
        if self._pk != NULL:
            del self._pk

    def build(self, Graph graph):
        cdef vid_t n = graph._g.num_nodes()
        cdef vid_t u
        cdef const vid_t* it
        cdef const vid_t* end
        # Start from an empty index, so that building again replaces the previous graph.
        cdef FelinePK* fresh = new FelinePK()
        del self._pk
        self._pk = fresh
        self._built = False
        for u in range(n):
            self._pk.insert_vertex(<vertex_t>u)
        for u in range(n):
            it = graph._g.out_begin(u)
            end = graph._g.out_end(u)
            while it != end:
                self._pk.insert_edge(<vertex_t>u, <vertex_t>it[0])
                it += 1
        # Seed the exact positive cut once, over the graph as just built. It is never
        # rebuilt automatically afterwards: updates only ever drop labels, so the cut
        # decays rather than going stale. Call relabel_positive_cut() to pay for a fresh
        # one when the decay has cost more than the relabelling would.
        self._pk.relabel_positive_cut()
        self._built = True

    def _check(self, int v):
        if not self._built:
            raise RuntimeError("index not built")
        if v < 0:
            raise IndexError("vertex id out of range")

    def insert_vertex(self, int v):
        self._check(v)
        self._pk.insert_vertex(<vertex_t>v)

    def remove_vertex(self, int v):
        self._check(v)
        self._pk.remove_vertex(<vertex_t>v)

    def insert_edge(self, int u, int v):
        self._check(u); self._check(v)
        self._pk.insert_edge(<vertex_t>u, <vertex_t>v)

    def remove_edge(self, int u, int v):
        self._check(u); self._check(v)
        self._pk.remove_edge(<vertex_t>u, <vertex_t>v)

    def query(self, int u, int v):
        self._check(u); self._check(v)
        return self._pk.reachable(<vertex_t>u, <vertex_t>v)

    def query_batch(self, pairs):
        if not self._built:
            raise RuntimeError("index not built")
        cdef cnp.ndarray[cnp.int32_t, ndim=2, mode="c"] p = \
            np.ascontiguousarray(pairs, dtype=np.int32).reshape(-1, 2)
        cdef Py_ssize_t m = p.shape[0], i
        cdef cnp.ndarray[cnp.uint8_t, ndim=1] out = np.empty(m, dtype=np.uint8)
        if m and int(p.min()) < 0:
            raise IndexError("vertex id out of range")
        cdef cnp.int32_t[:, ::1] pv = p
        cdef cnp.uint8_t[::1] ov = out
        cdef FelinePK* pk = self._pk
        # No `with nogil:` here, unlike every static core's query_batch — and this is not an
        # oversight to tidy up. Those are safe because their queries are pure reads.
        # FelinePK::reachable MUTATES: it resolves both endpoints through Representative::find,
        # which path-compresses and writes parent_. It is non-const for that reason. Releasing
        # the GIL around it would be a real data race, not a speed-up.
        for i in range(m):
            ov[i] = 1 if pk.reachable(<vertex_t>pv[i, 0], <vertex_t>pv[i, 1]) else 0
        return out.view(np.bool_)

    def relabel_positive_cut(self):
        if not self._built:
            raise RuntimeError("index not built")
        self._pk.relabel_positive_cut()

    def positive_cut_labelled(self):
        if not self._built:
            raise RuntimeError("index not built")
        return self._pk.positive_cut().labelled_count()

    def index_size_bytes(self):
        if not self._built:
            raise RuntimeError("index not built")
        return self._pk.index_size_bytes()


cdef class _DaggerCore:
    """Cython core for DAGGER (Yildirim, Chaoji, Zaki), the k-dim relaxed-interval
    dynamic reachability index.

    Unlike every static core above -- but LIKE ``_FelinePKCore`` -- ``build`` does
    NOT call ``scc_condense``: ``Dagger::build`` does its own initial Tarjan
    condensation plus label assignment. Unlike ``_FelinePKCore`` (which seeds by
    inserting vertex-by-vertex, then edge-by-edge), ``Dagger::build`` takes the
    full vertex list and edge list at once, so this collects both CSR-derived
    lists into C++ vectors first and calls ``build`` exactly once.
    """
    cdef Dagger* _dag
    cdef int _d
    cdef unsigned int _seed
    cdef bint _built

    def __cinit__(self, int d, int seed):
        self._d = d
        self._seed = <unsigned int>seed
        self._dag = new Dagger(d, <unsigned int>seed)
        self._built = False

    def __dealloc__(self):
        if self._dag != NULL:
            del self._dag

    def build(self, Graph graph):
        cdef vid_t n = graph._g.num_nodes()
        cdef vid_t u
        cdef const vid_t* it
        cdef const vid_t* end
        cdef vector[vertex_t] vertices
        cdef vector[pair[vertex_t, vertex_t]] edges
        vertices.reserve(n)
        for u in range(n):
            vertices.push_back(<vertex_t>u)
        for u in range(n):
            it = graph._g.out_begin(u)
            end = graph._g.out_end(u)
            while it != end:
                edges.push_back(pair[vertex_t, vertex_t](<vertex_t>u, <vertex_t>it[0]))
                it += 1
        # Start from an empty index, so that building again replaces the previous graph.
        cdef Dagger* fresh = new Dagger(self._d, self._seed)
        del self._dag
        self._dag = fresh
        self._built = False
        self._dag.build(vertices, edges)
        self._built = True

    def _check(self, int v):
        if not self._built:
            raise RuntimeError("index not built")
        if v < 0:
            raise IndexError("vertex id out of range")

    def insert_vertex(self, int v):
        self._check(v)
        self._dag.insert_vertex(<vertex_t>v)

    def remove_vertex(self, int v):
        self._check(v)
        self._dag.remove_vertex(<vertex_t>v)

    def insert_edge(self, int u, int v):
        self._check(u); self._check(v)
        self._dag.insert_edge(<vertex_t>u, <vertex_t>v)

    def remove_edge(self, int u, int v):
        self._check(u); self._check(v)
        self._dag.remove_edge(<vertex_t>u, <vertex_t>v)

    def query(self, int u, int v):
        self._check(u); self._check(v)
        return self._dag.reachable(<vertex_t>u, <vertex_t>v)

    def query_batch(self, pairs):
        if not self._built:
            raise RuntimeError("index not built")
        cdef cnp.ndarray[cnp.int32_t, ndim=2, mode="c"] p = \
            np.ascontiguousarray(pairs, dtype=np.int32).reshape(-1, 2)
        cdef Py_ssize_t m = p.shape[0], i
        cdef cnp.ndarray[cnp.uint8_t, ndim=1] out = np.empty(m, dtype=np.uint8)
        if m and int(p.min()) < 0:
            raise IndexError("vertex id out of range")
        cdef cnp.int32_t[:, ::1] pv = p
        cdef cnp.uint8_t[::1] ov = out
        cdef Dagger* dag = self._dag
        # No `with nogil:` here, unlike every static core's query_batch — and this is not an
        # oversight to tidy up. Those are safe because their queries are pure reads.
        # Dagger::reachable MUTATES: it resolves both endpoints through Representative::find,
        # which path-compresses and writes parent_. It is non-const for that reason. Releasing
        # the GIL around it would be a real data race, not a speed-up.
        for i in range(m):
            ov[i] = 1 if dag.reachable(<vertex_t>pv[i, 0], <vertex_t>pv[i, 1]) else 0
        return out.view(np.bool_)

    def index_size_bytes(self):
        if not self._built:
            raise RuntimeError("index not built")
        return self._dag.index_size_bytes()
