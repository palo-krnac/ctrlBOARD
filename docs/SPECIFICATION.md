# ctrlEDA: specification

Document version 0.11 (December 2026). It changes with the program. What is still missing is in [OPEN.md](OPEN.md), what was done in
[CHANGELOG.md](../CHANGELOG.md).

## 1. Goal

ctrlEDA is free, open-source software for designing printed circuit boards on Windows, Linux and macOS. Two things in its core set it
apart from similar programs:

1. An **autorouter** that connects everything that can be connected with the given layers and rules, and whose result always passes
   the rule check.
2. An **MCP server** through which an AI agent controls the whole program: what can be done with the mouse can be done with an MCP
   tool.

The program is a sibling of ctrl3D (mechanical CAD) and shares its technology, look and controls.

### What a "hundred percent" autorouter means

No router can connect a board that physically cannot be connected with its layers, placement and rules. The promise of ctrlEDA is
therefore:

- it makes every connection for which a way exists, even at the price of ripping up and routing others again;
- it never makes a DRC error;
- for every connection left over it says which pin could not be reached and why, so an agent or a person knows what to change (move a
  part, add a layer, narrow a track) before running it again.

## 2. Principles

- **Open source, free.** GPL-3.0.
- **C++20, Qt 6, CMake.** The core (model, router, DRC, MCP) does not use Qt, so it runs without a window and is tested apart.
- **Layers.** A higher layer calls only those below: `core` → `io`, `drc`, `route` → `mcp` → `cli`, `app`.
- **Precision.** All lengths are whole nanometres. MCP and the window use millimetres.
- **Coordinates.** X right, Y up, angles counter-clockwise, as in the manufacturing files.
- **One truth about copper.** DRC, connectivity and the router work with the same list of exact copper outlines (`core/Copper.h`), so
  they cannot disagree about where copper is.
- **Readable files.** Boards and libraries are JSON text: they can be compared in Git and read by other programs.
- **Language.** Source code and window texts are in English; other European languages are translations.
- **Icons.** Tabler, black and white.
- **Look of drawings.** A palette of its own and the technical font osifont (ISO 3098); colours and font can be changed.

## 3. The board

| Object | Properties |
| --- | --- |
| Board | name, 1 to 32 copper layers and their stack-up, outline with cut-outs (lines and arcs), rules |
| Net | name, optional track width, net class |
| Footprint (part) | reference, value, library name, place, rotation, side, "do not place", BOM fields, pads, drawings on all layers, 3D models |
| Pad | name, kind (SMD, through hole, mounting hole), shape (circle, rectangle, rounded rectangle, oval, polygon), place, size, rotation, drill or slot, net |
| Track | net, layer, start, end, width; an arc is one item |
| Via | net, place, diameter, drill, layers it joins (through, blind, buried, micro) |
| Copper pour | net, layer, outline (empty = whole board), clearance, thermal reliefs, hatch, priority; the fill is computed |
| Areas | keepouts for copper, tracks, vias, pours or parts; areas with rules of their own |
| Rules | clearances, widths, vias, distance from the edge, limits of the manufacturer, net classes, impedance, length groups |

The schematic is part of the board file, so one file holds the whole design and one history of steps serves both.

## 4. Libraries

- ctrlEDA has its **own library format** (`.ctrllib`): footprints and symbols in one file, one part per line.
- **Fields of a part** are free pairs of name and content: manufacturer, order number (mpn), supplier, datasheet, description,
  parameters, licence, source. A new part in the schematic takes the fields of its symbol and carries them into the BOM.
