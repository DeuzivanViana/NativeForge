#include "score.h"

int pointsFor(double secondsSinceLastHit) {
    return secondsSinceLastHit < 0.5 ? 3 : 1;
}
