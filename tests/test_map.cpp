#include "map.h"

#include <QApplication>
#include <cstdio>

int main(int argc, char **argv) {
    QApplication app(argc, argv);
    Map map;
    map.resize(900, 482);
    const auto render = [&map] { return map.grab().toImage(); };
    const auto empty = render();
    map.setRobotPosition(3, {0.25, 0.25}, 90);
    const auto direct = render();
    map.setRadarPosition(3, {0.75, 0.75});
    map.setRadarPosition(101, {0.5, 0.5});
    const auto combined = render();
    if (direct == empty || combined == direct) {
        std::fprintf(stderr, "Expected both position sources to draw markers\n");
        return 1;
    }
    map.clearRadarPositions();
    if (render() != direct) {
        std::fprintf(stderr, "Radar reset must restore only the direct position\n");
        return 1;
    }
    map.setRadarPosition(3, {0.75, 0.75});
    map.setRobotPosition(3, {0.25, 0.25}, 90);
    if (render() != direct) {
        std::fprintf(stderr, "A newer direct position must supersede radar\n");
        return 1;
    }
    map.clearRobotPositions();
    if (render() != empty) {
        std::fprintf(stderr, "Disconnect must remove all positions\n");
        return 1;
    }
    return 0;
}
