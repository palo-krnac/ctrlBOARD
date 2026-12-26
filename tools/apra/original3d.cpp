// The original 3D model of an apra Rail DB enclosure, turned and coloured for the library: see README.md.
//
//     original3d <original.stp> <output.step> <name> <width>
//
// apra-norm has the rail along Z, Y away from it, and another zero in every file. Here X is along the rail, Y across it
// and Z away from it, with zero in the middle of the base and at its back. Nothing of the shape is changed.
// It prints what the library needs and the catalogue does not tell: "dome x y z radius" of the domes for the screws of
// PCB1 (z is their top), "slot z height" of the holders for lying boards and "stand y width" of those for standing ones.
#include <BRepAdaptor_Surface.hxx>
#include <BRepBndLib.hxx>
#include <BRepBuilderAPI_Transform.hxx>
#include <BRep_Builder.hxx>
#include <Bnd_Box.hxx>
#include <Interface_Static.hxx>
#include <Quantity_Color.hxx>
#include <STEPCAFControl_Writer.hxx>
#include <STEPControl_Reader.hxx>
#include <TDataStd_Name.hxx>
#include <TDocStd_Document.hxx>
#include <TopExp_Explorer.hxx>
#include <TopoDS.hxx>
#include <TopoDS_Compound.hxx>
#include <XCAFApp_Application.hxx>
#include <XCAFDoc_ColorTool.hxx>
#include <XCAFDoc_DocumentTool.hxx>
#include <XCAFDoc_ShapeTool.hxx>
#include <gp_Cylinder.hxx>
#include <gp_Pln.hxx>
#include <gp_Trsf.hxx>
#include <algorithm>
#include <cmath>
#include <cstdio>
#include <cstdlib>
#include <set>
#include <string>
#include <tuple>
#include <vector>

namespace {

struct Box {
    double low[3], high[3];
    double size(int axis) const { return high[axis] - low[axis]; }
    double middle(int axis) const { return (high[axis] + low[axis]) / 2; }
};

Box boxOf(const TopoDS_Shape& shape) {
    Bnd_Box box;
    BRepBndLib::AddOptimal(shape, box, false, false);
    Box out;
    box.Get(out.low[0], out.low[1], out.low[2], out.high[0], out.high[1], out.high[2]);
    return out;
}

double rounded(double v) { return std::round(v * 1000) / 1000 + 0.0; }

// The planes of a holder that face along an axis: position, which way, and the box of the face.
struct Plane {
    double at;
    int way;
    Box box;
};

std::vector<Plane> planesOf(const TopoDS_Shape& solid, int axis) {
    std::vector<Plane> out;
    for (TopExp_Explorer e(solid, TopAbs_FACE); e.More(); e.Next()) {
        const TopoDS_Face face = TopoDS::Face(e.Current());
        const BRepAdaptor_Surface surface(face);
        if (surface.GetType() != GeomAbs_Plane) continue;
        const gp_Pln plane = surface.Plane();
        double n = plane.Axis().Direction().Coord(axis + 1);
        if (std::abs(n) < 0.999) continue;
        if (!plane.Direct()) n = -n;
        if (face.Orientation() == TopAbs_REVERSED) n = -n;
        const Box box = boxOf(face);
        out.push_back({box.middle(axis), n > 0 ? 1 : -1, box});
    }
    return out;
}

void tellDomes(const TopoDS_Shape& base) {
    std::set<std::tuple<double, double, double, double>> domes;
    for (TopExp_Explorer e(base, TopAbs_FACE); e.More(); e.Next()) {
        const BRepAdaptor_Surface surface(TopoDS::Face(e.Current()));
        if (surface.GetType() != GeomAbs_Cylinder) continue;
        const gp_Cylinder cylinder = surface.Cylinder();
        if (std::abs(cylinder.Axis().Direction().Z()) < 0.999 || std::abs(cylinder.Radius() - 1.85) > 0.01) continue;
        const gp_Pnt at = cylinder.Location();
        domes.insert({rounded(at.X()), rounded(at.Y()), rounded(boxOf(e.Current()).high[2]), rounded(cylinder.Radius())});
    }
    for (const auto& [x, y, z, r] : domes) std::printf("dome %g %g %g %g\n", x, y, z, r);
}

void tellSlots(const TopoDS_Shape& holder) {
    std::set<std::pair<double, double>> lying, standing;
    const std::vector<Plane> up = planesOf(holder, 2), side = planesOf(holder, 1);
    // From a face that looks up to the nearest one above it that looks down, both of the same rib.
    for (const Plane& a : up)
        for (const Plane& b : up)
            if (a.way > 0 && b.way < 0 && b.at > a.at && b.at - a.at < 2.5 && a.box.size(1) > 2.5 && std::abs(a.box.middle(1) - b.box.middle(1)) < 0.1)
                lying.insert({rounded(a.at), rounded(b.at - a.at)});
    for (const Plane& a : side)
        for (const Plane& b : side)
            if (a.way > 0 && b.way < 0 && b.at > a.at && b.at - a.at < 2.5 && a.box.size(2) > 5 && std::abs(a.box.middle(2) - b.box.middle(2)) < 0.1)
                standing.insert({rounded((a.at + b.at) / 2), rounded(b.at - a.at)});
    for (const auto& [z, h] : lying) std::printf("slot %g %g\n", z, h);
    for (const auto& [y, w] : standing) std::printf("stand %g %g\n", y, w);
}

}   // namespace

