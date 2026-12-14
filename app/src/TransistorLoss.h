#pragma once

// The page of the calculators for the losses of a transistor in a half bridge: a part of the schematic
// with its datasheet values (or values typed in), the work it does, and what it loses and how warm it gets.

#include <QWidget>

#include "ctrlboard/core/Schematic.h"

QWidget* transistorLossPage(const ctrlboard::core::Schematic& schematic, QWidget* parent);

// The page for the losses of the IGBTs and diodes of a three-phase inverter (an IPM, a six-pack, discrete
// IGBTs) with sine modulation, and the temperatures of the case and the junctions.
QWidget* inverterLossPage(const ctrlboard::core::Schematic& schematic, QWidget* parent);
