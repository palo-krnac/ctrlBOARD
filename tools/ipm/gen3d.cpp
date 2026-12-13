// Writes a simple STEP model of a module: a body box and pins as boxes, coloured.
// Input lines:  body cx cy w h z0 z1  |  pin x y wx wy z0 z1  |  mark x y r z  (all mm, KiCad top view: y down;
// the model is written with y up, so it needs no turning in the footprint)
#include <BRepPrimAPI_MakeBox.hxx>
#include <BRepPrimAPI_MakeCylinder.hxx>
#include <STEPCAFControl_Writer.hxx>
#include <TDocStd_Document.hxx>
#include <XCAFDoc_DocumentTool.hxx>
#include <XCAFDoc_ShapeTool.hxx>
#include <XCAFDoc_ColorTool.hxx>
#include <TDataStd_Name.hxx>
#include <TopoDS_Compound.hxx>
#include <BRep_Builder.hxx>
#include <Quantity_Color.hxx>
#include <gp_Ax2.hxx>
#include <fstream>
#include <sstream>
#include <string>
int main(int argc, char** argv) {
    std::ifstream in(argv[1]);
    BRep_Builder b;
    TopoDS_Compound body, pins, marks;
    b.MakeCompound(body); b.MakeCompound(pins); b.MakeCompound(marks);
    std::string line;
    while (std::getline(in, line)) {
        std::istringstream s(line);
        std::string kind; s >> kind;
        if (kind == "body" || kind == "pin") {
            double x, y, w, h, z0, z1; s >> x >> y >> w >> h >> z0 >> z1;
            y = -y;
            TopoDS_Shape box = BRepPrimAPI_MakeBox(gp_Pnt(x - w / 2, y - h / 2, z0), gp_Pnt(x + w / 2, y + h / 2, z1)).Shape();
            b.Add(kind == "body" ? body : pins, box);
        } else if (kind == "mark") {
            double x, y, r, z; s >> x >> y >> r >> z; y = -y;
            b.Add(marks, BRepPrimAPI_MakeCylinder(gp_Ax2(gp_Pnt(x, y, z), gp_Dir(0, 0, 1)), r, 0.05).Shape());
        }
    }
    Handle(TDocStd_Document) doc = new TDocStd_Document("XmlXCAF");
    Handle(XCAFDoc_ShapeTool) shapes = XCAFDoc_DocumentTool::ShapeTool(doc->Main());
    Handle(XCAFDoc_ColorTool) colours = XCAFDoc_DocumentTool::ColorTool(doc->Main());
    TopoDS_Compound all; b.MakeCompound(all);
    TDF_Label top = shapes->NewShape();
    TDataStd_Name::Set(top, TCollection_ExtendedString(argc > 3 ? argv[3] : "module"));
    const auto part = [&](const TopoDS_Compound& c, const char* name, double r, double g, double bl) {
        TDF_Label l = shapes->AddShape(c, false);
        TDataStd_Name::Set(l, TCollection_ExtendedString(name));
        colours->SetColor(l, Quantity_Color(r, g, bl, Quantity_TOC_RGB), XCAFDoc_ColorSurf);
        shapes->AddComponent(top, l, TopLoc_Location());
    };
    part(body, "body", 0.12, 0.12, 0.13);
    part(pins, "pins", 0.80, 0.80, 0.78);
    part(marks, "marks", 0.95, 0.95, 0.95);
    shapes->UpdateAssemblies();
    STEPCAFControl_Writer w;
    w.SetColorMode(true); w.SetNameMode(true);
    w.Transfer(doc, STEPControl_AsIs);
    return w.Write(argv[2]) == IFSelect_RetDone ? 0 : 1;
}
