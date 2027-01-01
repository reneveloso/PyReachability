# =============================================================================
# Path-Hop
# Paper: docs/path-hop.pdf — page 3 (numbered 121), "Figure 1".
#
# Vertices keep the paper's 1-based numbers; vertex 0 is an isolated filler.
# Solid and dashed arrows are edges. The DOTTED lines 1-5 and 2-6 are not: the text calls
# them reachable pairs "dominated by the pairs (1, 4) and (3, 6)".
# Independent check: the transitive closure matrix of Figure 1(b), transcribed in `reach`,
# which is the ground truth for every pair instead of a BFS over the edges.
# =============================================================================
from _schema import PaperExample

CLOSURE = {   # Figure 1(b), row by row (the diagonal is left out)
    1: {2, 3, 4, 5, 6, 7, 8}, 2: {3, 6}, 3: {6},
    4: {5, 6, 7, 8}, 5: {6, 7, 8}, 6: set(), 7: {8}, 8: set(),
}

EXAMPLE = PaperExample(
    method="pathhop",
    source="Cai & Poon, CIKM 2010 — Path-Hop",
    figure="Figure 1, p. 121",
    doi="10.1145/1871437.1871457",
    num_nodes=9,
    edges=[
        (1, 2), (2, 3), (4, 5), (5, 6), (7, 8),   # the three chains
        (1, 4), (3, 6), (5, 7),                   # dashed
    ],
    reach={0: set(), **CLOSURE},
    queries=[
        (1, 4, True), (1, 7, True), (3, 6, True), (5, 7, True),   # the TC contour (circled)
        (2, 6, True), (1, 5, True),                               # the dominated pairs
    ],
)
