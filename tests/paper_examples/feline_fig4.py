# =============================================================================
# FELINE — the crown graph S_3^0, which admits no 2D index free of false positives
# Paper: docs/paper_166.pdf — page 4 (numbered 514), "Figure 4".
#
# Top row, left to right: 0, u=1, 2. Bottom row: 3, v=4, 5. Each top vertex points to the
# two bottom vertices that are not its own partner.
# Independent check: the caption (the dashed arrow u -> v is "a falsely implied path") and
# the definition of the crown S_3^0: top i reaches bottom j iff i != j.
# =============================================================================
from _schema import PaperExample

EXAMPLE = PaperExample(
    method="feline",
    source="Veloso, Cerf, Meira Jr., Zaki, EDBT 2014 — Reachability Queries in Very Large Graphs",
    figure="Figure 4, p. 514",
    doi="10.5441/002/edbt.2014.46",
    num_nodes=6,
    edges=[(0, 3), (0, 4), (1, 3), (1, 5), (2, 4), (2, 5)],
    queries=[(1, 4, False)]       # u does not reach v
    + [(top, bottom, top + bottom != 5) for top in (0, 1, 2) for bottom in (3, 4, 5)],
)
