#pragma once

#include "ctrlboard/core/Board.h"

class QWidget;

// The pins of the microcontroller as a header for its firmware (board.h): chosen, seen, copied or saved.
void showPinHeader(QWidget* parent, const ctrlboard::core::Board& board);
