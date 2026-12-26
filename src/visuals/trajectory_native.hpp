#pragma once

#include "trajectory.hpp"
#include <memory>

class PlayerObject;
class GJBaseGameLayer;

namespace trbot::prediction {
bool simulating();
bool simulating(GJBaseGameLayer* layer);
bool interceptDeath(PlayerObject* player);
void observeDelta(PlayerObject* player, float delta);
float playerDelta(GJBaseGameLayer* layer);

class Simulator {
    struct Storage;
    std::unique_ptr<Storage> data;
public:
    Simulator();
    ~Simulator();
    void reset();
    bool run(GJBaseGameLayer* layer, const TrajectoryOptions& options, float delta, Forecast& paths);
};
}
