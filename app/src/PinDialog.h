#pragma once

#include "ctrleda/core/Board.h"

class QWidget;

// The pins of the microcontroller as a header for its firmware (board.h): chosen, seen, copied or saved.
void showPinHeader(QWidget* parent, const ctrleda::core::Board& board);
