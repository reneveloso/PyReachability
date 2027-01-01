# =============================================================================
# DL (Distribution Labeling)
# Paper: docs/DL.pdf — page 7 (numbered 1984), "Figure 2".
#
# The graph is the same G0 as HL's Figure 1(a), but it was read again from Figure 2(a), at
# 600 dpi, independently of hl.py. That second reading is what exposed the edge 11 -> 13
# missing from hl.py's first transcription; the two files must now agree
# (test_printed_indexes.py).
#
# Independent check: the Lin/Lout sets printed in Figure 2(c), the labeling for
# Cov({13, 7, 25}). It is complete for the three hops, so it decides exactly every pair
# that starts or ends at one of them; for any other pair it can only prove a positive.
#
# PAPER SLIP: Example 5.2 says 13 and 7 "both can reach 25". Only 7 can: 13 is not in
# Lin(25) in Figure 2(c), and no path of the figure leads from 13 to 25.
# =============================================================================
from _schema import PaperExample

HOPS = (13, 7, 25)
LOUT = {**{v: {13, 7} for v in range(10)}, 11: {13}, 13: {13},
        **{v: {25} for v in (15, 16, 20, 21, 25, 26, 27, 28)}}
LIN = {**{v: {13} for v in (12, 13, 14, 17, 18, 19, 22, 23)},
       **{v: {13, 25} for v in (24, 29, 30, 31, 36, 37, 40)},
       **{v: {7} for v in (7, 11, 15, 20)},
       **{v: {7, 25} for v in (25, 32, 33, 34, 38, 39)}}


def _queries():
    for u in range(41):
        for v in range(41):
            covered = bool(LOUT.get(u, set()) & LIN.get(v, set()))
            if u != v and (covered or u in HOPS or v in HOPS):
                yield (u, v, covered)


EXAMPLE = PaperExample(
    method="dl",
    source="Jin & Wang, PVLDB 2013 — Simple, Fast, and Scalable Reachability Oracle",
    figure="Figure 2, p. 1984",
    doi="10.14778/2556549.2556578",
    num_nodes=41,
    edges=[
        (0, 2), (0, 3), (0, 6), (1, 3), (1, 4), (2, 5), (3, 7), (3, 9), (4, 9),
        (5, 6), (5, 10), (5, 11), (6, 7), (6, 13), (7, 11), (7, 13), (7, 15),
        (8, 7), (8, 15), (9, 8), (9, 16), (10, 12), (11, 12), (11, 13),
        (12, 17), (12, 18), (13, 12), (13, 14), (13, 18), (14, 19), (15, 20),
        (16, 21), (17, 22), (18, 19), (18, 22), (18, 29), (19, 24), (20, 19), (20, 25),
        (21, 20), (21, 27), (22, 23), (23, 29), (24, 29),
        (25, 24), (25, 32), (25, 33), (25, 34), (26, 25), (26, 35), (27, 28), (28, 26),
        (29, 30), (29, 36), (30, 31), (31, 40), (32, 31), (33, 39), (34, 38), (35, 38),
        (36, 37), (38, 33), (39, 40), (40, 37),
    ],
    queries=list(_queries()),
)
