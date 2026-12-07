#pragma once
#include <stdint.h>

/**
 * @brief Non-blocking LED feedback for Keyboard Lock. Start a pattern with
 * play() and poll isOn() to drive the pin. A pattern runs to completion: play()
 * is ignored while one is still running.
 */
class LedPattern {
public:
  enum Kind {
    Locked,   ///< On for 1 s.
    Unlocked, ///< Two 60 ms flashes, 60 ms apart.
    KeyPress, ///< One 50 ms flash: a key was pressed while locked.
  };
  /** @brief Starts a pattern at nowMs, unless one is still running. */
  void play(Kind kind, uint32_t nowMs);
  /** @brief Whether the LED should be lit at nowMs. */
  bool isOn(uint32_t nowMs);

private:
  bool isPlaying(uint32_t nowMs);

  bool _playing = false;
  Kind _kind = Locked;
  uint32_t _startMs = 0;
};
