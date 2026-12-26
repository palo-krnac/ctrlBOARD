// The original 3D model of a Hammond 1551V enclosure, turned and coloured for the library: see README.md.
//
//     original3d <original.stp> <output.step> <name> <0|180> <red> <green> <blue>
//
// Hammond stands the enclosure on the XZ plane with Y up. Here Z is up, X of the footprint is their Z and Y their X,
// and Z = 0 is the top of a board 1.6 mm thick on the standoffs. Nothing of the shape is changed.
#include <BRepBuilderAPI_Transform.hxx>
#include <BRep_Builder.hxx>
#include <Interface_Static.hxx>
#include <Quantity_ColorRGBA.hxx>
#include <STEPCAFControl_Writer.hxx>
#include <STEPControl_Reader.hxx>
#include <TDataStd_Name.hxx>
#include <TDocStd_Document.hxx>
#include <TopExp_Explorer.hxx>
#include <TopoDS_Compound.hxx>
#include <XCAFApp_Application.hxx>
#include <XCAFDoc_ColorTool.hxx>
#include <XCAFDoc_DocumentTool.hxx>
#include <XCAFDoc_ShapeTool.hxx>
#include <gp_Trsf.hxx>
#include <cstdlib>
#include <iostream>
#include <string>

int main(int argc, char** argv) {
    if (argc != 8) {
        std::cerr << "original3d <original.stp> <output.step> <name> <0|180> <red> <green> <blue>\n";
        return 2;
    }
    const double boardTop = 2.5 + 4.0 + 1.6;   // the base, the standoffs, the board
    const double turn = std::string(argv[4]) == "180" ? -1 : 1;

    STEPControl_Reader reader;
    if (reader.ReadFile(argv[1]) != IFSelect_RetDone || !reader.TransferRoots()) {
        std::cerr << "Cannot read " << argv[1] << "\n";
        return 1;
    }
    gp_Trsf place;
    place.SetValues(0, 0, turn, 0,
                    turn, 0, 0, 0,
                    0, 1, 0, -boardTop);
    TopoDS_Compound all;
    BRep_Builder builder;
    builder.MakeCompound(all);
    int parts = 0;
    for (TopExp_Explorer solid(reader.OneShape(), TopAbs_SOLID); solid.More(); solid.Next(), ++parts)
        builder.Add(all, BRepBuilderAPI_Transform(solid.Current(), place, true).Shape());
    if (parts != 2) {
        std::cerr << argv[1] << ": a base and a cover expected, " << parts << " solids found\n";
        return 1;
    }

    Handle(TDocStd_Document) doc;
    XCAFApp_Application::GetApplication()->NewDocument("MDTV-XCAF", doc);
    Handle(XCAFDoc_ShapeTool) shapes = XCAFDoc_DocumentTool::ShapeTool(doc->Main());
    Handle(XCAFDoc_ColorTool) colours = XCAFDoc_DocumentTool::ColorTool(doc->Main());
    const TDF_Label label = shapes->AddShape(all, false);
    TDataStd_Name::Set(label, argv[3]);
    colours->SetColor(label, Quantity_Color(std::atof(argv[5]), std::atof(argv[6]), std::atof(argv[7]), Quantity_TOC_sRGB), XCAFDoc_ColorSurf);
    Interface_Static::SetCVal("write.step.unit", "MM");
    STEPCAFControl_Writer writer;
    writer.SetColorMode(true);
    if (!writer.Transfer(doc, STEPControl_AsIs) || writer.Write(argv[2]) != IFSelect_RetDone) {
        std::cerr << "Cannot write " << argv[2] << "\n";
        return 1;
    }
    return 0;
}
