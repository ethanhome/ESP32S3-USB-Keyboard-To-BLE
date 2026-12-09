#include "SerialInject.h"

void SerialInject::turnOn(uint32_t now) {
  _on = true;
  _lastUse = now;
}

void SerialInject::turnOff() { _on = false; }

bool SerialInject::accept(uint32_t now) {
  expire(now);
  if (!_on)
    return false;
  _lastUse = now;
  return true;
}

bool SerialInject::expire(uint32_t now) {
  if (!_on || now - _lastUse < IDLE_TIMEOUT_MS)
    return false;
  _on = false;
  return true;
}
