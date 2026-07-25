# distutils: language = c++
# C++ declarations shared across the Cython module live here as the project grows.
from libcpp.vector cimport vector
from libcpp.utility cimport pair
from libcpp cimport bool as cbool

cdef extern from "reachability/csr_graph.hpp" namespace "reachability":
    ctypedef int vid_t
    cdef cppclass CSRGraph:
        CSRGraph() except +
        CSRGraph(vid_t, const vector[vid_t]&, const vector[vid_t]&) except +
        vid_t num_nodes() const
        size_t num_edges() const
        const vid_t* out_begin(vid_t) const
        const vid_t* out_end(vid_t) const

cdef extern from "reachability/bfsdfs.hpp" namespace "reachability":
    cbool bfs_reaches(const CSRGraph&, vid_t, vid_t) nogil

cdef extern from "reachability/scc.hpp" namespace "reachability":
    cdef cppclass Condensation:
        vector[vid_t] comp
        vid_t num_comp
        CSRGraph dag
        vector[vid_t] topo_order
    Condensation scc_condense(const CSRGraph&) except +

cdef extern from "reachability/grail.hpp" namespace "reachability":
    cdef cppclass Grail:
        Grail() except +
        void build(const CSRGraph&, int, unsigned int, cbool) except +
        cbool reaches(vid_t, vid_t) nogil
        size_t index_size_bytes()
        int dim()

cdef extern from "reachability/feline.hpp" namespace "reachability":
    cdef cppclass Feline:
        Feline() except +
        void build(const CSRGraph&, cbool) except +
        cbool reaches(vid_t, vid_t) nogil
        size_t index_size_bytes()

cdef extern from "reachability/pll.hpp" namespace "reachability":
    cdef cppclass PLL:
        PLL() except +
        void build(const CSRGraph&) except +
        cbool query(vid_t, vid_t) nogil
        size_t index_size_bytes()

cdef extern from "reachability/tc.hpp" namespace "reachability":
    cdef cppclass TC:
        TC() except +
        void build(const CSRGraph&) except +
        cbool query(vid_t, vid_t) nogil
        size_t index_size_bytes()

cdef extern from "reachability/treecover.hpp" namespace "reachability":
    cdef cppclass TreeCover:
        TreeCover() except +
        void build(const CSRGraph&) except +
        cbool query(vid_t, vid_t) nogil
        size_t index_size_bytes()

cdef extern from "reachability/bfl.hpp" namespace "reachability":
    cdef cppclass BFL:
        BFL() except +
        void build(const CSRGraph&, int, unsigned int) except +
        cbool reaches(vid_t, vid_t) nogil
        size_t index_size_bytes()

cdef extern from "reachability/chaincover.hpp" namespace "reachability":
    cdef cppclass ChainCover:
        ChainCover() except +
        void build(const CSRGraph&) except +
        cbool query(vid_t, vid_t) nogil
        size_t index_size_bytes()

cdef extern from "reachability/preach.hpp" namespace "reachability":
    cdef cppclass PReaCH:
        PReaCH() except +
        void build(const CSRGraph&) except +
        cbool reaches(vid_t, vid_t) nogil
        size_t index_size_bytes()

cdef extern from "reachability/twohop.hpp" namespace "reachability":
    cdef cppclass TwoHop:
        TwoHop() except +
        void build(const CSRGraph&) except +
        cbool query(vid_t, vid_t) nogil
        size_t index_size_bytes()

cdef extern from "reachability/tflabel.hpp" namespace "reachability":
    cdef cppclass TFLabel:
        TFLabel() except +
        void build(const CSRGraph&) except +
        cbool query(vid_t, vid_t) nogil
        size_t index_size_bytes()

cdef extern from "reachability/tol.hpp" namespace "reachability":
    cdef cppclass TOL:
        TOL() except +
        void build(const CSRGraph&) except +
        cbool query(vid_t, vid_t) nogil
        size_t index_size_bytes()

cdef extern from "reachability/two_hop.hpp" namespace "reachability":
    cdef cppclass TwoHopLabels:
        vector[vector[vid_t]] Lout
        vector[vector[vid_t]] Lin

