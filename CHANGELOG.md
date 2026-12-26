# Changes by version

Versions are numbered MAJOR.MINOR.PATCH. Before version 1.0, MINOR means new features and PATCH fixes; the file format may change between MINOR versions. Up to 0.8.0 the program was called ctrlBOARD. The entries of the older versions are shortened; the full original texts are in the history of this file.

## Unreleased

### A new name: ctrlEDA
- **The program was called ctrlBOARD, now it is ctrlEDA.** The repositories are in the organization [ctrlEDA](https://github.com/ctrlEDA): the program in `ctrlEDA`, libraries in `ctrlEDA_library`, enclosures in `ctrlEDA_enclosure`, examples in `ctrlEDA_example`.
- **Files stay as they are:** boards keep the extension `.ctrlboard` and libraries `.ctrllib`; they open without conversion.
- **At the first start** the program takes over the settings, your own parts, library packs, plugins and copies for recovery. Projects in `Documents/ctrlBOARD` stay where they are.
- **The Windows installer** replaces the old program and its shortcuts.
- Environment variables begin with `CTRLEDA_` instead of `CTRLBOARD_`, the command line tool is `ctrleda-cli`. In an MCP agent the server is to be added under its new name; the address and the key stay.
- **The window for AI agents** gives the finished settings for any MCP client.
- The documentation is in English.

### Libraries named by kind, as in KiCad
- **The `fab_` libraries are gone.** Their parts are divided by kind and named as in KiCad: `STM32_MCU_F4`, `NXP_MCU_MCX_N`, `TI_MCU`, `Regulator_Linear`, `Interface_CAN`, `Driver_Motor`, `Diode_TVS`, `Connector_USB`, `Package_SO`… A part that was in two libraries is there once.
- **They are packs** in the repository `ctrlEDA_library`: Common, STM32, NXP MCX, power modules, GaN, open hardware, a selection of Würth Elektronik. File → Library Packs… offers them and the enclosures of `ctrlEDA_enclosure` in one list.
- Boards are not touched: a part on a board carries its footprint and model.

### Board outline as in KiCad
- **What is drawn on Edge.Cuts is the board.** The layer chosen in the Layers panel is used for drawing too; before, drawings went to F.SilkS regardless. As soon as the lines close, they are an outline with dimensions, and shapes inside are cut-outs. The same holds for drawings moved or pasted to Edge.Cuts or drawn there by an agent.
- **The first shape drawn replaces the default outline of 100 x 80 mm** of a new board. A smaller shape inside used to become a cut-out. A shape around parts and tracks is always the outline.
- **Open ends** have a red circle, and the rule check says where the gap is and how large. Ends within 0.01 mm join by themselves.
- **A slanted line** can be drawn to the end of another line even when that end is on the grid; the 45° angle used to pull it away.
- **Make the outline from a cut-out:** in the right-click menu of a cut-out.
- **New board** opens the board at once instead of staying on the start page.

### Board shape from DXF and DWG
- **DWG** from AutoCAD R13 to the newest versions is read directly, without another program. Older ones must be saved as DXF.
- **An import window** with a preview: layers of the drawing, unit, position, joining of gaps, and the resulting size with the number of cut-outs. It is in the menu of the board outline, in File → Import, and a file can be dropped into the window.
- **Read as well:** ellipses, splines, blocks including repeated and mirrored ones, and lines drawn twice.
- **Lines to a layer:** a drawing can be inserted as graphics, for example on Dwgs.User or the silkscreen.

### Enclosures
- **Enclosures have their own library** `Enclosures` and their own window (3D > Insert Enclosure): search, a 3D preview, choice of the place for the board. The second tab still makes an enclosure to measure.
- **One enclosure for several boards** (3D > Boards in the Enclosure): an enclosure can have several places, lying and standing. The board can move to another place; for a further place a new board of the right shape is made or a finished file chosen. The other boards are seen in 3D with their parts, and the collision check counts with them. When they change, they are read again.
- **Connectors and pads prepared:** a place in an enclosure can have connectors, contacts and other parts of its own. They come to the board with the enclosure, locked at their places, and to the schematic, ready to be wired. When the board moves to another place they change with it; what is wired already stays. 3D → Save the Enclosure with Its Connectors… makes such an enclosure from the open board.
- **More Enclosures…** in the window for inserting one fetches further ones from the net.
- **apra Rail DB** (`apra_Rail_DB`): 56 DIN-rail enclosures of 1 to 12 modules, each with 10 places for the boards PCB1 to PCB6, and 14 front panels for the BOM. The dimensions are from the catalogue, the 3D models are the originals of apra-norm, and the places of the boards and screw holes are read from them. Types whose original is missing have a simplified model; their fields say so.
- **Hammond 1551V** (`Hammond_1551V`): all 21 vented enclosures, 7 sizes (40 x 40 to 80 x 80 mm, round 45, 60 and 80 mm) in black, grey and white. Each has the shape of the largest board with openings for the snaps, four screw holes and the original Hammond 3D model.
- **Euroclamp CEM** (`Euroclamp_CEM`): 12 DIN-rail housings 17.5, 22.5 and 35.8 mm wide with upright and lying boards, their terminals and headers prepared in their places.
- **Italtronic Cbox** (`Italtronic_Cbox`): three enclosures for wall boxes, 25 mm high (12.0000006, 12.0000011, 12.0100006), with 8, 10 and 18 poles of terminals prepared.
- **Italtronic iTouch** (`Italtronic_iTouch`): 48 enclosures for a 4.3 inch display, STD shape and iShape, H10 to H25, with a rear box for wall boxes 503 or D60, for the wall or for the hand. Each has places for up to four boards.
- **Collisions by shape:** the check compares the shapes of the 3D models and no longer the boxes around them, so a terminal in the opening of a housing is not reported. An enclosure can ask for its thickness of the board.

### 3D and windows
- **3D turns all the way round:** no stop when looking from above or below. Pan and zoom work from the side too. Dragging an enclosure turns the view and no longer moves it. A View bar in the corner (from a corner, top, bottom, front, back, left, right), the same in the 3D menu.
- **Section in 3D:** a plane across X, Y or Z cuts the board and the enclosure, with a slider or a number in mm. Cut walls are solid, the board shows its laminate and plated holes. One button takes the other side away.
- **Transparency in 3D** for the enclosure, the parts and the board apart. Tracks and pads stay visible on a transparent board.
- **A tab can be torn off with the mouse** and dropped on another monitor, where it opens in its own window: board, schematic, library and open files. Schematic, Board, 3D and Library can be pulled out of the project tree in the same way. Closing the window puts it back.
- `render_3d` (MCP): section (`section_axis`, `section_at`, `section_flip`), transparency and a view from any side.
- Fixed: the previous picture of the board shone through transparent bodies in 3D.

### ZX Spectrum examples
- **The original Sinclair Issue Two board of 1982**: parts in their original places, silkscreen and 3D. Without tracks and schematic, which the source does not have either.
- **Sizif-512**: a modern clone with a real Z80 for the original 48K case, schematic and board.

### Import from KiCad
- **Severities and exclusions of the check** come from the project: what the author marked as checked or as a warning is the same here.
- **Several 3D models of one footprint**, such as a chip in a socket; only the first used to be taken.
- **Models renamed in KiCad 10** (Male/Pins, Female/Socket, Kathode/Cathode) are found for older projects too.
- **Shapes drawn on copper and mask at once** (gold contacts) are no longer lost, and are bare in 3D.
- **Areas on the layers User.1 and further** come as an outline; filled, they covered the board.
- **A text with a value inside** ("3x${VALUE}") is written out whole on the board, with the other fields of a part too.

### Check, 3D and packs
- **A track that ends in the pour** of its own net is no longer reported as ending in nothing.
- **Distance from holes without copper** has the tolerance of KiCad (0.005 mm).
- **Filled silkscreen shapes** (logos, lettering) are filled in 3D; they used to have only an outline.
- **Converting a large library with 3D models** keeps one model in memory instead of all: the Würth inductors need 0.5 GB instead of over 5 GB.

## 0.8.0 – 2026-12-25

- **Serious bugs fixed:** editing a schematic could disconnect a net, and moving could join two nets.
- **Schematic:** turn and resize sheet boxes, line widths, colours and styles (also from KiCad, Altium and EasyEDA), notes on several lines, pictures, one level up, a richer right-click menu.
- **Library editor:** tools beside the drawing, selecting several things, unsaved changes are not lost.
- **Drawing on the board:** a drawing bar, board outline and cut-outs, dimensions, a window for the size and shape of the board.
- **Screw holes and edge connectors:** ISO 273 holes with washers, PCI Express x1 to x16, connectors of your own, a part to the board edge.
- **Currents and temperature:** voltage drop, current density and board temperature as a coloured map on the board, with findings.
- **Logo from a picture** on the silkscreen, mask or copper; **pins for firmware** as `board.h`.
- **Import from EasyEDA** Standard and Pro with all sheets, parts, nets, pours and rules.
- **Keys of KiCad** by default, with the original ones kept as a preset.
- **Dense boards:** a track goes as far towards the mouse as it can, better track widths, teardrops from KiCad.
- **Speed:** first view of a large board with teardrops 31 s → 2 s; pours on all cores; the rule check two to three times faster.
- Panel, BOM with prices, assembly variants, printing and PDF; `ctrlEDA --pdf file.pdf project`.

## 0.7.0 – 2026-12-23

- **Manual routing as in KiCad:** two segments to the cursor in 45° steps, posture by the mouse, alignment with pads, a clearance frame; a track that would break a rule is red and is not placed.
- **Several tracks at once**, also from several rows of pads (BGA), length tuning at the end, freehand routing.
- **Round length tuning:** meanders from true arcs for single tracks, pairs and bundles.
- **Fast zooming and panning** of board and schematic: only what is in the window is drawn, on all cores; a frame of a large board 240 ms → 30 ms.
- **Update from the schematic (F8)** keeps tracks, vias and pours; renamed and renumbered parts are recognized.
- **After two outside audits:** an AI agent needs a key, fixes in Gerber, autorouter, MCP, import and 3D models, damaged files no longer end the program.
- Files of the project tree open with one click; 3D models are found in the whole downloaded project.

## 0.6.0 – 2026-12-22

- **Start page, projects and files in tabs:** a downloaded KiCad, EAGLE or Altium project is converted by itself; PDF, pictures, tables, documents, texts, 3D models and Gerber files open in tabs.
- **Automatic placement** moves, turns and swaps parts to shorten connections; ten times faster on a large board.
- Coplanar gap of differential pairs; a faster autorouter with rule areas.

## 0.5.0 – 2026-12-22

- **Board:** grid from the toolbar, alignment icons, progress of the autorouter, groups in groups, dimensions that hold tracks, vias and drawings, pours drawn with the mouse, rotated hatch.
- **Routing:** true arc tracks, length tuning with the mouse, neck-down at pads, an external router, vias to a chosen layer.
- **Rules and impedance:** coplanar waveguides, areas with their own track width and via, clearances between nets as text.
- **Schematic:** cross-probing of nets, a SPICE model library, several runs and Monte Carlo, probes by clicking, merged table cells.
- **Gerber viewer** opens ZIP files and reads block apertures, step and repeat and drill files of other programs; **panels** of boards of any shape.
- **Import:** rules, net classes and stack-ups from KiCad, Altium and EAGLE.
- Start page with projects and recent boards; windows open again where they were.

## 0.4.1 – 2026-12-20

- **A new look, Workshop**, for the window and the drawings, and four more presets of drawing colours.
- **Git:** clone, pull, push, branches and history in the program, the repository in the project tree.
- Example inoSWITCH and the library `fab_ETH_SW`; smooth panning; fixes of the macOS image.

## 0.4.0 – 2026-12-19

- **The Project panel** with sheets, board, 3D, library, variants and outputs.
- **A pass through fixes of KiCad:** cut, copy, paste and duplicate on the board, undo in the library editor, moving and turning blocks, selection by a frame and lasso, annotation options, grid origin, finding references.
- Parts of the basic library have a body, silkscreen and courtyard; warnings of the schematic check in the drawing.

## 0.3.0 – 2026-12-18

- **Autorouter with negotiated congestion**, true polygons of copper pours in the window, in 3D and in manufacturing files.
- **3D on the graphics card**, faster drawing of the board, plugins.
- NXP MCX library from the datasheets; search for tracks by width.

## 0.2.0 – 2026-12-17

- **Blind, buried and micro vias** and fan-out in the autorouter; push and shove; rounded track corners; differential pairs with length tuning.
- **Outputs:** ODB++, IPC-2581, panels with tabs, templates for JLCPCB and PCBWay, part prices with price breaks.
- **Import:** 3D models from KiCad, dimensions, fills and parameters from Altium, keepouts from EAGLE.
- IPC-7351B footprint wizard, outline fonts, dimensions to pads, collisions by the shape of 3D models, round openings in enclosures.
- Automatic saving and recovery after a crash; board drawing 30 times faster; ngspice in the installers.

## 0.1.0 – 2026-12-13

- The first version: schematic with hierarchical sheets, board, autorouter, copper pours, rule check, 3D view with STEP models, library editor, MCP server, SPICE simulation.
- Import from KiCad (from version 4), Altium Designer and EAGLE; Gerber, drilling, BOM, placement files and STEP.
- Libraries: ctrlLIBRARY, Espressif, STM32, IPM power modules, EPC eGaN; the Würth Elektronik pack. Examples STMBL and drones.
- Installers for Windows, Linux and macOS.
