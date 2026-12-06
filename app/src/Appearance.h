#pragma once

#include <QColor>
#include <QFont>
#include <QString>

#include "ctrlboard/io/Style.h"

// How the drawings look in the window: the colours and the font chosen in
// the settings. One for the whole program.
namespace Appearance {

// Loads the fonts that come with the program (resources and the "fonts"
// folder beside it). Call once after the application object exists.
void loadFonts();

// Sets the style from the settings and remembers it.
void apply(const QString& coloursId, const QString& fontFamily);

const ctrlboard::io::DrawingStyle& style();
QColor colour(const std::string& hex);
// The drawing font in a size given in pixels.
QFont font(int pixelSize);
// True when the chosen font is there; otherwise a stand-in is used.
bool fontAvailable();

}  // namespace Appearance
