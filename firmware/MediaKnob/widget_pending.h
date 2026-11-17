#pragma once
#include <stdint.h>
#include <math.h>

// Command intent is separate from broker-confirmed state shown by the UI.
struct WidgetPendingTarget { double target; uint32_t at; bool active; };
static double widgetPendingBase(WidgetPendingTarget &pending, double confirmed, uint32_t now)
{
  if (pending.active && (uint32_t)(now - pending.at) >= 3000) pending.active = false;
  return pending.active ? pending.target : confirmed;
}
static void widgetPendingAccept(WidgetPendingTarget &pending, double target, uint32_t now)
{ pending.target = target; pending.at = now; pending.active = true; }
static void widgetPendingConfirm(WidgetPendingTarget &pending, double value, double step)
{
  // Earlier echoes in a rapid sequence must not discard its latest intent.
  double tolerance = fmax(1e-9, fabs(step) * 1e-6);
  if (pending.active && fabs(pending.target - value) <= tolerance) pending.active = false;
}
