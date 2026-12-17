# Declarations other Cython modules cimport: qplot and quanta use the typed classes below
# directly, so calls between the modules are C calls, not Python attribute lookups.

cdef class Env:
    cdef public dict vars       # name -> value (int, Fraction, float, complex or str)
    cdef public dict funcs      # name -> UserFunc
    cdef public int depth       # user function calls in progress
    cdef public int prec        # significant digits of approximations


cdef class Node:
    cdef public int pos         # first character of the source this node came from
    cdef public int end         # one past its last character
    cpdef object ev(self, Env env)
    cpdef bint mentions(self, frozenset names, Env env)
    cdef FNode fc(self, Env env, dict bind)


cdef class FNode:
    """An expression compiled for one double variable: no objects, no GIL."""
    cdef double fv(self, double x) noexcept nogil


cpdef FNode compile_float(Node node, Env env, str var=*)