int main(int argc, char** argv) {
    if (argc != 5) {
        std::fprintf(stderr, "original3d <original.stp> <output.step> <name> <width>\n");
        return 2;
    }
    const double width = std::atof(argv[4]);
    STEPControl_Reader reader;
    if (reader.ReadFile(argv[1]) != IFSelect_RetDone || !reader.TransferRoots()) {
        std::fprintf(stderr, "Cannot read %s\n", argv[1]);
        return 1;
    }
    // The cover and the base are as wide as the enclosure; the base is the one nearer the rail.
    std::vector<TopoDS_Shape> solids;
    std::vector<Box> boxes;
    for (TopExp_Explorer e(reader.OneShape(), TopAbs_SOLID); e.More(); e.Next()) {
        solids.push_back(e.Current());
        boxes.push_back(boxOf(e.Current()));
    }
    int base = -1, cover = -1;
    for (int i = 0; i < static_cast<int>(solids.size()); ++i) {
        if (std::abs(boxes[i].size(2) - width) > 1.5 || boxes[i].size(0) < 80) continue;
        if (base < 0 || boxes[i].low[1] < boxes[base].low[1]) base = i;
        if (cover < 0 || boxes[i].high[1] > boxes[cover].high[1]) cover = i;
    }
    if (base < 0 || cover < 0 || base == cover) {
        std::fprintf(stderr, "%s: a base and a cover %g mm wide expected\n", argv[1], width);
        for (const Box& b : boxes) std::fprintf(stderr, "  %.2f x %.2f x %.2f\n", b.size(0), b.size(1), b.size(2));
        return 1;
    }
    gp_Trsf place;
    place.SetValues(0, 0, 1, -boxes[base].middle(2),
                    1, 0, 0, -boxes[base].middle(0),
                    0, 1, 0, -boxes[base].low[1]);

    Handle(TDocStd_Document) doc;
    XCAFApp_Application::GetApplication()->NewDocument("MDTV-XCAF", doc);
    Handle(XCAFDoc_ShapeTool) shapes = XCAFDoc_DocumentTool::ShapeTool(doc->Main());
    Handle(XCAFDoc_ColorTool) colours = XCAFDoc_DocumentTool::ColorTool(doc->Main());
    TopoDS_Compound all;
    BRep_Builder builder;
    builder.MakeCompound(all);
    std::vector<TopoDS_Shape> parts;
    for (const TopoDS_Shape& solid : solids) {
        parts.push_back(BRepBuilderAPI_Transform(solid, place, true).Shape());
        builder.Add(all, parts.back());
    }
    const TDF_Label label = shapes->AddShape(all, false);
    TDataStd_Name::Set(label, argv[3]);
    // RAL 7035 and RAL 7016 of the catalogue; the clips for the rail are black in its pictures, the holders as the base.
    const Quantity_Color light(0.796, 0.816, 0.800, Quantity_TOC_sRGB), dark(0.220, 0.243, 0.259, Quantity_TOC_sRGB), black(0.09, 0.09, 0.10, Quantity_TOC_sRGB);
    Box whole = boxOf(all);
    for (int i = 0; i < static_cast<int>(parts.size()); ++i) {
        const Box box = boxOf(parts[i]);
        const bool clip = box.size(2) < 8, holder = !clip && i != base && i != cover;
        colours->SetColor(shapes->AddSubShape(label, parts[i]), i == cover ? light : clip ? black : dark, XCAFDoc_ColorSurf);
        if (holder && box.middle(0) > 0) tellSlots(parts[i]);
    }
    tellDomes(parts[base]);
    std::printf("parts %d box %g %g %g\n", static_cast<int>(parts.size()), rounded(whole.size(0)), rounded(whole.size(1)), rounded(whole.high[2]));

    Interface_Static::SetCVal("write.step.unit", "MM");
    STEPCAFControl_Writer writer;
    writer.SetColorMode(true);
    if (!writer.Transfer(doc, STEPControl_AsIs) || writer.Write(argv[2]) != IFSelect_RetDone) {
        std::fprintf(stderr, "Cannot write %s\n", argv[2]);
        return 1;
    }
    return 0;
}
