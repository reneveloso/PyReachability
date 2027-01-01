# =============================================================================
# Tree Cover (Agrawal et al.)
# Paper: docs/agrawal.pdf — page 3 (numbered 255), "Figure 3.2".
# (Figure 3.3, on the same page, is a parametric family a0..a(2n), not a concrete graph.)
#
# Solid arrows are tree arcs, dashed ones non-tree arcs; both are edges of the graph.
# The five dashed arcs are also named in the text: (d,b), (d,e), (d,g), (d,h), (a,g).
# Independent check: the printed intervals. u reaches v iff v's postorder number lies in
# one of u's intervals.
# Vertex mapping: a=0, b=1, c=2, d=3, e=4, f=5, g=6, h=7
# =============================================================================
from _schema import PaperExample

V = "abcdefgh"
INTERVALS = {"a": [(1, 8)], "b": [(1, 4)], "c": [(5, 5)], "d": [(6, 7), (1, 4)],
             "e": [(1, 3)], "f": [(6, 6)], "g": [(1, 1)], "h": [(2, 2)]}
POST = {v: iv[0][1] for v, iv in INTERVALS.items()}   # tree interval [i, j]: j = postorder

EXAMPLE = PaperExample(
    method="treecover",
    source="Agrawal, Borgida, Jagadish, SIGMOD 1989 — Efficient Management of Transitive Relationships",
    figure="Figure 3.2, p. 255",
    doi="10.1145/67544.66950",
    num_nodes=8,
    edges=[(V.index(u), V.index(v)) for u, v in
           ["ab", "ac", "ad", "be", "df", "eg", "eh",       # tree arcs
            "ag", "db", "de", "dg", "dh"]],                 # non-tree arcs
    queries=[
        (3, 7, True),    # "node d can reach h"
        (3, 0, False),   # "d cannot reach a"
    ] + [(i, j, any(lo <= POST[v] <= hi for lo, hi in INTERVALS[u]))
         for i, u in enumerate(V) for j, v in enumerate(V) if u != v],
)
