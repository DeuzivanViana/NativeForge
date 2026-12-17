#include "stats.h"

#include <math.h>

double stats_mean(const double *values, int count) {
    if (count <= 0) return 0.0;
    double sum = 0.0;
    for (int i = 0; i < count; i++) sum += values[i];
    return sum / count;
}

double stats_stddev(const double *values, int count) {
    if (count <= 1) return 0.0;
    double mean = stats_mean(values, count);
    double sum = 0.0;
    for (int i = 0; i < count; i++) sum += (values[i] - mean) * (values[i] - mean);
    return sqrt(sum / (count - 1));
}