cdef extern from "reachability/hl.hpp" namespace "reachability":
    cdef cppclass HL:
        HL() except +
        void build(const CSRGraph&, int) except +
        cbool query(vid_t, vid_t) nogil
        size_t index_size_bytes()
        const TwoHopLabels& labels()

cdef extern from "reachability/oreach.hpp" namespace "reachability":
    cdef cppclass OReach:
        OReach() except +
        void build(const CSRGraph&, int, int, int, int, unsigned int) except +
        cbool reaches(vid_t, vid_t) nogil
        size_t index_size_bytes()

cdef extern from "reachability/threehop.hpp" namespace "reachability":
    cdef cppclass ThreeHop:
        ThreeHop() except +
        void build(const CSRGraph&) except +
        cbool query(vid_t, vid_t) nogil
        size_t index_size_bytes()

cdef extern from "reachability/pathhop.hpp" namespace "reachability":
    cdef cppclass PathHop:
        PathHop() except +
        void build(const CSRGraph&) except +
        cbool query(vid_t, vid_t) nogil
        size_t index_size_bytes()

cdef extern from "reachability/ferrari.hpp" namespace "reachability":
    cdef cppclass Ferrari:
        Ferrari() except +
        void build(const CSRGraph&, int, int, int) except +
        cbool reaches(vid_t, vid_t) nogil
        size_t index_size_bytes()

cdef extern from "reachability/dual.hpp" namespace "reachability":
    cdef cppclass DualLabeling:
        DualLabeling() except +
        void build(const CSRGraph&) except +
        cbool query(vid_t, vid_t) nogil
        size_t index_size_bytes()

cdef extern from "reachability/treesspi.hpp" namespace "reachability":
    cdef cppclass TreeSSPI:
        TreeSSPI() except +
        void build(const CSRGraph&) except +
        cbool reaches(vid_t, vid_t) nogil
        size_t index_size_bytes()

cdef extern from "reachability/gripp.hpp" namespace "reachability":
    cdef cppclass GRIPP:
        GRIPP() except +
        void build(const CSRGraph&) except +
        cbool reaches(vid_t, vid_t) nogil
        size_t index_size_bytes()

cdef extern from "reachability/pathtree.hpp" namespace "reachability":
    cdef cppclass PathTree:
        PathTree() except +
        void build(const CSRGraph&) except +
        cbool query(vid_t, vid_t) nogil
        size_t index_size_bytes()

cdef extern from "reachability/ip.hpp" namespace "reachability":
    cdef cppclass IP:
        IP() except +
        void build(const CSRGraph&, int, int, int, int, unsigned int) except +
        cbool reaches(vid_t, vid_t) nogil
        size_t index_size_bytes()

cdef extern from "reachability/optchaincover.hpp" namespace "reachability":
    cdef cppclass OptimalChainCover:
        OptimalChainCover() except +
        void build(const CSRGraph&) except +
        cbool query(vid_t, vid_t) nogil
        size_t index_size_bytes()
        int num_chains()

cdef extern from "reachability/dynamic/positive_cut.hpp" namespace "reachability::dynamic":
    cdef cppclass PositiveCut:
        size_t labelled_count()

cdef extern from "reachability/dynamic/feline_pk.hpp" namespace "reachability::dynamic":
    ctypedef unsigned int vertex_t
    cdef cppclass FelinePK:
        FelinePK() except +
        void insert_vertex(vertex_t) except +
        void remove_vertex(vertex_t) except +
        void insert_edge(vertex_t, vertex_t) except +
        void remove_edge(vertex_t, vertex_t) except +
        cbool reachable(vertex_t, vertex_t) except +
        void relabel_positive_cut() except +
        const PositiveCut& positive_cut()
        size_t index_size_bytes()

cdef extern from "reachability/dynamic/dagger.hpp" namespace "reachability::dynamic":
    # vertex_t reused from the feline_pk block above -- do not redeclare it.
    cdef cppclass Dagger:
        Dagger(int, unsigned int) except +
        void build(const vector[vertex_t]&, const vector[pair[vertex_t, vertex_t]]&) except +
        void insert_vertex(vertex_t) except +
        void remove_vertex(vertex_t) except +
        void insert_edge(vertex_t, vertex_t) except +
        void remove_edge(vertex_t, vertex_t) except +
        cbool reachable(vertex_t, vertex_t) except +
        size_t index_size_bytes()
