// Writes the STEP model of a DIN rail enclosure of the series apra Rail DB: a base, and a cover in three steps.
//
//     rail3d <output.step> <name> <width> <open 0|1> <vents 0|1> <terminals 0|1>
//
// Millimetres. X along the rail, Y across it, Z away from it; Z = 0 is the back. From the catalogue: 90 mm high, 58 mm
// deep, the widths, the colours. The steps are those of the originals of the other types. Without the clips and holders.
// Only for the types apra-norm offers no original of: see rail_library.py.
#include <BRepAlgoAPI_Cut.hxx>
#include <BRepAlgoAPI_Fuse.hxx>
#include <BRepFilletAPI_MakeFillet.hxx>
#include <BRepPrimAPI_MakeBox.hxx>
#include <Interface_Static.hxx>
#include <Quantity_Color.hxx>
#include <STEPCAFControl_Writer.hxx>
#include <ShapeUpgrade_UnifySameDomain.hxx>
#include <TDataStd_Name.hxx>
#include <TDocStd_Document.hxx>
#include <TopExp_Explorer.hxx>
#include <TopoDS.hxx>
#include <XCAFApp_Application.hxx>
#include <XCAFDoc_ColorTool.hxx>
#include <XCAFDoc_DocumentTool.hxx>
#include <XCAFDoc_ShapeTool.hxx>
#include <algorithm>
#include <cstdlib>
#include <iostream>
#include <string>

namespace {
// Centred across X and Y.
TopoDS_Shape block(double w, double h, double z0, double z1, double x = 0, double y = 0) {
    return BRepPrimAPI_MakeBox(gp_Pnt(x - w / 2, y - h / 2, z0), gp_Pnt(x + w / 2, y + h / 2, z1)).Shape();
}
TopoDS_Shape fuse(const TopoDS_Shape& a, const TopoDS_Shape& b) { return BRepAlgoAPI_Fuse(a, b).Shape(); }
TopoDS_Shape cut(const TopoDS_Shape& a, const TopoDS_Shape& b) { return BRepAlgoAPI_Cut(a, b).Shape(); }
TopoDS_Shape rounded(const TopoDS_Shape& shape, double r) {
    ShapeUpgrade_UnifySameDomain one(shape);
    one.Build();
    BRepFilletAPI_MakeFillet fillet(one.Shape());
    for (TopExp_Explorer edge(one.Shape(), TopAbs_EDGE); edge.More(); edge.Next()) fillet.Add(r, TopoDS::Edge(edge.Current()));
    fillet.Build();
    return fillet.IsDone() ? fillet.Shape() : one.Shape();
}
}  // namespace

int main(int argc, char** argv) {
    if (argc != 7) {
        std::cerr << "rail3d <output.step> <name> <width> <open 0|1> <vents 0|1> <terminals 0|1>\n";
        return 2;
    }
    const double w = std::atof(argv[3]);
    const bool open = std::atoi(argv[4]), vents = std::atoi(argv[5]), terminals = std::atoi(argv[6]);
    const double wall = 2.0, room = w - 2 * wall, split = 26;

    // The base: a tray, its floor stepped over the rail.
    TopoDS_Shape base = cut(rounded(block(w, 90, 0, split + 1), 0.8), block(w + 1, 91, split, split + 2));
    base = cut(base, block(w + 1, 40, -1, 7));
    base = cut(base, cut(block(room, 87, 1.7, split + 1), block(w, 44, 0, 9)));

    // The cover: 90, 61.6 and 44.5 mm high, one step after the other.
    TopoDS_Shape outer = fuse(fuse(block(w, 90, split - 1, 31.3), block(w, 61.6, 30, 47.8)), block(w, 44.5, 46, 58));
    outer = cut(rounded(outer, 0.8), block(w + 1, 91, split - 2, split));
    const TopoDS_Shape inner = fuse(fuse(block(room, 86.6, split - 1, 29.8), block(room, 58.6, 29, 46.3)), block(room, 41.6, 46, 56.3));
    TopoDS_Shape cover = cut(outer, inner);
    if (open) cover = cut(cut(cover, block(w - 2.4, 42, 55.5, 59)), block(room, 41.6, 55, 59));
    if (vents) {
        const int count = std::max(1, static_cast<int>((w - 10) / 3.5));
        for (int side : {-1, 1}) {
            for (int i = 0; i < count; ++i) cover = cut(cover, block(1.5, 8, 34, 44, (i - (count - 1) / 2.0) * 3.5, side * 31));
        }
    }
    if (terminals) {
        for (int side : {-1, 1}) {
            base = cut(base, block(room - 1, 10, 16, split + 1, 0, side * 45));
            cover = cut(cover, block(room - 1, 10, split - 1, 29, 0, side * 45));
        }
    }

    Handle(TDocStd_Document) doc;
    XCAFApp_Application::GetApplication()->NewDocument("MDTV-XCAF", doc);
    Handle(XCAFDoc_ShapeTool) shapes = XCAFDoc_DocumentTool::ShapeTool(doc->Main());
    Handle(XCAFDoc_ColorTool) colours = XCAFDoc_DocumentTool::ColorTool(doc->Main());
    const auto add = [&](const TopoDS_Shape& shape, const std::string& name, Quantity_Color colour) {
        const TDF_Label label = shapes->AddShape(shape, false);
        TDataStd_Name::Set(label, name.c_str());
        colours->SetColor(label, colour, XCAFDoc_ColorSurf);
    };
    add(base, std::string(argv[2]) + " base", Quantity_Color(56 / 255.0, 62 / 255.0, 66 / 255.0, Quantity_TOC_sRGB));      // RAL 7016
    add(cover, std::string(argv[2]) + " cover", Quantity_Color(203 / 255.0, 208 / 255.0, 204 / 255.0, Quantity_TOC_sRGB));  // RAL 7035
    Interface_Static::SetCVal("write.step.unit", "MM");
    STEPCAFControl_Writer writer;
    writer.SetColorMode(true);
    if (!writer.Transfer(doc, STEPControl_AsIs) || writer.Write(argv[1]) != IFSelect_RetDone) {
        std::cerr << "Cannot write " << argv[1] << "\n";
        return 1;
    }
    return 0;
}
