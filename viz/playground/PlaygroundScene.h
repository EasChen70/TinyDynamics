#pragma once

#include <vector>

#include "Scene.h"
#include "playground/PlaygroundModel.h"

// Physics playground: (A) damped rotational spring with an explicit-Euler ghost,
// (B) projectile against its exact parabola. Drawing and panels only: every
// number shown comes from PlaygroundModel, which in turn only calls the library.
//
// Parameter handling (spec §1.3):
//   live     I, k, c -> setSpringParams(); dt -> setDt(); sim speed is scene-side.
//   on reset theta0, m, v0, alpha are held in `pending*` and handed to the model
//            right before reset(), so the model and the drawing never disagree
//            about which launch is in flight.
class PlaygroundScene : public Scene {
  public:
    explicit PlaygroundScene(const SpringParams& spring = {},
                             const ProjectileParams& projectile = {}, float dt = 0.01f,
                             float speed = 1.0f);

    const char* name() const override { return "Playground"; }
    void update(float frameSeconds) override;
    void draw(Rectangle canvas) override;
    void gui() override;
    void handleKeys() override;

  private:
    void resetAll();
    void stepOnce();
    void pushTrail();
    void applyLiveSpring();

    void drawSpring(Rectangle panel) const;
    void drawProjectile(Rectangle panel) const;
    void drawBadges(Rectangle canvas) const;

    void guiControls();
    void guiReadouts();
    void guiPlots();

    PlaygroundModel model_;

    // UI copies of the parameters. `spring_.initialAngle` and `projectile_` are
    // pending until reset; `appliedInitialAngle_` is what the model last reset with.
    SpringParams spring_;
    ProjectileParams projectile_;
    float appliedInitialAngle_;
    float dt_;
    float speed_;

    bool paused_ = false;
    bool showGhost_ = true;

    // Per-frame bookkeeping for readouts and badges.
    int stepsThisFrame_ = 0;
    int manualSteps_ = 0;
    bool capped_ = false;
    double rateWindowSeconds_ = 0.0;
    long long rateWindowSteps_ = 0;
    double stepsPerSecond_ = 0.0;

    // Projectile trail in world coordinates [m]; cleared on reset.
    std::vector<Vec2> trail_;
};
