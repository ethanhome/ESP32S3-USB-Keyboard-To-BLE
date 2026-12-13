#include "MouseMerger.h"

namespace {
int8_t clampToReport(int32_t value) {
  if (value > 127)
    return 127;
  if (value < -127)
    return -127;
  return static_cast<int8_t>(value);
}
} // namespace

void MouseMerger::onReport(uint16_t mouse, uint8_t buttons, int16_t x,
                           int16_t y, int16_t wheel) {
  size_t i = 0;
  while (i < _mouseCount && _mice[i].id != mouse)
    i++;
  if (i == _mouseCount && _mouseCount < MAX_MICE)
    _mice[_mouseCount++] = {mouse, 0};
  if (i < _mouseCount)
    _mice[i].buttons = buttons;

  setButtons(mergedButtons());
  _open.x += x;
  _open.y += y;
  _open.wheel += wheel;
}

void MouseMerger::onGone(uint16_t mouse) {
  for (size_t i = 0; i < _mouseCount; i++) {
    if (_mice[i].id != mouse)
      continue;
    _mice[i] = _mice[--_mouseCount];
    setButtons(mergedButtons());
    return;
  }
}

void MouseMerger::clear() { *this = MouseMerger(); }

bool MouseMerger::next(MouseReport &report) {
  if (_queueCount > 0) {
    report = _queue[_queueHead];
    _queueHead = (_queueHead + 1) % QUEUE_SIZE;
    _queueCount--;
    _lastSent = report.buttons;
    return true;
  }
  if (!_open.moving() && _open.buttons == _lastSent)
    return false;
  report = takeFrom(_open);
  _lastSent = report.buttons;
  return true;
}

uint8_t MouseMerger::mergedButtons() const {
  uint8_t buttons = 0;
  for (size_t i = 0; i < _mouseCount; i++)
    buttons |= _mice[i].buttons;
  return buttons;
}

void MouseMerger::setButtons(uint8_t buttons) {
  if (buttons == _open.buttons)
    return;
  // Seal what came before the change as its own report(s), unless it would
  // repeat the state the computer is already getting.
  const uint8_t before =
      _queueCount > 0
          ? _queue[(_queueHead + _queueCount - 1) % QUEUE_SIZE].buttons
          : _lastSent;
  if (_open.moving() || _open.buttons != before) {
    // The first report carries the button state; reports that only carry
    // leftover movement stop at MOVEMENT_SLOTS so clicks keep their room, and
    // movement beyond that is dropped.
    push(takeFrom(_open));
    while (_open.moving() && _queueCount < MOVEMENT_SLOTS)
      push(takeFrom(_open));
  }
  _open = {buttons, 0, 0, 0};
}

void MouseMerger::push(const MouseReport &report) {
  // Only reachable with more button changes between two takes than the queue
  // holds; the intermediate state is lost, the latest one still goes out.
  if (_queueCount == QUEUE_SIZE)
    return;
  _queue[(_queueHead + _queueCount) % QUEUE_SIZE] = report;
  _queueCount++;
}

MouseReport MouseMerger::takeFrom(Segment &segment) {
  const MouseReport report = {segment.buttons, clampToReport(segment.x),
                              clampToReport(segment.y),
                              clampToReport(segment.wheel)};
  segment.x -= report.x;
  segment.y -= report.y;
  segment.wheel -= report.wheel;
  return report;
}
