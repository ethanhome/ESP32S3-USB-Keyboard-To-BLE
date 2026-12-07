#include "LedPattern.h"

namespace {
// Each pattern is `pulses` flashes of `onMs`, separated by `offMs`.
struct Shape {
  uint8_t pulses;
  uint16_t onMs;
  uint16_t offMs;
};

Shape shapeOf(LedPattern::Kind kind) {
  switch (kind) {
  case LedPattern::Unlocked:
    return {2, 60, 60};
  case LedPattern::KeyPress:
    return {1, 50, 0};
  case LedPattern::Locked:
  default:
    return {1, 1000, 0};
  }
}
} // namespace

void LedPattern::play(Kind kind, uint32_t nowMs) {
  if (isPlaying(nowMs))
    return;
  _playing = true;
  _kind = kind;
  _startMs = nowMs;
}

bool LedPattern::isPlaying(uint32_t nowMs) {
  if (!_playing)
    return false;
  const Shape shape = shapeOf(_kind);
  // Forget a finished pattern, or it would replay once millis() wraps.
  if (nowMs - _startMs >= uint32_t(shape.onMs + shape.offMs) * shape.pulses)
    _playing = false;
  return _playing;
}

bool LedPattern::isOn(uint32_t nowMs) {
  if (!isPlaying(nowMs))
    return false;
  const Shape shape = shapeOf(_kind);
  return (nowMs - _startMs) % (shape.onMs + shape.offMs) < shape.onMs;
}
