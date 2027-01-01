# PyReachability — Architecture

This document explains how PyReachability is put together and how to extend it. See
[`AI_GUIDE.md`](AI_GUIDE.md) for contributor conventions, the method inclusion policy, and
verified references.

## Layers

PyReachability is three thin layers over one C++ core:

```
┌─────────────────────────────────────────────┐
│  Python  (src/pyreachability/)                │
│  • Graph            — load from NumPy / file   │
│  • ReachabilityIndex — common interface (ABC)  │
│  • catalog          — name -> method registry  │
│  • static/          — the 24 static wrappers,  │
│                       grouped by index class   │
│  • dynamic/         — DynamicReachabilityIndex │
│                       (ABC) + the 2 dynamic    │
│                       method wrappers          │
│                       (Feline-PK, DAGGER)      │
├─────────────────────────────────────────────┤
│  Cython  (_core.pyx / _core.pxd, C++ mode)     │
│  • Graph cdef class wrapping CSRGraph*          │
│  • per-method cdef cores (e.g. _BFSDFSCore,     │
│                       _FelinePKCore, _DaggerCore)│
├─────────────────────────────────────────────┤
│  C++17 core  (src/cpp/)                         │
│  • CSRGraph          — internal representation  │
│  • scc_condense()    — Tarjan condensation       │
│                       (static methods only)     │
│  • bfs_reaches(), ... — algorithms              │
│  • dynamic/          — self-maintaining index   │
│                       cores, own condensation   │
└─────────────────────────────────────────────┘
```

