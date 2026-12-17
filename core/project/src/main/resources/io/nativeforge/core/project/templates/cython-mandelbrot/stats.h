#ifndef STATS_H
#define STATS_H

/* Plain C, called from Cython through "cdef extern from" in main.pyx. */
double stats_mean(const double *values, int count);
double stats_stddev(const double *values, int count);

#endif
