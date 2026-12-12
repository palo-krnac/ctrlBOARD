#pragma once

#include <QColor>
#include <QFont>
#include <QPointF>
#include <QRect>
#include <QString>

#include "ctrlboard/io/Style.h"

// How the drawings look in the window: the colours and the font chosen in
// the settings. One for the whole program.
class QPainter;

namespace Appearance {

// Loads the fonts that come with the program (resources and the "fonts"
// folder beside it). Call once after the application object exists.
void loadFonts();

// Sets the style from the settings and remembers it.
void apply(const QString& coloursId, const QString& fontFamily, const QString& changes = QString());
// The style the colours and the changes to them make, without applying it.
ctrlboard::io::DrawingStyle styleOf(const QString& coloursId, const QString& changes);

const ctrlboard::io::DrawingStyle& style();
QColor colour(const std::string& hex);
// The drawing font in a size given in pixels.
QFont font(int pixelSize);
// True when the chosen font is there; otherwise a stand-in is used.
bool fontAvailable();

// The cursor of the board and of the schematic: the pointer of the system alone, or with a cross
// drawn where the next click lands on the grid - a small one, or lines over the whole window.
enum class Cursor { Pointer, SmallCross, FullCross };
Cursor cursor();
// Sets it and remembers it in the settings.
void setCursor(Cursor cursor);
// Draws the cross at a place of a view, in the pixels of the view. Nothing for Cursor::Pointer.
// `background` is what the view is filled with: the cross is light on a dark one and dark on a light one.
void paintCursor(QPainter& painter, QPointF at, const QRect& view, const QColor& background);

}  // namespace Appearance
