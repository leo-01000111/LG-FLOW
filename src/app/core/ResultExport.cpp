#include "core/ResultExport.hpp"

#include "core/Field.hpp"
#include "core/Mesh.hpp"
#include "io/VTKWriter.hpp"

#include <QDir>

#include <filesystem>
#include <fstream>
#include <iomanip>
#include <stdexcept>

void exportResults(const QString& folder, const FlowSnapshot& snapshot,
                   const std::vector<std::array<double, 3>>& residuals, const QString& format)
{
    VTKWriter writer(VTKWriter::parseFormat(format.toStdString()));
    if (!QDir().mkpath(folder))
        throw std::runtime_error("Cannot create the folder '" + folder.toStdString() + "'");

    Mesh mesh;
    mesh.load(snapshot.nx, snapshot.ny, snapshot.lx, snapshot.ly);
    Field<double>          pressure(mesh);
    Field<Eigen::Vector2d> velocity(mesh);
    Field<double>          temperature(mesh);
    for (int c = 0; c < mesh.numCells(); ++c)
    {
        const auto k = static_cast<std::size_t>(c);
        pressure[c]  = snapshot.p.at(k);
        velocity[c]  = Eigen::Vector2d(snapshot.u.at(k), snapshot.v.at(k));
        if (!snapshot.t.empty())
            temperature[c] = snapshot.t.at(k);
    }
    writer.write(QDir(folder).filePath("result.vtu").toLocal8Bit().toStdString(), mesh, pressure,
                 velocity, snapshot.t.empty() ? nullptr : &temperature);

    const QString history = QDir(folder).filePath("history.csv");
    std::ofstream out{std::filesystem::path(history.toStdWString())};
    out << "iter,vel_residual,cont_residual,pressure_residual\n"
        << std::scientific << std::setprecision(8);
    for (std::size_t k = 0; k < residuals.size(); ++k)
        out << k + 1 << ',' << residuals[k][0] << ',' << residuals[k][1] << ',' << residuals[k][2]
            << '\n';
    out.close();
    if (!out)
        throw std::runtime_error("Cannot write '" + history.toStdString() + "'");

    writeWallForces(std::filesystem::path(QDir(folder).filePath("forces.csv").toStdWString()),
                    snapshot.forces);
    if (!snapshot.heat.empty())
        writeWallHeat(std::filesystem::path(QDir(folder).filePath("heat.csv").toStdWString()),
                      snapshot.heat);
}
