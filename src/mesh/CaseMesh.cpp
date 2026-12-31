#include "mesh/CaseMesh.hpp"

#include "io/GmshReader.hpp"
#include "mesh/BoxMesher.hpp"
#include "mesh/CellOrder.hpp"
#include "mesh/DrawingMesher.hpp"
#include "mesh/RectangleMesher.hpp"
#include "mesh/ShapeMesher.hpp"
#include "mesh/Sheet.hpp"
#include "mesh/SheetMesher.hpp"
#include "mesh/SolidMesher.hpp"
#include "sketch/Sketch.hpp"

#include <string>

UnstructuredMesh caseMesh(const Config& config)
{
    if (ShapeMesher::hasShape(config))
        return ShapeMesher::meshes(config, false).fluid;
    if (!config.has("mesh.file") && config.has("mesh.Nx"))
        return rectangleMesh(config);
    const std::string file = config.get<std::string>("mesh.file", std::string("mesh.msh"));
    if (isShape(file))
        return drawingMesh(readShape(file), config);
    UnstructuredMesh mesh;
    GmshReader       reader;
    reader.read(file, mesh);
    return mesh;
}

VolumeMesh volumeCaseMesh(const Config& config)
{
    if (!config.has("mesh.file"))
    {
        if (Sheet::any(config))
            return inSpatialOrder(sheetMesh(config));
        if (ShapeMesher::hasShape(config))
            return inSpatialOrder(SolidMesher::mesh(config));
        return boxMesh(config);
    }
    VolumeMesh mesh;
    GmshReader reader;
    reader.read(config.get<std::string>("mesh.file"), mesh);
    return inSpatialOrder(mesh);
}
