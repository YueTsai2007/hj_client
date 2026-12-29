#include "field.h"
#include "topics.h"

#include <cmath>
#include <cstdio>
#include <cstdlib>

namespace {
int failures = 0;

void expect(bool cond, const char *message) {
    if (!cond) {
        std::fprintf(stderr, "FAIL: %s\n", message);
        ++failures;
    }
}
} // namespace

int main() {
    double nx = -1, ny = -1;
    expect(field::toNormalized(0.8, 0.9, &nx, &ny), "red corner meters stay on field");
    expect(std::fabs(nx - 0.8 / 28.0) < 1e-9, "0.8m x normalizes by 28");
    expect(std::fabs(ny - 0.9 / 15.0) < 1e-9, "0.9m y normalizes by 15");

    expect(field::toNormalized(1.2, 1.2, &nx, &ny), "1.2m is valid meters, not dropped");
    expect(nx > 0.0 && nx < 0.1 && ny > 0.0 && ny < 0.1, "1.2m stays near origin");

    expect(!field::toNormalized(30.0, 1.0, &nx, &ny), "x beyond 28m is rejected");
    expect(!field::toNormalized(1.0, -0.1, &nx, &ny), "negative y is rejected");
    expect(field::toNormalized(28.0, 15.0, &nx, &ny), "far corner is inclusive");
    expect(std::fabs(nx - 1.0) < 1e-12 && std::fabs(ny - 1.0) < 1e-12, "far corner maps to 1,1");

    expect(topics::timeoutMs("GameStatus") == 3000, "GameStatus timeout");
    expect(topics::timeoutMs("GlobalUnitStatus") == 2500, "GlobalUnitStatus timeout");
    expect(topics::timeoutMs("GlobalLogisticsStatus") == 2500, "GlobalLogisticsStatus timeout");
    expect(topics::timeoutMs("RobotDynamicStatus") == 800, "RobotDynamicStatus timeout");
    expect(topics::timeoutMs("RadarInfoToClient") == 1200, "Radar timeout");
    expect(topics::hz("Event") == 0, "Event is trigger-based");
    expect(topics::hz("PenaltyInfo") == 0, "PenaltyInfo is trigger-based");
    expect(topics::timeoutMs("RobotInjuryStat") == 3000, "missing topic fallback filled");
    expect(topics::hz("CustomByteBlock") == 50, "CustomByteBlock hz");
    expect(topics::timeoutMs("NoSuchTopic") == 3000, "unknown topic fallback");

    if (failures) {
        std::fprintf(stderr, "%d checks failed\n", failures);
        return 1;
    }
    std::puts("hj_logic_tests: ok");
    return 0;
}
