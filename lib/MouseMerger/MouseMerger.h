#pragma once
#include <stddef.h>
#include <stdint.h>

/** @brief One merged boot mouse report, ready to send. */
struct MouseReport {
  uint8_t buttons; ///< Button bits, button 1 in bit 0.
  int8_t x;
  int8_t y;
  int8_t wheel;
};

/**
 * @brief Merges mouse reports from every mouse into the reports sent to the
 * computer. Buttons are OR-ed across mice and movement is summed; values
 * past +-127, including 16-bit movement from one report, carry over to later
 * reports. Every change of the merged buttons is kept as its own report, so a
 * press and release between two takes both reach the computer. Pure logic:
 * callers feed it and send what it returns.
 */
class MouseMerger {
public:
  /** Mice whose buttons are tracked at once (real and the 9 injectable ones);
   * more just move. */
  static constexpr size_t MAX_MICE = 12;
  /** Reports waiting behind button changes. */
  static constexpr size_t QUEUE_SIZE = 16;
  /** Queue entries that movement alone may fill; the rest are kept for
   * button changes, so a full queue drops movement, not clicks. */
  static constexpr size_t MOVEMENT_SLOTS = 8;

  /** @brief Feeds one decoded report from one mouse. */
  void onReport(uint16_t mouse, uint8_t buttons, int16_t x, int16_t y,
                int16_t wheel);

  /** @brief A mouse went away: its buttons count as released. */
  void onGone(uint16_t mouse);

  /**
   * @brief Drops everything pending and forgets every mouse's buttons, without
   * a release report; the caller releases the computer itself if needed.
   */
  void clear();

  /**
   * @brief Takes the next report to send.
   * @return false if there is nothing to send.
   */
  bool next(MouseReport &report);

private:
  struct Mouse {
    uint16_t id;
    uint8_t buttons;
  };
  struct Segment {
    uint8_t buttons;
    int32_t x, y, wheel;
    bool moving() const { return x != 0 || y != 0 || wheel != 0; }
  };

  Mouse _mice[MAX_MICE] = {};
  size_t _mouseCount = 0;
  /** Movement since the last button change, with the current buttons. */
  Segment _open = {};
  MouseReport _queue[QUEUE_SIZE] = {};
  size_t _queueHead = 0;
  size_t _queueCount = 0;
  uint8_t _lastSent = 0;

  uint8_t mergedButtons() const;
  void setButtons(uint8_t buttons);
  void push(const MouseReport &report);
  static MouseReport takeFrom(Segment &segment);
};
