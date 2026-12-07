#include "rank.h"

double readiness_score(double coverage, double success)
{
    double c = coverage < 0 ? 0 : (coverage > 1 ? 1 : coverage);
    double s = success < 0 ? 0 : (success > 1 ? 1 : success);
    return 60.0 * c + 40.0 * s;
}

const char *rank_title(double readiness)
{
    if (readiness >= 90) return "Legend - retirement secured";
    if (readiness >= 70) return "Hero - almost there";
    if (readiness >= 40) return "Adventurer - on the road";
    if (readiness >= 15) return "Apprentice - quest started";
    return "Newcomer - time to begin";
}
