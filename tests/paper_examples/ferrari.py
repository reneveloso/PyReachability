# =============================================================================
# FERRARI
# Paper: the ICDE 2013 version (docs/ferrari.pdf) prints NO example graph — its Figs. 1–4
# are benchmark charts. The example comes from the authors' technical report of the same
# work: arXiv:1211.3375v5, "High-Performance Reachability Query Processing under Index
# Size Restrictions", page 5, "Figure 1: Post-Order Interval Assignment".
#
# Vertex r is drawn dotted in (a): it is the virtual root the paper adds to join the roots
# a and b. Panels (b)–(d) label it like any other vertex, so it is part of the graph here.
# Independent check: the propagated intervals of Figure 1(d). u reaches v iff v's
# post-order number lies in one of u's intervals (the paper's Equation 10).
# Vertex mapping: r=0, a=1, b=2, c=3, d=4, e=5
# =============================================================================
from _schema import PaperExample

V = "rabcde"
POST = {"r": 6, "a": 4, "b": 5, "c": 2, "d": 3, "e": 1}
INTERVALS = {"r": [(1, 6)], "a": [(1, 4)], "b": [(1, 3), (5, 5)], "c": [(1, 2)],
             "d": [(1, 1), (3, 3)], "e": [(1, 1)]}

EXAMPLE = PaperExample(
    method="ferrari",
    source="Seufert, Anand, Bedathur, Weikum, ICDE 2013 — FERRARI (example: technical report arXiv:1211.3375)",
    figure="Figure 1, p. 5 of arXiv:1211.3375v5",
    doi="10.1109/ICDE.2013.6544893",
    num_nodes=6,
    edges=[(V.index(u), V.index(v)) for u, v in
           ["ra", "rb", "ac", "ad", "bc", "bd", "ce", "de"]],
    queries=[(i, j, any(lo <= POST[v] <= hi for lo, hi in INTERVALS[u]))
             for i, u in enumerate(V) for j, v in enumerate(V) if u != v],
)
