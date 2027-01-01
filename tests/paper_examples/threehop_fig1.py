# =============================================================================
# 3-Hop — the introductory example, with the 2-hop labels it is compared to
# Paper: docs/3-hop.pdf — page 4 (numbered 816), "Figure 1".
#
# Vertices keep the paper's 1-based numbers; vertex 0 is an isolated filler.
# Independent check: the i/o sets printed in Figure 1(a), which route every pair through
# the highway 5 -> 6 -> 7 -> 8 ("the simple 3-hop scheme records 8 vertices").
# =============================================================================
from _schema import PaperExample

ENTRY = {1: 5, 2: 6, 3: 7, 4: 8, 5: 5, 6: 6, 7: 7, 8: 8}      # o:{...}, highway = itself
EXIT = {9: 7, 10: 8, 11: 7, 12: 8, 5: 5, 6: 6, 7: 7, 8: 8}    # i:{...}

EXAMPLE = PaperExample(
    method="3hop",
    source="Jin, Xiang, Ruan, Fuhry, SIGMOD 2009 — 3-HOP",
    figure="Figure 1, p. 816",
    doi="10.1145/1559845.1559930",
    num_nodes=13,
    edges=[
        (5, 6), (6, 7), (7, 8),                       # the highway chain
        (1, 5), (2, 6), (3, 7), (4, 8),
        (5, 9), (6, 10), (7, 11), (8, 12), (7, 9), (8, 10),
    ],
    queries=[
        (2, 9, True),    # Section 2.1: "We conclude that 2 can reach 9"
    ] + [(u, v, u in ENTRY and v in EXIT and ENTRY[u] <= EXIT[v])
         for u in range(1, 13) for v in range(1, 13) if u != v],
)
