# =============================================================================
# GRIPP
# Paper: docs/gripp.pdf — page 4 (numbered 848), "Figure 1".
#
# Solid lines are tree edges, dashed ones non-tree edges; both are edges of the graph,
# which is cyclic (A -> D -> H -> A).
# Independent check: the printed index table. Every instance except the root stands for one
# edge, from the instance whose pre/post range most tightly encloses it. The edges are
# read off the drawing; test_printed_indexes.py rebuilds the table from them.
# Vertex mapping: r=0, A=1, B=2, C=3, D=4, E=5, F=6, G=7, H=8
# =============================================================================
from _schema import PaperExample

V = "rABCDEFGH"
INDEX_TABLE = [   # (node, pre, post), in the order printed
    ("r", 0, 21), ("A", 1, 20), ("B", 2, 7), ("E", 3, 4), ("F", 5, 6), ("C", 8, 9),
    ("D", 10, 19), ("G", 11, 14), ("B", 12, 13), ("H", 15, 18), ("A", 16, 17),
]

EXAMPLE = PaperExample(
    method="gripp",
    source="Trißl & Leser, SIGMOD 2007 — Fast and Practical Indexing and Querying of Very Large Graphs",
    figure="Figure 1, p. 848",
    doi="10.1145/1247480.1247573",
    num_nodes=9,
    edges=[(V.index(u), V.index(v)) for u, v in
           ["rA", "AB", "AC", "AD", "BE", "BF", "DG", "DH",   # tree edges
            "GB", "HA"]],                                     # non-tree edges
    queries=[
        (4, 0, False),   # Figure 3: reach(D, r) — no edge enters the root
        # Section 4.1: RIS(D) contains instances of G, B, H and A
        (4, 7, True), (4, 2, True), (4, 8, True), (4, 1, True),
        # ... and A is a hop node for D, so everything in RIS(A) is reachable too
        (4, 3, True), (4, 5, True), (4, 6, True),
    ],
)