`dynamic/` sits beside `static/` at every layer, not inside it: a dynamic method's
Python wrapper, Cython core, and C++ implementation are each their own module, not a
variant of the static ones. See [Dynamic methods: what differs](#dynamic-methods-what-differs)
below.

The **boundary stays thin**: Python holds the ergonomic API, Cython does the type marshalling,
and all the algorithmic work happens in C++. The build (scikit-build-core + CMake) transpiles
`_core.pyx` to C++ and compiles it together with the core `.cpp` files into a single extension
module, `pyreachability._core`.

## The graph representation: CSR

Internally every graph is a [`CSRGraph`](../src/cpp/include/reachability/csr_graph.hpp)
(Compressed Sparse Row): two arrays, `offsets` (size `n+1`) and `targets` (size `m`). The
out-neighbors of vertex `u` are `targets[offsets[u] : offsets[u+1]]`. This is cache-friendly,
compact, and gives O(1) access to a vertex's adjacency.

Construction (from an edge list) **drops self-loops** (they never change reachability) and
**deduplicates parallel edges** (each adjacency row is sorted and uniqued). Vertex ids are
0-based 32-bit integers (`vid_t = int32_t`).

`Graph.from_edges` marshals NumPy `int32` arrays into the C++ constructor (it accepts either
separate `src`/`dst` arrays or a single `(E, 2)` array). `Graph.from_file` parses a file and
delegates to `from_edges`, dispatching on `fmt`: `"edgelist"` (one `u v` per line) or `"gra"`
(the GRAIL/GREACH adjacency format); paths ending in `.gz` are decompressed transparently. The
format dispatch makes adding readers (SNAP, DIMACS `.gr`, …) straightforward. `Graph.to_edges`
exports the CSR back to `(src, dst)` arrays (the inverse of `from_edges`).

## SCC condensation: from general digraphs to DAGs

Most reachability indexes assume a **DAG**. A general directed graph is reduced to one by
**strongly-connected-component (SCC) condensation**: collapse each SCC into a single node.

> `u` reaches `v` in the original graph **iff** `SCC(u)` reaches `SCC(v)` in the condensed DAG
> (and trivially `u` reaches `v` whenever they are in the same SCC).

[`scc_condense()`](../src/cpp/include/reachability/scc.hpp) implements **Tarjan's algorithm
iteratively** (an explicit stack, so it does not overflow the call stack on deep graphs). It
returns a `Condensation`:

- `comp[v]` — the component id of each vertex `v`;
- `num_comp` — number of components;
- `dag` — the condensed DAG over component ids (deduplicated, self-loop-free);
- `topo_order` — component ids in topological order.

Tarjan assigns component ids in reverse topological order, so the topological order is simply
the descending component id sequence.

**Where condensation is required vs optional** (per the survey's classification):

- **Required** for tree-cover methods (`TreeCover`, `GRAIL`) and `FELINE` (they assume a DAG).
- **Optional optimization** for `PLL` (2-hop labeling works on general graphs directly) and
  `TC`.
- **Not used** by `BFSDFS`, which traverses the original graph directly (it is the oracle).

## The method interface and catalog

Every method implements one Python interface,
[`ReachabilityIndex`](../src/pyreachability/base.py):

```python
class ReachabilityIndex(abc.ABC):
    name: str                                   # registry key
    def build(self, graph) -> None: ...         # build the index
    def query(self, u: int, v: int) -> bool: ...      # u reaches v?
    def query_batch(self, pairs) -> np.ndarray: ...   # (M,2) int -> (M,) bool
    @property
    def index_size_bytes(self) -> int: ...      # for benchmarking
```

Methods register themselves with the [`catalog`](../src/pyreachability/catalog.py) via the
`@catalog.register` class decorator (keyed by `name`). Consumers discover and instantiate
methods by name — `catalog.methods()` lists them, `catalog.get(name)` returns the class. This
registry is what makes the library an **extensible catalog** rather than a fixed set.

### Complete vs. partial indexes

This distinction (from the reachability literature) shapes how `query` is implemented:

- **Complete** indexes (`PLL`, and the planned `TreeCover`/`TC`) answer every query by index
  lookup alone. `PLL` (2-hop) keeps per-vertex sorted landmark sets (L_out / L_in), built by
  pruned BFS in a degree-product order; a query is a sorted-list intersection — no search.
- **Partial** indexes (`GRAIL`, `FELINE`) have **no false negatives**: a lookup decides many
  queries outright, and the undecided ones fall back to a **guided/pruned DFS**. Their `query`
  therefore combines a lookup with a bounded traversal.

`GRAIL` layers three exact constant-time cuts before any DFS: a **negative cut** (interval
containment must hold in every dimension), a **positive cut** (PP — the target's post-order
number lies inside the source's DFS-subtree interval, so it is a true descendant), and a
**topological level filter** (`u` can reach `v` only if `level(u) < level(v)`). The guided DFS
runs only for pairs none of these decide, and it is itself pruned by the same cuts. With
`GRAIL(bidirectional=True)` that fallback becomes a two-sided search (forward from the source,
backward from the target over a reverse CSR) that meets in the middle — faster on hard pairs,
at the cost of an extra reverse-edge array.

`FELINE` labels each vertex with a 2D coordinate (X, Y) from two complementary topological
orders (the second built by the Kornaropoulos heuristic). Reachability implies dominance
(`X[u]≤X[v] ∧ Y[u]≤Y[v]`), so a failed test is an exact negative; it layers the same
**positive-cut** (a min-post spanning-tree interval) and **level filter** before a
dominance-pruned DFS. Its index is linear (O(|V|)), so it builds faster and far smaller than
GRAIL. `FELINE(bidirectional=True)` (FELINE-B) adds a second coordinate system on the reversed
graph for a target-side dominance cut. The shared `topological_levels()` util backs the level
filter of both GRAIL and FELINE.

## How to add a method to the catalog

Adding a method follows the same pattern every time. The implemented **`GRAIL`** is a complete
worked example (C++ core in `src/cpp/grail.{hpp,cpp}`, Cython `_GRAILCore`, Python `GRAIL`
wrapper); the steps below use it for illustration.

**1. Read the paper first.** A method only enters the library if it has a peer-reviewed
publication, and the implementation must follow the published algorithm (document any
deviation). Consult the canonical reference (and the author's reference implementation when
available).

**2. Implement the algorithm in C++** under `src/cpp/`:
- a header `src/cpp/include/reachability/grail.hpp` declaring the index type / functions;
- a translation unit `src/cpp/grail.cpp` with the implementation;
- typically a class holding the built index plus a `build(const CSRGraph&)` and a
  `query(vid_t, vid_t)`.

**3. Write C++ unit tests** in `src/cpp/tests/test_grail.cpp` (doctest) and add the test file
+ source to the `cpp_tests` target in `CMakeLists.txt`. Build and run:
```bash
cmake -S . -B build-cpp -DCMAKE_BUILD_TYPE=Debug
cmake --build build-cpp --target cpp_tests && ./build-cpp/cpp_tests
```

**4. Expose it through Cython.** Declare the C++ symbols in `_core.pxd`, add a `cdef` core
class (e.g. `_GRAILCore`) in `_core.pyx` that wraps the built index and calls into it. Build
on top of `Graph` (and `scc_condense` when the method needs a DAG).

**5. Add the C++ source to the extension** by appending `src/cpp/grail.cpp` to `CORE_SOURCES`
in `CMakeLists.txt`.

**6. Write the Python wrapper** implementing `ReachabilityIndex`, decorate it with
`@catalog.register`, give it a `name`, place it in the `static/` module matching
the method's survey index class (`tree_cover.py`, `two_hop.py`, `approximate_tc.py`,
`chain_cover.py`, `other.py`, or `baselines.py`), and add it to the re-exports in
`static/__init__.py`:
```python
@catalog.register
class GRAIL(ReachabilityIndex):
    name = "grail"
    def __init__(self, d: int = 5): ...
    def build(self, graph): ...
    def query(self, u, v): ...
    def query_batch(self, pairs): ...
    @property
    def index_size_bytes(self): ...
```
Method **variants are constructor parameters, not separate classes** (e.g. `GRAIL(d=5)`).

**7. Test for correctness against the oracle.** The pure-Python reachability oracle
(`pyreachability._oracle`) and `BFSDFS` are ground truth. Add property-based tests
(`hypothesis`) asserting `method.query(u, v) == oracle_query(reach, u, v)` over random graphs,
including cyclic ones (to exercise SCC condensation). This is the standard correctness gate
for every method.

**8. Rebuild and run the full suite:**
```bash
pip install -e . && pytest -v
```

## Dynamic methods: what differs

The recipe above is for a **static** method: `build` freezes an index that never
changes again. A **dynamic** method — seeded from a graph, then maintained under
`insert_edge` / `remove_edge` / `insert_vertex` / `remove_vertex` — follows the same
eight steps with four differences:

- It subclasses [`DynamicReachabilityIndex`](../src/pyreachability/dynamic/base.py)
  (an ABC extending `ReachabilityIndex`), not `ReachabilityIndex` directly.
- It declares `supports`, a `frozenset` naming the update operations it actually
  implements (`EDGE_INSERT`, `EDGE_DELETE`, `VERTEX_INSERT`, `VERTEX_DELETE` —
  abilities — plus flags like `EDGE_INSERT_BATCH` and preconditions like
  `ACYCLIC_INSERT_ONLY`). Capabilities are **data, not a class hierarchy**: the
  published dynamic methods do not form a clean Incremental/FullyDynamic lattice
  (U2-hop has vertex deletion but only acyclic edge insertion; DBL is
  insertion-only), so a type hierarchy would have to lie about some of them.
- `build` **seeds** the index rather than freezing it: it establishes the state the
  update operations then evolve, not a read-only artifact.
- Its updates are **total**: inserting what exists and removing what does not are no-ops, an
  inserted edge creates its missing endpoints, and a removed vertex takes its edges with it
  (one `remove_edge` each). Registering the class is enough to have
  [`tests/test_dynamic_updates.py`](../tests/test_dynamic_updates.py) hold it to that, over
  all pairs, after every update.

**Substrate.** The C++ for a dynamic method lives under `src/cpp/dynamic/` (e.g.
[`feline_pk.hpp`/`feline_pk.cpp`](../src/cpp/dynamic/feline_pk.cpp)), parallel to —
not inside — the static core's `src/cpp/`. Critically, it does **not** call
`scc_condense()`: a one-shot Tarjan pass would already be wrong after the first
update. A dynamic method instead maintains its own condensation incrementally
(typically a union-find over SCC representatives plus an explicitly maintained
condensation DAG), folding a component when an inserted edge closes a cycle and
splitting one when a removed edge breaks it.

**DAGGER reuses Feline-PK's frozen substrate, but not its labels.** DAGGER
([`dagger.hpp`/`dagger.cpp`](../src/cpp/dynamic/dagger.cpp)) builds on the same
`DynamicGraph`, `Representative`, and `scc.hpp` (`tarjan_within`) that Feline-PK
does — that substrate stays frozen, untouched by this addition — but adds two units
of its own: [`dagger_labels.hpp`/`dagger_labels.cpp`](../src/cpp/dynamic/dagger_labels.cpp)
(the `k`-dimensional *relaxed* interval labels — GRAIL's tree labels loosened so a
component born from a split can keep sharing its former parent's coordinates
instead of forcing a relabel) and `dagger.{hpp,cpp}` itself (the façade, plus a
DAGGER-local `unordered_map` tracking each `E_DAG` edge's multiplicity — kept local
to DAGGER rather than added to the shared `DynamicGraph`, so Feline-PK's own code
is untouched). One further difference in shape: Feline-PK's `build` seeds the index
vertex-by-vertex and edge-by-edge through the same incremental machinery used
post-build, but DAGGER's `build` runs its own one-shot initial Tarjan condensation
over the whole input, then a batch label assignment (`DaggerLabels::assign_initial`)
— closer to a static method's `build` in shape, even though the state it produces
then evolves under the same `insert_edge`/`remove_edge`/`insert_vertex`/`remove_vertex`
operations as everything else in this section.

**Design note: enumeration cost in Feline-PK's `remove_edge`.** Two operations in
`feline_pk.cpp` scanned the whole maintained digraph instead of touching only the
affected component. The first has been fixed; the second has not.

*Fixed — the inter-component branch.* `components_still_linked` answered "after this
edge is removed, does any other `E` edge still link the same two components?" by
walking every vertex's successor list, O(|V|+|E|), on **every** removal. Profiling
showed it dominated outright: the median `remove_edge` grew 39µs → 125µs → 605µs
across 5.6k, 12.5k and 38.8k vertices, and reached **57.6 ms** on a 3.77M-vertex
citation graph, where mean ≈ median ≈ p95 confirmed the scan ran unconditionally.
The mitigation this note used to defer — a per-`E_DAG`-edge multiplicity counter
(`FelinePK::mult_`) — is now implemented: an `E_DAG` edge exists exactly while the
number of distinct `E` edges backing it is positive, so a removal decrements and
tests in O(1). Measured after: 1.0µs, 1.6µs, 6.4µs on the same three graphs, and
**6.2µs** on the 3.77M-vertex one — a **9,279×** improvement there, and one that no
longer grows with |V| the way the scan did.

The counter has three non-obvious obligations, each guarded by a named test and proven
by mutation against the time-axis oracle: re-inserting an already-present `E` edge must
not bump it (E is a simple digraph, so the edge would otherwise become undrainable); a
fold must **sum** the counts of the edges it collapses; and a split's rebuild must count
each distinct `E` edge once, though it discovers cross-partition edges twice.

It also stores **only the counts above one** — an `E_DAG` edge absent from the map is
backed by exactly one `E` edge. That is not a micro-optimisation: a count above one needs
two distinct `E` edges between the same pair of components, which cannot happen at all
until a fold builds a component with more than one member, so on an SCC-condensed input
every single count is 1. Storing them cost 16.5M entries, ~395 MB, and 17% of the build
time on the citation graph, all to record a value the absence of an entry already implies.
The convention lives in three accessors (`mult_of`/`bump_mult`/`drop_mult`) and nothing
else touches the map, so it cannot be half-applied.

*Not fixed — the member collection.* `split_component` still enumerates a
component's members by scanning every vertex's representative, O(|V|), because
union-find alone cannot list a set's members. The mitigation is an explicit member
list maintained per component, which would make the collection O(|C|); it stays
unbuilt until profiling shows it dominates in turn. This is the note the
`// ... (see the design note on enumeration cost)` comment in `feline_pk.cpp`
points to.

**Design note: Feline-PK's positive cut, and why it decays.** The static FELINE decides a
*reachable* pair outright, with a min-post nesting test over a spanning forest; the dynamic
query had only the dominance negative cut, so every TRUE answer walked the DAG. On identical
graphs and pairs the static answered TRUE in 0.19–0.27µs with a **flat** p95 while the
dynamic took 2.36–2.50µs with a p95 near 9µs — and FALSE answers were already at parity, so
the whole gap sat on the positive side.

`PositiveCut` closes it, with one property that shapes everything else: unlike the dominance
cut, which is *conservative* — corrupt it and queries do extra work but stay correct — a
stale positive cut answers **TRUE when the truth is FALSE**. So labels are only ever
**dropped**, never repaired. The cut decays instead of going stale, and
`relabel_positive_cut()` is an explicit, caller-paid O(|V|+|E|) (7.3s on the citation graph).

Only two events can falsify a claim, and the first non-obvious result is how few:
- **Inserting an edge is free, with or without a fold.** Both only *add* reachability, so no
  existing claim can turn false; and since no coordinate moves, no new claim appears either.
  Folds are the common structural event, so this matters a great deal.
- **Removing an edge is free** unless it drops the last `E` edge backing a forest edge —
  and even then the subtree below is not thrown away. It is **slid**, by one constant, into
  a coordinate range past every number in use: the claims reaching into it from above die,
  which is exactly what the lost edge falsified, while the claims inside it survive, since
  a constant offset preserves nesting and the forest edges below were never touched. No
  claim ever pointed the other way, because a subtree is closed under descendants. Same
  O(|subtree|) walk as discarding it, and it is what removes the decay below.
- **Splitting a component** is the dangerous mirror, and invalidating only its members is
  **not enough**: a claim between two nodes *outside* it breaks when its tree path ran
  *through* a member. Every member's subtree goes. (Mutation-tested — the members-only
  version does produce a wrong TRUE.)

Measured on TRUE answers: 0.92→0.42µs, 2.66→0.43µs, 11.11→0.77µs across the three graphs.

Decay was the open question, and sliding the subtree closed it. While a removal discarded
the subtree, the rate depended sharply on structure — `human` has 39.6k edges over 38.8k
vertices, nearly a tree, so almost every edge is a forest edge carrying its own subtree, and
1,000 removals left **24%** of the labels (14,000 left 0.8%), while the citation graph at
degree 4.4 barely shed any. Sliding instead of discarding removes the dependence entirely:
**14,000 removals now leave 100%** on both graphs. That is why no rebuild policy was built —
the amortised relabelling the design listed as the obvious next step turned out to have
nothing left to amortise. `relabel_positive_cut()` remains, for a caller who wants a forest
that reflects the graph's current shape rather than its history.

**Design note: scratch buffers on the traversal paths.** These traversals run once or twice
per operation and usually touch a handful of vertices, which makes them look like obvious
candidates for a reused buffer. Two rounds of measurement say otherwise, and the trap is
worth recording because both wrong answers looked right at small scale:

- Keeping the hash sets alive and **clearing** them cost 2× on insertion (1.72→3.36 µs/edge
  at 39.6k edges): `clear()` is O(bucket_count), so one wide traversal taxes every narrow one
  after it. The tell was the spread — the median tripled while the *minimum* stayed at
  baseline, because runs that happened to stay small never grew the buckets.
- Replacing `clear()` with a generation stamp fixed that (1.65 µs/edge) and then made the
  3.77M-vertex build **worse than either** — 684.8s → 820.1s — because the map grows toward
  the vertex count and the build pays every rehash on the way up. The op replay afterwards
  ran on the fully grown map and looked excellent, which is exactly how a front-loaded cost
  hides.

So the **persistence** was the mistake, not the clearing. The sets are constructed per call,
where a small traversal gets a small container with good locality; the **stacks are reused**,
because `clear()` on a vector of trivial types is O(1) and has no equivalent trap. Final:
1.586 µs/edge against the 1.721 this work started from, and the citation-graph build at
600.1s against 604.7s — with the multiplicity counter and the positive cut both included.

## Testing strategy

- **Oracle:** `BFSDFS` and the independent pure-Python `reachable_set` are ground truth.
- **Property-based:** `hypothesis` generates random digraphs and cross-checks each method's
  answers against the oracle for all vertex pairs.
- **C++ unit tests:** `doctest` covers core components (CSR construction, Tarjan, traversal).
- **Doctests:** every method's docstring `Examples` block runs as a test (`--doctest-modules`
  is wired into `pyproject.toml`). They are executable documentation, so nothing else would
  notice them going stale.
