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
#include "mesh/VolumeQuality.hpp"
#include "sketch/Sketch.hpp"
#include "utils/Logger.hpp"

#include <format>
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

namespace
{
VolumeMesh makeVolumeMesh(const Config& config)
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
}  // namespace

VolumeMesh volumeCaseMesh(const Config& config)
{
    VolumeMesh          mesh    = makeVolumeMesh(config);
    const VolumeQuality quality = VolumeQuality::of(mesh);
    Logger::get().info(std::format("Steepest face of the mesh: {:.0f} degrees (0 is the best, 90 the worst)",
                                   quality.angle));
    if (quality.steep > 0)
        Logger::get().warn(std::format("{} faces of the mesh are steeper than {:.0f} degrees, which makes the result "
                                       "less accurate; the worst is at x {:.4g}, y {:.4g}, z {:.4g}",
                                       quality.steep, VolumeQuality::STEEP, quality.worst.x(), quality.worst.y(),
                                       quality.worst.z()));
    return mesh;
}
