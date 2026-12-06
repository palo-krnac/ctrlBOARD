#include "ctrlboard/core/Board.h"

#include <cmath>

namespace ctrlboard::core {

Board::Board() { nets.push_back({}); }

int Board::addNet(const std::string& netName) {
    const int existing = findNet(netName);
    if (existing >= 0) {
        return existing;
    }
    nets.push_back({netName, 0});
    return static_cast<int>(nets.size()) - 1;
}

int Board::findNet(const std::string& netName) const {
    for (std::size_t i = 1; i < nets.size(); ++i) {
        if (nets[i].name == netName) {
            return static_cast<int>(i);
        }
    }
    return -1;
}

int Board::findFootprint(const std::string& reference) const {
    for (std::size_t i = 0; i < footprints.size(); ++i) {
        if (footprints[i].reference == reference) {
            return static_cast<int>(i);
        }
    }
    return -1;
}

int Board::findPart(const std::string& partName) const {
    for (std::size_t i = 0; i < parts.size(); ++i) {
        if (parts[i].name == partName) {
            return static_cast<int>(i);
        }
    }
    return -1;
}

int Board::findDimension(const std::string& dimensionName) const {
    for (std::size_t i = 0; i < dimensions.size(); ++i) {
        if (dimensions[i].name == dimensionName) {
            return static_cast<int>(i);
        }
    }
    return -1;
}

Coord Board::trackWidthOf(int net) const {
    if (net > 0 && net < static_cast<int>(nets.size()) && nets[net].trackWidth > 0) {
        return nets[net].trackWidth;
    }
    return rules.trackWidth;
}

std::string Board::layerName(int layer) const {
    if (layer <= 0) {
        return "F.Cu";
    }
    if (layer >= copperLayers - 1) {
        return "B.Cu";
    }
    return "In" + std::to_string(layer) + ".Cu";
}

int Board::findLayer(const std::string& layerName_) const {
    for (int layer = 0; layer < copperLayers; ++layer) {
        if (layerName(layer) == layerName_) {
            return layer;
        }
    }
    return -1;
}

void Board::setRectangularOutline(Coord width, Coord height) {
    outline = {{0, 0}, {width, 0}, {width, height}, {0, height}};
}

Point padPosition(const Footprint& footprint, const Pad& pad) {
    // A footprint on the back is seen mirrored left to right.
    const double x = static_cast<double>(footprint.side == Side::Back ? -pad.offset.x : pad.offset.x);
    const double y = static_cast<double>(pad.offset.y);
    const double angle = footprint.rotation * 3.14159265358979323846 / 180.0;
    const double c = std::cos(angle);
    const double s = std::sin(angle);
    return {footprint.position.x + static_cast<Coord>(std::llround(x * c - y * s)),
            footprint.position.y + static_cast<Coord>(std::llround(x * s + y * c))};
}

double padRotation(const Footprint& footprint, const Pad& pad) {
    const double own = footprint.side == Side::Back ? -pad.rotation : pad.rotation;
    double angle = std::fmod(footprint.rotation + own, 360.0);
    if (angle < 0) {
        angle += 360.0;
    }
    return angle;
}

int padLayer(const Board& board, const Footprint& footprint, const Pad& pad) {
    if (pad.type != PadType::Smd) {
        return -1;
    }
    return footprint.side == Side::Front ? 0 : board.copperLayers - 1;
}

}  // namespace ctrlboard::core