- **CI:** the full suite runs on Linux/macOS/Windows across Python 3.9–3.13.

### Dynamic methods need a time axis

A static index is a function of its input: build once, check the answers. A dynamic one is a
*state machine*, and a wrong state can keep answering correctly for a while. Two additions
carry that weight, and neither is optional for a dynamic method:

- **All-pairs check after *every* update, not at the end.** `tests/test_feline_pk.py`
  generates update sequences with `hypothesis` and re-checks every pair against the oracle
  after each one; `src/cpp/tests/test_dyn_stress.cpp` does the same in C++ against an
  *independent* `DynamicGraph` fed the same operations. Checking only at the end names the
  wrong culprit — the operation that broke the invariant may be dozens of steps back.
  The oracle must be independent: reading the index's own graph would make it share a
  failure mode with the subject, and both would agree while both were wrong.
- **The index invariant, checked directly.** The dominance cut is *conservative* — a corrupted
  X/Y order degrades into extra traversal, not wrong answers, so a reachability oracle alone
  can stay green over a broken index on small graphs. The C++ stress asserts every `E_DAG`
  edge is increasing in both coordinates after each operation.

This is not belt-and-braces. Both of the corrections in
[`fidelity.md`](fidelity.md#feline-pk--the-thesiss-alg-10-reorder-is-not-implemented-as-written)
are invisible to inspection and pass every small fixed example; they surface only under
randomised all-pairs stress. Porting Feline-PK reproduced that independently: a mutation to
`fold_cycle`'s rewiring slipped past a hand-written test and was caught by the per-update
oracle with a three-operation counterexample — because folded members keep their pre-fold
coordinates, so a `build()`-then-`query()` snapshot still looks right by coordinate dominance
alone. Only a *subsequent* structural change exposes it.
