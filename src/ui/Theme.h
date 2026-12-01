#pragma once
#include <QColor>

namespace studio { namespace Theme {
enum class Mode { System, Light, Dark };
enum class Accent { Green, Blue };

Mode mode();
Accent accentPreference();
void setMode(Mode mode);
void setAccent(Accent accent);
bool systemIsLight();
bool isLight();
bool isBlue();
void apply(bool light, Accent accent = Accent::Green);
QColor muted();
QColor accent();
}}
