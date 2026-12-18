#pragma once

#include <QFont>
#include <QSize>
#include <QString>

#include "monitor_properties.h"

// Returns a font compatible with MEDM sizing rules for Text Entry widgets.
// Uses the (0.90 * height) - 4 constraint formula from medmTextEntry.c.
// The function chooses from the legacy MEDM font aliases used by QtEDM.
QFont medmCompatibleTextFont(const QString &text, const QSize &availableSize);

// Returns a font compatible with MEDM sizing rules for Text Monitor widgets.
// Uses full height with no constraint (matches executeMonitors.c behavior).
// The function chooses from the legacy MEDM font aliases used by QtEDM.
QFont medmTextMonitorFont(const QString &text, const QSize &availableSize);

// Returns a font compatible with MEDM sizing rules for Message Button / Shell Command / Related Display.
// Searches from largest to smallest font, returns first that fits within heightConstraint.
// This matches medmMessageButton.c's messageButtonFontListIndex() algorithm.
QFont medmMessageButtonFont(int heightConstraint);

// Shrinks a font to fit text within width constraint, starting from a base font.
// Matches MEDM's medmTextUpdate.c behavior (line 396-404) where font is reduced
// if text is too wide. Returns the original font if text fits, or a smaller font
// whose text is narrower than maxWidth.
QFont medmTextMonitorFontWithWidthCheck(const QFont &baseFont, const QString &text,
    int maxWidth);

// Like medmTextMonitorFontWithWidthCheck, but also takes a smaller font whose
// text exactly fills maxWidth.
QFont fitTextFontToWidth(const QFont &baseFont, const QString &text,
    int maxWidth);

// Returns a font compatible with MEDM sizing rules for Slider widgets.
// Mirrors valuatorFontListIndex() logic from medmValuator.c by searching the
// legacy MEDM font aliases from largest to smallest until the width/height
// constraint for the requested orientation and label style is met.
QFont medmSliderLabelFont(MeterLabel label, BarDirection direction,
    const QSize &widgetSize);

// Returns a font using MEDM's textFieldFontListIndex() logic.
// Applies the (0.90 * height) - 4 constraint formula, then searches from largest
// to smallest font that fits. This matches medmTextEntry.c's textFieldFontListIndex().
QFont medmTextFieldFont(int height);

// Returns the font MEDM gives a Bar: dmGetBestFontWithInfo() over the legacy
// MEDM font aliases for an eighth of the widget height (medmBar.c).
QFont medmIndicatorFont(int widgetHeight);

// Returns X's max_bounds.ascent for the font: the font ascent for a
// character-cell font, else the largest ascent of its Latin-1 glyphs.
// Motif's XmTextField places its baseline this far below the top of the
// text area, not the font's ascent. Cached per font.
int medmFontMaxAscent(const QFont &font);
