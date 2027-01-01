# =============================================================================
# FELINE — the level-filter example
# Paper: docs/paper_166.pdf — page 6 (numbered 516), "Figure 9".
#
# Independent checks: the caption ("the vertex h does not reach g, but there is a
# false-implied path between them") and the printed coordinates, as in feline.py.
# The edge f -> g rests on the drawing of Figure 9 alone: no printed value depends on it.
# Vertex mapping: a=0, b=1, c=2, d=3, e=4, f=5, g=6, h=7, i=8
# =============================================================================
from _schema import PaperExample

V = "abcdefghi"
COORDS = {"a": (1, 4), "b": (6, 1), "c": (2, 9), "d": (3, 7), "e": (4, 5),
          "f": (7, 2), "g": (8, 8), "h": (5, 6), "i": (9, 3)}


def dominates(u, v):
    return COORDS[u][0] <= COORDS[v][0] and COORDS[u][1] <= COORDS[v][1]


EXAMPLE = PaperExample(
    method="feline",
    source="Veloso, Cerf, Meira Jr., Zaki, EDBT 2014 — Reachability Queries in Very Large Graphs",
    figure="Figure 9, p. 516",
    doi="10.5441/002/edbt.2014.46",
    num_nodes=9,
    edges=[(V.index(u), V.index(v)) for u, v in
           ["ac", "ad", "ae", "bf", "dg", "eh", "fg", "fi"]],
    queries=[(7, 6, False)]
    + [(i, j, False) for i, u in enumerate(V) for j, v in enumerate(V)
       if u != v and not dominates(u, v)],
)