- **The basic library** is computed in the program and always there. Its pad sizes are typical; verify them against the datasheet.
- **Libraries of manufacturers** are converted from their KiCad libraries with `convert-kicad`, with origin, change and licence in the
  fields of every part. Only a few come with the program; large ones are **library packs** from
  [ctrlEDA_library](https://github.com/ctrlEDA/ctrlEDA_library), downloaded in the program.
- **3D models** are in the file `.ctrlmodels` beside the library: shared vertices, 16-bit coordinates, colours by runs. A model is read
  when the part is placed.

## 5. Autorouter

- A grid (0.1 mm by default), eight directions, all copper layers, through, blind, buried and micro vias.
- For every net the obstacles are written into the grid, enlarged by the clearance and half of the track width. The enlargement counts
  with a track between two grid points coming a little closer than in the points themselves, so the result keeps the rule exactly.
- A* search from the whole connected tree of a net to the nearest island; the cost counts length, turns and vias.
- **Negotiated congestion** (PathFinder): signal nets are first routed so that they may lie over others at a small cost; nets that
  overlap are routed again while the cost of overlapping grows, and cells that were fought over stay dearer. Ripping up and routing
  again finishes the rest.
- **Pours:** before the signals every pin of a net with a pour gets a short track and a via into the copper. Then the copper is poured
  around the tracks and its pieces and the remaining pins are joined.
- Differential pairs are routed as pairs, BGA packages are fanned out first, net classes, impedance and areas with rules are kept.
- After routing, every connection is pulled once more with the others in place; the new way is kept if it is shorter or has fewer
  vias.
- Tracks drawn by hand stay and are continued. A connection that could not be made comes back with the reason.

## 6. Schematic

- A part carries its own copy of the symbol: the schematic does not change when the library does.
- Pins are on a 2.54 mm grid; positions snap to 1.27 mm, so pins, wires and labels meet exactly.
- Nets: pins, wire ends and labels join where they touch. A wire end on another wire is a junction, a mere crossing is not. Equal
  labels and power symbols of equal value are one net. A net is named after its label or power symbol, otherwise after a pin
  ("Net-(R1-2)").
- Hierarchical sheets, buses with ranges and groups, parts with several units, electrical pin types with their check, annotation,
  title blocks and a frame editor, pictures, tables, simulation with ngspice.
- The transfer to the board puts new parts below it, leaves those already there in place and deletes nothing from the board. Changes
  go back from the board to the schematic too.
- An agent does not have to draw wires: `sch_connect` joins pins by the name of a net.

## 7. Design rule check

Findings with a severity: clearance, short, distance from the edge and from holes without copper, copper outside the board, track
width, via drill, diameter and ring, hole sizes and hole to hole, courtyards, silkscreen, solder mask and paste, dead ends, keepouts,
differential pairs, lengths, impedance, missing connections. Rules can differ by net class, pair of nets and area; findings can be
excluded with a note. Profiles of several manufacturers fill in their limits.

## 8. MCP

- The server runs in `ctrleda-cli mcp` (stdio, JSON-RPC 2.0) and in the open application (HTTP on 127.0.0.1, transport "streamable
  HTTP"), so an agent and a person work on the same board with a common history. The application asks for a key and refuses requests
  from web pages.
- Every change goes through the same undoable commands as in the window. A change that fails changes nothing.
- Errors are written for an agent: what is wrong and what to do instead.
- An agent can see the board: `render_svg` and `render_3d` return a picture, `drc_check` and `airwires` a structured state.

## 9. Outputs

- **BOM:** CSV and XLSX with equal parts grouped, assembly variants, prices from suppliers with price breaks, templates for JLCPCB
  and PCBWay.
- **Placement:** CSV and `.pos` for OpenPnP, top and bottom apart, corrections of rotation by package, fiducials.
- **Board:** Gerber X2, Excellon, the netlist IPC-D-356, a ZIP for the manufacturer, ODB++, IPC-2581, panels with V-cuts or
  tabs.
- **Others:** STEP, DXF, Specctra DSN, PDF, SVG, pictures, SPICE netlists, pins for firmware.

## 10. 3D

The board in 3D is the board of 2D, not a separate viewer. A part is its 3D model from a STEP file; **a part without a model is not
drawn** and does not enter the collision check: nothing is made up. Open CASCADE reads STEP; the model becomes triangles and is stored in
the library and in the board, so a board opens where the STEP file is not. Enclosures come from the library, also with several boards in
one and with their connectors, or are made to measure. Dimensions between the board, parts and mechanical parts can move things. The view turns freely, can be
cut by a plane and made transparent. MCP and tests get the same picture on every computer, because the program can draw it without a
graphics card.

## 11. Application

One window with a canvas and dockable panels; every page can be torn off to a window of its own on another monitor. Properties change in
the panel without dialogs. Default keys are those of KiCad, with presets for Altium and EAGLE. Installers for Windows, Linux and macOS.
Projects can be cloned from Git and used with pull, push, branches and history.
