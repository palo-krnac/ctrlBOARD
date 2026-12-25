#include "Findings.h"

#include <QCoreApplication>
#include <QStringList>
#include <vector>

namespace {

// Tried in this order: of two that would both fit, the one that says more stands first.
const char* const kSentences[] = {
    QT_TRANSLATE_NOOP("Findings", "Checks that the KiCad project ignores are ignored here too: %1."),
    QT_TRANSLATE_NOOP("Findings", "Findings the KiCad project lists as in order that are reported again here: %1."),
    QT_TRANSLATE_NOOP("Findings", "%1 (%2) and %3 (%4) are touching, rule is %5"),
    QT_TRANSLATE_NOOP("Findings", "%1 (%2) and %3 (%4) are %5 apart, rule is %6"),
    QT_TRANSLATE_NOOP("Findings", "%1 is outside the board outline"),
    QT_TRANSLATE_NOOP("Findings", "not a DWG drawing"),
    QT_TRANSLATE_NOOP("Findings", "the drawing has too many lines"),
    QT_TRANSLATE_NOOP("Findings", "this is a binary DXF: save the drawing as an ASCII DXF or as DWG"),
    QT_TRANSLATE_NOOP("Findings", "the DWG file is protected by a password"),
    QT_TRANSLATE_NOOP("Findings", "the DWG file is of a version that is not known; save it from the CAD program as DWG 2018 or as DXF"),
    QT_TRANSLATE_NOOP("Findings", "the DWG file is older than AutoCAD R13; save it from the CAD program as DXF"),
    QT_TRANSLATE_NOOP("Findings", "the DWG file is damaged or of a kind that is not known; save it from the CAD program as DXF"),
    QT_TRANSLATE_NOOP("Findings", "a line on Edge.Cuts ends without meeting another, the nearest open end is %1 away"),
    QT_TRANSLATE_NOOP("Findings", "%1 is where the board is cut out"),
    QT_TRANSLATE_NOOP("Findings", "%1 is %2 from the board edge, rule is %3"),
    QT_TRANSLATE_NOOP("Findings", "%1 is %2 from a hole without copper, rule is %3"),
    QT_TRANSLATE_NOOP("Findings", "track %1 is %2 wide, minimum is %3"),
    QT_TRANSLATE_NOOP("Findings", "via %1 has a %2 drill, minimum is %3"),
    QT_TRANSLATE_NOOP("Findings", "via %1 is %2 across, minimum is %3"),
    QT_TRANSLATE_NOOP("Findings", "via %1 joins copper layers %2 to %3, which the rules do not list as drilled"),
    QT_TRANSLATE_NOOP("Findings", "%1 has a ring of %2, minimum is %3"),
    QT_TRANSLATE_NOOP("Findings", "the hole of %1 is %2, minimum is %3"),
    QT_TRANSLATE_NOOP("Findings", "%1 and %2 are drilled into each other, rule is %3"),
    QT_TRANSLATE_NOOP("Findings", "%1 and %2 are %3 apart, rule is %4"),
    QT_TRANSLATE_NOOP("Findings", "%1 and %2 stand in each other's room"),
    QT_TRANSLATE_NOOP("Findings", "the pair %1: %2 is %3, %4 is %5; they differ by %6, rule is %7"),
    QT_TRANSLATE_NOOP("Findings", "the pair %1 on %2: no gap gives tracks %3 wide the %4 its class asks for"),
    QT_TRANSLATE_NOOP("Findings", "the pair %1 on %2: along %3 of the %4 the two run side by side, the gap is not the %5 that gives %6; the furthest off is %7"),
    QT_TRANSLATE_NOOP("Findings", "the pair %1: along %2 of the %3 the two run side by side, the gap is not %4; the furthest off is %5"),
    QT_TRANSLATE_NOOP("Findings", "the pair %1: the tracks run apart for %2, rule is %3"),
    QT_TRANSLATE_NOOP("Findings", "%1 on %2: %3 of track %4 wide has %5, its class asks for %6; %7 would fit"),
    QT_TRANSLATE_NOOP("Findings", "%1 on %2: %3 of track %4 wide has %5, its class asks for %6; no width gives it on this layer"),
    QT_TRANSLATE_NOOP("Findings", "%1 on %2: along %3 of %4 no ground is poured on both sides at the coplanar gap of %5"),
    QT_TRANSLATE_NOOP("Findings", "the group %1: %2 is %3, the group asks for %4 (its longest net); it is %5 off, the group allows %6"),
    QT_TRANSLATE_NOOP("Findings", "the group %1: %2 is %3, the group asks for %4; it is %5 off, the group allows %6"),
    QT_TRANSLATE_NOOP("Findings", "%1 is over pad %2, rule is %3"),
    QT_TRANSLATE_NOOP("Findings", "%1 is %2 from pad %3, rule is %4"),
    QT_TRANSLATE_NOOP("Findings", "%1 is printed over %2"),
    QT_TRANSLATE_NOOP("Findings", "track %1 of %2 ends on nothing"),
    QT_TRANSLATE_NOOP("Findings", "%1 stands in an area where parts are not allowed"),
    QT_TRANSLATE_NOOP("Findings", "track %1 of %2 is in a keepout area"),
    QT_TRANSLATE_NOOP("Findings", "via %1 of %2 is in a keepout area"),
    QT_TRANSLATE_NOOP("Findings", "net %1: %2 is not connected to %3"),
    QT_TRANSLATE_NOOP("Findings", "the solder mask between %1 and %2 is %3 wide, the maker leaves %4 at least"),
    QT_TRANSLATE_NOOP("Findings", "%1 (%2) has no manufacturer part number"),
    QT_TRANSLATE_NOOP("Findings", "%1 (%2): no supplier offers %3 - check the part number"),
    QT_TRANSLATE_NOOP("Findings", "%1 (%2): no supplier has %3 in stock"),
    QT_TRANSLATE_NOOP("Findings", "%1 (%2, %3) has the part number %4 of %5 (%6, %7)"),
    QT_TRANSLATE_NOOP("Findings", "the paste opening of pad %1 has the area ratio %2 with a stencil %3 thick, %4 is the least"),
    QT_TRANSLATE_NOOP("Findings", "the paste opening of pad %1 is %2 wide, %3 times the stencil %4 thick, %5 is the least"),
    QT_TRANSLATE_NOOP("Findings", "the paste opening of pad %1 is %2 larger than the pad on each side"),
    QT_TRANSLATE_NOOP("Findings", "pad %1"),
    QT_TRANSLATE_NOOP("Findings", "track %1"),
    QT_TRANSLATE_NOOP("Findings", "via %1"),
    QT_TRANSLATE_NOOP("Findings", "zone %1"),
    QT_TRANSLATE_NOOP("Findings", "the text %1 of the board"),
    QT_TRANSLATE_NOOP("Findings", "the text %1 of %2"),
    QT_TRANSLATE_NOOP("Findings", "the silkscreen of %1"),
    QT_TRANSLATE_NOOP("Findings", "a drawing of the board"),
    QT_TRANSLATE_NOOP("Findings", "a text of the board on the silkscreen"),
    QT_TRANSLATE_NOOP("Findings", "a drawing of the board on the silkscreen"),
    QT_TRANSLATE_NOOP("Findings", "label %1 is not on a wire or a pin"),
    QT_TRANSLATE_NOOP("Findings", "pin %1 of the sheet %2 is not connected"),
    QT_TRANSLATE_NOOP("Findings", "pin %1 of %2 is off the 1.27 mm grid: a wire drawn to it stops beside it"),
    QT_TRANSLATE_NOOP("Findings", "pin %1 is not connected"),
    QT_TRANSLATE_NOOP("Findings", "one net has several names: %1; it is called %2"),
    QT_TRANSLATE_NOOP("Findings", "outputs drive one net: %1 on %2"),
    QT_TRANSLATE_NOOP("Findings", "nothing supplies %1: %2 need a supply output or a power symbol"),
    QT_TRANSLATE_NOOP("Findings", "nothing drives %1: only inputs %2"),
    QT_TRANSLATE_NOOP("Findings", "%1 must stay open but is wired to %2"),
    QT_TRANSLATE_NOOP("Findings", "the wire enters the bus %1 but its net name is not one of the bus"),
    QT_TRANSLATE_NOOP("Findings", "the wire enters the bus %1 without a net name"),
    QT_TRANSLATE_NOOP("Findings", "the net name %1 lies where wires cross"),
    QT_TRANSLATE_NOOP("Findings", "a wire ends on nothing"),
    QT_TRANSLATE_NOOP("Findings", "the reference %1 is used more than once"),
    QT_TRANSLATE_NOOP("Findings", "%1 has no footprint"),
    QT_TRANSLATE_NOOP("Findings", "the hierarchical net name %1 is on the top sheet, which has no box to lead to"),
    QT_TRANSLATE_NOOP("Findings", "the sheet %1 has no pin %2 for its hierarchical net name"),
    QT_TRANSLATE_NOOP("Findings", "the sheet %1 has no net name %2 for its pin"),
    QT_TRANSLATE_NOOP("Findings", "the global net name %1 is placed only once"),
    QT_TRANSLATE_NOOP("Findings", "the net name %1 is plain here but global elsewhere"),
    QT_TRANSLATE_NOOP("Findings", "%1: footprint (none) is not in the library"),
    QT_TRANSLATE_NOOP("Findings", "%1: footprint %2 is not in the library"),
    // Why a file could not be read or written, or a thing not be made.
    QT_TRANSLATE_NOOP("Findings", "The board file is damaged: %1"),
    QT_TRANSLATE_NOOP("Findings", "The library file is damaged: %1"),
    QT_TRANSLATE_NOOP("Findings", "The model file is damaged: %1"),
    QT_TRANSLATE_NOOP("Findings", "The file is damaged: %1"),
    QT_TRANSLATE_NOOP("Findings", "The EAGLE file is damaged: %1"),
    QT_TRANSLATE_NOOP("Findings", "The Altium file is damaged: %1"),
    QT_TRANSLATE_NOOP("Findings", "The KiCad %1 is damaged: its lists are nested too deep"),
    QT_TRANSLATE_NOOP("Findings", "The KiCad %1 ends too early"),
    QT_TRANSLATE_NOOP("Findings", "The file was made by a newer ctrlBOARD"),
    QT_TRANSLATE_NOOP("Findings", "This is not a ctrlBOARD board file"),
    QT_TRANSLATE_NOOP("Findings", "This is not a ctrlBOARD library file"),
    QT_TRANSLATE_NOOP("Findings", "This is not a KiCad %1"),
    QT_TRANSLATE_NOOP("Findings", "This is no EAGLE file (EAGLE 6 or later, XML)"),
    QT_TRANSLATE_NOOP("Findings", "This EAGLE file holds no schematic"),
    QT_TRANSLATE_NOOP("Findings", "This EAGLE file holds no board"),
    QT_TRANSLATE_NOOP("Findings", "No EAGLE schematic or board was found at %1"),
    QT_TRANSLATE_NOOP("Findings", "This is no Altium %1"),
    QT_TRANSLATE_NOOP("Findings", "Not an Altium project, schematic or board: %1"),
    QT_TRANSLATE_NOOP("Findings", "The Altium library holds no footprints or symbols that could be read"),
    QT_TRANSLATE_NOOP("Findings", "This is no file of EasyEDA: %1 cannot be read as JSON"),
    QT_TRANSLATE_NOOP("Findings", "This archive holds no project of EasyEDA"),
    QT_TRANSLATE_NOOP("Findings", "This file holds no project of EasyEDA Pro"),
    QT_TRANSLATE_NOOP("Findings", "This project of EasyEDA Pro holds neither a schematic nor a board"),
    QT_TRANSLATE_NOOP("Findings", "This JSON file holds no schematic and no board of EasyEDA"),
    QT_TRANSLATE_NOOP("Findings", "There is no %1 or %2 next to %3"),
    QT_TRANSLATE_NOOP("Findings", "The project names no schematic or board that could be read"),
    QT_TRANSLATE_NOOP("Findings", "This is no ZIP archive"),
    QT_TRANSLATE_NOOP("Findings", "This ZIP archive is cut short"),
    QT_TRANSLATE_NOOP("Findings", "The list of files of this ZIP archive is broken"),
    QT_TRANSLATE_NOOP("Findings", "The files of this ZIP archive are too large unpacked"),
    QT_TRANSLATE_NOOP("Findings", "Broken deflate stream (%1)"),
    QT_TRANSLATE_NOOP("Findings", "Cannot open %1"),
    QT_TRANSLATE_NOOP("Findings", "Cannot write the STEP file %1"),
    QT_TRANSLATE_NOOP("Findings", "Cannot write %1: the file is read-only"),
    QT_TRANSLATE_NOOP("Findings", "Cannot write %1"),
    QT_TRANSLATE_NOOP("Findings", "Cannot read the STEP file %1"),
    QT_TRANSLATE_NOOP("Findings", "The STEP file is damaged: %1"),
    QT_TRANSLATE_NOOP("Findings", "The STEP file has no solids: %1"),
    QT_TRANSLATE_NOOP("Findings", "This is not an STL file"),
    QT_TRANSLATE_NOOP("Findings", "The STL file has no triangles"),
    QT_TRANSLATE_NOOP("Findings", "The STL file ends in the middle of a triangle"),
    QT_TRANSLATE_NOOP("Findings", "The model has too many triangles"),
    QT_TRANSLATE_NOOP("Findings", "The file is not a VRML model"),
    QT_TRANSLATE_NOOP("Findings", "not a DXF drawing"),
    QT_TRANSLATE_NOOP("Findings", "not a DXF drawing: a group code is no number"),
    QT_TRANSLATE_NOOP("Findings", "the drawing has no closed shape to take as the outline of the board"),
    QT_TRANSLATE_NOOP("Findings", "The board has no outline yet"),
    QT_TRANSLATE_NOOP("Findings", "The board has no outline to write"),
    QT_TRANSLATE_NOOP("Findings", "The outline of the board does not make a face"),
    QT_TRANSLATE_NOOP("Findings", "The board could not be made into a solid: %1"),
    QT_TRANSLATE_NOOP("Findings", "This is not a frame file of ctrlBOARD."),
    QT_TRANSLATE_NOOP("Findings", "The frame file cannot be read: %1"),
    QT_TRANSLATE_NOOP("Findings", "This is no Specctra session with routed nets (network_out is missing)"),
    QT_TRANSLATE_NOOP("Findings", "the pitch is missing"),
    QT_TRANSLATE_NOOP("Findings", "the body size is missing"),
    QT_TRANSLATE_NOOP("Findings", "the body size along X is missing"),
    QT_TRANSLATE_NOOP("Findings", "the body size along Y is missing"),
    QT_TRANSLATE_NOOP("Findings", "the ball diameter is missing"),
    QT_TRANSLATE_NOOP("Findings", "the width of the heat tab is missing"),
    QT_TRANSLATE_NOOP("Findings", "the length of the heat tab on the pad is missing"),
    QT_TRANSLATE_NOOP("Findings", "the tolerances of the board and the placement must not be negative"),
    QT_TRANSLATE_NOOP("Findings", "the dimensions give no pad"),
    QT_TRANSLATE_NOOP("Findings", "the pads would be wider than the pitch"),
    QT_TRANSLATE_NOOP("Findings", "the lands would be wider than the pitch"),
    QT_TRANSLATE_NOOP("Findings", "the pads do not split evenly over the four sides"),
    QT_TRANSLATE_NOOP("Findings", "two rows need an even number of pads"),
    QT_TRANSLATE_NOOP("Findings", "the pad under the body is larger than the body"),
    QT_TRANSLATE_NOOP("Findings", "the pad under the body leaves no room for the other pads"),
    QT_TRANSLATE_NOOP("Findings", "the rows of pads run into each other at the corners"),
    QT_TRANSLATE_NOOP("Findings", "the leads are longer than half the span"),
    QT_TRANSLATE_NOOP("Findings", "the grid of balls does not fit on the body"),
    QT_TRANSLATE_NOOP("Findings", "the line turns back on itself"),
    QT_TRANSLATE_NOOP("Findings", "the line needs two different points at least"),
    QT_TRANSLATE_NOOP("Findings", "the step does not lead from start to stop"),
    QT_TRANSLATE_NOOP("Findings", "name the part to sweep"),
    QT_TRANSLATE_NOOP("Findings", "%1 cannot be reached: there is no room for a %2 track with the clearance rule"),
    QT_TRANSLATE_NOOP("Findings", "no free path to %1"),
    QT_TRANSLATE_NOOP("Findings", "no free path from %1 to the poured copper"),
    QT_TRANSLATE_NOOP("Findings", "no free path was found"),
    QT_TRANSLATE_NOOP("Findings", "routing was stopped"),
    QT_TRANSLATE_NOOP("Findings", "the poured copper"),
    QT_TRANSLATE_NOOP("Findings", "there is no such track"),
    QT_TRANSLATE_NOOP("Findings", "the track is an arc: pick a straight one"),
    QT_TRANSLATE_NOOP("Findings", "the net is as long as asked for already"),
    QT_TRANSLATE_NOOP("Findings", "the track is too short for the meander: it holds %1 bumps, which adds %2 mm at most; pick a longer track or a larger height"),
    QT_TRANSLATE_NOOP("Findings", "the stretch where the two run side by side is too short: it holds %1 bumps, which adds %2 mm at most; pick a longer stretch or a larger height"),
    QT_TRANSLATE_NOOP("Findings", "there is no room for the meander on this side of the track"),
    QT_TRANSLATE_NOOP("Findings", "there is no room for the meander on either side of the track"),
    QT_TRANSLATE_NOOP("Findings", "there is no room for the meander of the pair on this side"),
    QT_TRANSLATE_NOOP("Findings", "there is no room for the meander of the pair on either side"),
    QT_TRANSLATE_NOOP("Findings", "the track is not of a differential pair"),
    QT_TRANSLATE_NOOP("Findings", "the track has no length"),
    QT_TRANSLATE_NOOP("Findings", "no track of the other net of the pair runs beside it"),
    QT_TRANSLATE_NOOP("Findings", "the pair is as long as asked for already"),
    QT_TRANSLATE_NOOP("Findings", "the two tracks are not equally wide"),
    QT_TRANSLATE_NOOP("Findings", "the bumps must be as wide as both tracks with their gap and the clearance"),
    QT_TRANSLATE_NOOP("Findings", "the two tracks cannot turn so tightly: give the bumps more height or width"),
    QT_TRANSLATE_NOOP("Findings", "the net has no tracks"),
    QT_TRANSLATE_NOOP("Findings", "the net has no track that may be folded"),
    QT_TRANSLATE_NOOP("Findings", "a board of the panel would hang on nothing: no tab of it reaches the frame"),
    QT_TRANSLATE_NOOP("Findings", "columns and rows must be 1 at least, 400 boards at most, gap and rail not negative"),
    QT_TRANSLATE_NOOP("Findings", "the board has no outline"),
    QT_TRANSLATE_NOOP("Findings", "V-cuts run straight across the whole panel, so only a rectangular board can be parted so; put this one on tabs"),
    QT_TRANSLATE_NOOP("Findings", "with tabs the slot (gap) is 1 to 10 mm wide"),
    QT_TRANSLATE_NOOP("Findings", "with tabs the rails are a frame round the panel, 3 mm wide at least"),
    QT_TRANSLATE_NOOP("Findings", "tabs are 1 to 20 mm wide, at most 20 on an edge"),
    QT_TRANSLATE_NOOP("Findings", "mouse bites are holes of 0.2 to 1.5 mm, set farther apart than they are wide (at most 3 mm) and not wider than the tab"),
    QT_TRANSLATE_NOOP("Findings", "a tooling hole is 10 mm at most"),
    QT_TRANSLATE_NOOP("Findings", "marks for the cameras need rails of 3 mm at least"),
    QT_TRANSLATE_NOOP("Findings", "tooling holes need rails 2 mm wider than the hole"),
    QT_TRANSLATE_NOOP("Findings", "marks and tooling holes need a panel 30 mm wide at least"),
    QT_TRANSLATE_NOOP("Findings", "board %1 of the panel has no place for a tab: its edge is more than 5 mm in from the box round it everywhere, or the edges are too short"),
};

struct Sentence {
    const char* text;
    QStringList between;       // the words before, between and after the places
    std::vector<int> places;   // the number of each place in the order they stand in the English sentence
};

const std::vector<Sentence>& sentences() {
    static const std::vector<Sentence> all = [] {
        std::vector<Sentence> made;
        for (const char* text : kSentences) {
            Sentence sentence;
            sentence.text = text;
            const QString whole = QString::fromLatin1(text);
            QString words;
            for (qsizetype i = 0; i < whole.size(); ++i) {
                if (whole[i] == QLatin1Char('%') && i + 1 < whole.size() && whole[i + 1].isDigit()) {
                    sentence.between << words;
                    words.clear();
                    sentence.places.push_back(whole[++i].digitValue());
                } else {
                    words += whole[i];
                }
            }
            sentence.between << words;
            made.push_back(sentence);
        }
        return made;
    }();
    return all;
}

// What stands in the places of the sentence, when the message is that sentence. A board can have thousands of
// findings, so the words are looked for one after the other, with no search back.
bool fits(const Sentence& sentence, const QString& message, QStringList& captured) {
    captured.clear();
    if (sentence.places.empty()) return message == sentence.between[0];
    const QString& last = sentence.between.last();
    if (!message.startsWith(sentence.between[0]) || !message.endsWith(last)) return false;
    qsizetype from = sentence.between[0].size();
    const qsizetype end = message.size() - last.size();
    for (qsizetype i = 1; i + 1 < sentence.between.size(); ++i) {
        const qsizetype at = message.indexOf(sentence.between[i], from);
        if (at < 0 || at + sentence.between[i].size() > end) return false;
        captured << message.mid(from, at - from);
        from = at + sentence.between[i].size();
    }
    if (from > end) return false;
    captured << message.mid(from, end - from);
    return true;
}

QString told(const QString& message, bool* found, int depth = 0) {
    for (const Sentence& sentence : sentences()) {
        QStringList captured;
        if (!fits(sentence, message, captured)) continue;
        if (found) *found = true;
        // What stands in the places may be a thing of its own: "pad R1.2", "the silkscreen of U3".
        QStringList values(10);
        for (std::size_t p = 0; p < sentence.places.size(); ++p) {
            const QString value = captured[static_cast<qsizetype>(p)];
            values[sentence.places[p]] = depth == 0 && value.contains(QLatin1Char(' ')) ? told(value, nullptr, 1) : value;
        }
        const QString own = QCoreApplication::translate("Findings", sentence.text);
        QString result;
        for (qsizetype i = 0; i < own.size(); ++i) {
            if (own[i] == QLatin1Char('%') && i + 1 < own.size() && own[i + 1].isDigit()) result += values[own[++i].digitValue()];
            else result += own[i];
        }
        return result;
    }
    return message;
}

}  // namespace

namespace findings {

QString inLanguage(const std::string& message) { return told(QString::fromStdString(message), nullptr); }

bool known(const std::string& message) {
    bool found = false;
    told(QString::fromStdString(message), &found);
    return found;
}

}  // namespace findings
