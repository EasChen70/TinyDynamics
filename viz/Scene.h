#pragma once

#include "raylib.h"

// One visualizer scene (playground now; servo scope and lidar sandbox later).
//
// main.cpp owns the frame loop and calls, once per frame and in this order:
//   handleKeys()  only while ImGui does not want the keyboard
//   update(dt)    advance the simulation by frameSeconds of wall (or fixed) time [s]
//   draw(canvas)  raylib drawing inside `canvas` (screen pixels), between BeginDrawing/rlImGuiBegin
//   gui()         ImGui widgets, inside the scene's tab of the right-hand panel
//
// Scenes only call the library; physics lives in include/td/, not here.
struct Scene {
    virtual ~Scene() = default;
    virtual const char* name() const = 0;
    virtual void update(float frameSeconds) = 0;
    virtual void draw(Rectangle canvas) = 0;
    virtual void gui() = 0;
    virtual void handleKeys() {}
};
