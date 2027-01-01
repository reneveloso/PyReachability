# =============================================================================
# IP (Independent Permutation)
# Paper: docs/ip.pdf — page 5 (numbered 1195), "Figure 1(a)".
#
# Independent check: Table 2 prints the k-min-wise labels (k = 5) of every vertex under the
# printed permutation pi, and Figure 2 the level labels. test_printed_indexes.py recomputes
# both from the edges below. (The library draws its own random permutation, so its labels
# are not comparable with the printed ones.)
# =============================================================================
from _schema import PaperExample

K = 5
PI = [7, 11, 8, 6, 3, 0, 2, 1, 10, 4, 9, 5]          # pi(v0) .. pi(v11), Example 4.1
TABLE2_LOUT = [
    {0, 1, 2, 3, 4}, {0, 1, 2, 3, 4}, {2, 3, 4, 8, 10}, {1, 2, 3, 4, 6}, {2, 3, 4, 10},
    {0, 1, 5, 9, 10}, {2, 10}, {1}, {10}, {4}, {9}, {5},
]
TABLE2_LIN = [
    {7}, {11}, {7, 8}, {6, 7}, {3, 6, 7, 8, 11}, {0, 7, 11}, {2, 3, 6, 7, 8},
    {0, 1, 6, 7, 11}, {0, 2, 3, 6, 7}, {3, 4, 6, 7, 8}, {0, 7, 9, 11}, {0, 5, 7, 11},
]
LEVEL_UP = [4, 3, 3, 3, 2, 1, 1, 0, 0, 0, 0, 0]      # Figure 2(a)
LEVEL_DOWN = [0, 0, 1, 1, 2, 1, 3, 2, 4, 3, 2, 2]    # Figure 2(b)

EXAMPLE = PaperExample(
    method="ip",
    source="Wei, Yu, Lu, Jin, PVLDB 2014 — Reachability Querying: An Independent Permutation Labeling Approach",
    figure="Figure 1(a), p. 1195",
    doi="10.14778/2732977.2732992",
    num_nodes=12,
    edges=[
        (0, 2), (0, 3), (0, 4), (0, 5), (1, 4), (1, 5), (2, 4), (2, 6), (3, 4), (3, 7),
        (4, 6), (4, 8), (4, 9), (5, 7), (5, 8), (5, 10), (5, 11), (6, 8),
    ],
    queries=[
        (2, 7, False), (3, 2, False), (1, 8, True), (1, 3, False),   # Example 4.1, Q1–Q4
        (4, 3, False), (5, 3, False),                                # Q4's two DFS cuts
        (1, 0, False), (1, 2, False), (3, 5, False),                 # Example 6.2
        (0, 11, True),                                               # Section 6.2
    ],
)
