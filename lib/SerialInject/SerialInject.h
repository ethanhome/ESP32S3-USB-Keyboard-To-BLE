#pragma once
#include <stdint.h>

/**
 * @brief Serial Inject switch: whether "key" and "mouse" commands from the
 * serial port may reach the keyboard and mouse paths. Off at power-on and
 * after every restart, since the state lives in RAM only, and off again after
 * IDLE_TIMEOUT_MS without an injection command. Callers pass the current
 * time in milliseconds (millis(); wraparound is handled).
 */
class SerialInject {
public:
  static constexpr uint32_t IDLE_TIMEOUT_MS = 30UL * 60UL * 1000UL;

  /** @brief Turns injection on; also restarts the idle timeout. */
  void turnOn(uint32_t now);
  void turnOff();
  bool isOn() const { return _on; }

  /**
   * @brief Asks to inject one report now. An accepted report restarts the
   * idle timeout.
   * @return true if injection is on; the report may then be fed in.
   */
  bool accept(uint32_t now);

  /**
   * @brief Turns injection off once the idle timeout has passed.
   * @return true only on the call that turned it off, so the caller can say so.
   */
  bool expire(uint32_t now);

private:
  bool _on = false;
  uint32_t _lastUse = 0;
};
