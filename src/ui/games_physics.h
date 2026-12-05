#pragma once

#include <stdint.h>

// Pure game physics, free of Arduino/display dependencies so the host test in
// scripts/test_game_physics.cpp compiles it directly.
//
// One tick is kTickMs. Speeds are pixels/second so raising the tick rate
// changes smoothness, not gameplay pace.
namespace ui::games::physics {

constexpr int16_t kScreenWidth = 128;
constexpr int16_t kGroundY = 53;
constexpr int16_t kPlayerX = 18;
constexpr int16_t kPlayerSize = 8;
constexpr int16_t kObstacleW = 7;
constexpr int16_t kObstacleH = 12;
constexpr int16_t kPipeGapH = 28;
constexpr int16_t kPipeSpacing = 62;

constexpr uint32_t kTickMs = 25;
constexpr int16_t kObstaclePixelsPerSecond = 70;
constexpr int16_t kFlappyPixelsPerSecond = 50;
constexpr int16_t kGravityPerTick = 10;  // 400 px/s^2 at 25 ms
constexpr int16_t kDinoJumpVelocity = -140;
constexpr int16_t kFlappyFlapVelocity = -100;
constexpr uint32_t kTicksPerScorePoint = 8;

struct State {
  bool flappy = false;
  int16_t obstacleX = 0;
  int16_t secondaryObstacleX = -1;
  int16_t playerY = 0;
  int16_t velocityY = 0;  // pixels/second; negative = rising
  int16_t obstacleY = 0;
  int16_t obstacleHeight = kObstacleH;
  int16_t gapTop = 18;
  int16_t secondaryGapTop = 18;
  int32_t obstacleRemainder = 0;  // milli-pixels not yet applied
  int32_t playerRemainder = 0;
  uint32_t randomState = 1;
  uint32_t ticks = 0;
  bool over = false;
  bool birdObstacle = false;
};

inline int16_t restY() { return kGroundY - kPlayerSize; }
inline int16_t startY(bool flappy) { return flappy ? 30 : restY(); }
inline uint32_t ticksToScore(uint32_t ticks) { return ticks / kTicksPerScorePoint; }

inline uint32_t nextRandom(State& state) {
  uint32_t value = state.randomState;
  value ^= value << 13;
  value ^= value >> 17;
  value ^= value << 5;
  state.randomState = value == 0 ? 1 : value;
  return state.randomState;
}

inline int16_t randomRange(State& state, int16_t minimum, int16_t maximum) {
  return static_cast<int16_t>(minimum + nextRandom(state) %
                                             static_cast<uint32_t>(maximum - minimum + 1));
}

inline void reset(State& state, bool flappy, uint32_t seed = 1) {
  state = State{};
  state.flappy = flappy;
  state.randomState = seed == 0 ? 1 : seed;
  state.obstacleX = flappy ? 42 : kScreenWidth;
  if (flappy) state.secondaryObstacleX = state.obstacleX + kPipeSpacing;
  state.playerY = startY(flappy);
  state.obstacleY = kGroundY - kObstacleH;
  state.gapTop = randomRange(state, 10, 22);
  state.secondaryGapTop = randomRange(state, 10, 22);
}

inline void jump(State& state) {
  if (state.over) return;
  // Dino can only jump off the ground; Flappy flaps any time.
  if (!state.flappy && state.playerY >= restY()) state.velocityY = kDinoJumpVelocity;
  else if (state.flappy) state.velocityY = kFlappyFlapVelocity;
}

inline void step(State& state) {
  ++state.ticks;

  const int16_t speed = state.flappy ? kFlappyPixelsPerSecond : kObstaclePixelsPerSecond;
  state.obstacleRemainder += speed * static_cast<int32_t>(kTickMs);
  const int16_t obstacleMove = static_cast<int16_t>(state.obstacleRemainder / 1000);
  state.obstacleX -= obstacleMove;
  state.obstacleRemainder %= 1000;
  if (state.flappy) {
    state.secondaryObstacleX -= obstacleMove;
  }

  state.playerRemainder += state.velocityY * static_cast<int32_t>(kTickMs);
  state.playerY += static_cast<int16_t>(state.playerRemainder / 1000);
  state.playerRemainder %= 1000;
  state.velocityY += kGravityPerTick;
  if (state.playerY >= restY()) {
    state.playerY = restY();
    state.velocityY = 0;
    state.playerRemainder = 0;
    if (state.flappy) state.over = true;  // Flappy dies on the ground, Dino runs
  }

  if (state.flappy) {
    if (state.obstacleX + kObstacleW < 0) {
      state.obstacleX = state.secondaryObstacleX + kPipeSpacing;
      state.gapTop = randomRange(state, 10, 22);
    }
    if (state.secondaryObstacleX + kObstacleW < 0) {
      state.secondaryObstacleX = state.obstacleX + kPipeSpacing;
      state.secondaryGapTop = randomRange(state, 10, 22);
    }
  } else if (state.obstacleX + kObstacleW < kPlayerX) {
    state.obstacleX = kScreenWidth + randomRange(state, 28, 72);
    state.birdObstacle = (nextRandom(state) % 3U) == 0;
    state.obstacleHeight = randomRange(state, 7, 16);
    state.obstacleY = state.birdObstacle
                          ? randomRange(state, 27, 40)
                          : static_cast<int16_t>(kGroundY - state.obstacleHeight);
  }

  const auto collides = [&state](int16_t obstacleX, int16_t pipeGapTop) {
    const int16_t width = state.birdObstacle ? 10 : kObstacleW;
    if (obstacleX >= kPlayerX + kPlayerSize ||
        obstacleX + width <= kPlayerX) return false;
    if (state.flappy) {
      return state.playerY < pipeGapTop ||
             state.playerY + kPlayerSize > pipeGapTop + kPipeGapH;
    }
    if (state.birdObstacle) {
      return state.playerY < state.obstacleY + 5 &&
             state.playerY + kPlayerSize > state.obstacleY;
    }
    return state.playerY + kPlayerSize > state.obstacleY;
  };
  if (collides(state.obstacleX, state.gapTop) ||
      (state.flappy && collides(state.secondaryObstacleX, state.secondaryGapTop))) {
    state.over = true;
  }
}

inline void advance(State& state, uint32_t steps) {
  if (state.over) return;
  for (uint32_t i = 0; i < steps; ++i) {
    if (state.over) return;
    step(state);
  }
}

}  // namespace ui::games::physics
