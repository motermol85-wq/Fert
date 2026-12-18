// Dumps the boxes of a posed bot as text (for tools/bot_preview.py): "x y z ex ey ez ax.. color seg"
#include <cstdio>
#include <cstdlib>

#include "game/BotModel.h"

int main(int argc, char** argv) {
    game::BotPoseIn in;
    in.phase = argc > 1 ? static_cast<float>(std::atof(argv[1])) : 0.0f;
    in.speed = argc > 2 ? static_cast<float>(std::atof(argv[2])) : 0.0f;
    in.aim = argc > 3 ? static_cast<float>(std::atof(argv[3])) : 0.0f;
    in.team = argc > 4 ? std::atoi(argv[4]) : 0;
    in.flinch = argc > 5 ? static_cast<float>(std::atof(argv[5])) : 0.0f;
    game::BotRig rig;
    game::BuildBot(in, rig);
    for (const game::BotBox& b : rig.boxes)
        std::printf("%f %f %f %f %f %f %f %f %f %f %f %f %f %f %f %f %f %f %d\n", b.center.x, b.center.y, b.center.z, b.half.x, b.half.y,
                    b.half.z, b.ax[0].x, b.ax[0].y, b.ax[0].z, b.ax[1].x, b.ax[1].y, b.ax[1].z, b.ax[2].x, b.ax[2].y, b.ax[2].z,
                    b.color.x, b.color.y, b.color.z, b.seg);
    // gun origin
    std::printf("GUN %f %f %f %f %f %f\n", rig.gun.m[12], rig.gun.m[13], rig.gun.m[14], rig.gun.m[8], rig.gun.m[9], rig.gun.m[10]);
}
