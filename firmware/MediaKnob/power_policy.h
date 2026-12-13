#pragma once
#include <stdint.h>
struct PowerInputPolicy {
  uint32_t lastInput, lastKnob;
  uint16_t sleepSeconds;
  bool sleeping, touchActive, swallowTouch, swallowKnob;
};
static bool powerTimeoutAllowed(int seconds)
{ return seconds == 0 || seconds == 15 || seconds == 30 || seconds == 60 || seconds == 120 || seconds == 300; }
static bool powerIdleDue(const PowerInputPolicy &p, uint32_t now, bool inhibited, bool externalPower)
{
  const unsigned seconds = externalPower ? 30 : p.sleepSeconds;
  return !p.sleeping && seconds && !inhibited && !p.touchActive && (uint32_t)(now - p.lastInput) >= seconds * 1000;
}
static bool powerPolicyTouch(PowerInputPolicy &p, bool pressed, uint32_t now)
{
  p.touchActive = pressed;
  if (pressed) p.lastInput = now;
  if (pressed && p.sleeping) { p.sleeping = false; p.swallowTouch = true; }
  if (pressed && p.swallowKnob && (uint32_t)(now - p.lastKnob) < 180) p.swallowTouch = true;
  if (p.swallowTouch) { if (!pressed) p.swallowTouch = false; return false; }
  return pressed;
}
static bool powerPolicyKnob(PowerInputPolicy &p, uint32_t now)
{
  p.lastInput = now;
  if (p.sleeping) { p.sleeping = false; p.swallowKnob = true; }
  else if (p.swallowKnob && (uint32_t)(now - p.lastKnob) >= 180) p.swallowKnob = false;
  if (p.swallowTouch) p.swallowKnob = true;
  p.lastKnob = now;
  return !p.swallowKnob && !p.swallowTouch;
}
