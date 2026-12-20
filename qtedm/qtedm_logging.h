#pragma once

#include <QLoggingCategory>

/* The logging category for problems an operator has to see: a write that
 * was not made, a command that was not run, a channel that cannot be shown.
 *
 * A warning in this category goes to stderr like any other and is also an
 * important message for the Message Window, which brings the window
 * forward as MEDM's medmPostMsg(1, ...) does. A plain qWarning() is listed
 * in the window without raising it. */
inline const QLoggingCategory &qtedmOperatorLog()
{
  static const QLoggingCategory category("QtEDM");
  return category;
}
