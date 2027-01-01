# =============================================================================
# 2-Hop (Cohen et al.)
# Paper: docs/2-hop.pdf (the SODA 2002 version) — page 5 (numbered 941), "Figure 1".
#
# Graph: the SOLID edges only; the dashed ones are hops, not edges of the graph.
# Independent check: the Lin/Lout table printed beside the drawing. The paper leaves
# the self-hops implicit (a vertex is always a hop of itself), so they are added when
# decoding. Every one of the 42 ordered pairs is then decided by the table, not by the
# edge list. The graph is cyclic ({c, d, e, f, g} is one SCC).
# Vertex mapping: a=0, b=1, c=2, d=3, e=4, f=5, g=6
# =============================================================================
from _schema import PaperExample

V = "abcdefg"
LIN = {"a": "", "b": "", "c": "f", "d": "fc", "e": "cf", "f": "dc", "g": "df"}
LOUT = {"a": "bcd", "b": "fd", "c": "df", "d": "gf", "e": "f", "f": "gce", "g": "c"}

EXAMPLE = PaperExample(
    method="twohop",
    source="Cohen, Halperin, Kaplan, Zwick, SODA 2002 / SICOMP 2003 — Reachability and Distance Queries via 2-Hop Labels",
    figure="Figure 1, p. 941 (SODA version)",
    doi="10.1137/S0097539702403098",
    num_nodes=7,
    edges=[(V.index(u), V.index(v)) for u, v in
           ["ab", "ac", "bd", "cd", "ce", "df", "ef", "fg", "gc"]],
    queries=[(i, j, bool((set(LOUT[u]) | {u}) & (set(LIN[v]) | {v})))
             for i, u in enumerate(V) for j, v in enumerate(V) if u != v],
)
