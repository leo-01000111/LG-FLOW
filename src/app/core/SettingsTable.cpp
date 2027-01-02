#include "core/SettingsTable.hpp"

#include "core/FieldNames.hpp"
#include "mesh/FineRegion.hpp"
#include "mesh/Sheet.hpp"

#include <algorithm>
#include <cmath>
#include <limits>
#include <map>
#include <tuple>

namespace
{
constexpr double UNBOUNDED      = std::numeric_limits<double>::infinity();
constexpr int    MAX_CELLS_SIDE = 2048;  ///< Larger meshes exhaust memory in the direct solver.
constexpr int    MAX_STEPS      = 1000000000;

Setting real(const QString& key, const QString& object, const QString& section,
             const QString& label, const QString& unit, const QString& def, double lo, double hi,
             bool loOpen, const QString& help)
{
    return {key, object, section, label, SettingType::REAL, unit, def, lo, hi, loOpen, {}, help};
}

Setting positive(const QString& key, const QString& object, const QString& section,
                 const QString& label, const QString& unit, const QString& def, const QString& help)
{
    return real(key, object, section, label, unit, def, 0.0, UNBOUNDED, true, help);
}

Setting integer(const QString& key, const QString& object, const QString& section,
                const QString& label, const QString& unit, const QString& def, int lo, int hi,
                const QString& help)
{
    return {key, object, section, label, SettingType::INTEGER, unit, def,
            static_cast<double>(lo), static_cast<double>(hi), false, {}, help};
}

Setting choice(const QString& key, const QString& object, const QString& section,
               const QString& label, const QString& def, std::vector<Choice> choices,
               const QString& help)
{
    return {key, object, section, label, SettingType::CHOICE, {}, def, 0.0, 0.0, false,
            std::move(choices), help};
}

Setting text(const QString& key, const QString& object, const QString& section,
             const QString& label, const QString& def, const QString& help)
{
    return {key, object, section, label, SettingType::TEXT, {}, def, 0.0, 0.0, false, {}, help};
}

Setting derived(const QString& key, const QString& object, const QString& section,
                const QString& label, const QString& unit, const QString& help)
{
    return {key, object, section, label, SettingType::DERIVED, unit, {}, 0.0, 0.0, false, {}, help};
}

Setting view(Setting setting)
{
    setting.view = true;
    return setting;
}

/// @param object Tree entry that shows the rows. @param solid Heat can also go into a body.
void addThermal(std::vector<Setting>& rows, const QString& side, const QString& object, bool solid)
{
    const QString prefix = "bc." + side + ".";
    std::vector<Choice> kinds{{"insulated", "Insulation"},
                              {"temperature", "Temperature"},
                              {"heat_flux", "Heat flux"}};
    if (solid)
        kinds.push_back({"solid", "Solid inside"});
    rows.push_back(choice(prefix + "thermal", object, "Heat", "Wall has", "insulated", kinds,
                          solid
                              ? "Insulation lets no heat through. With a solid inside, heat "
                                "is conducted through the shape."
                              : "Insulation lets no heat through. Otherwise give the "
                                "temperature of the wall or the heat flux."));
    rows.push_back(real(prefix + "temperature", object, "Heat", "Temperature", "K", "293.15",
                        -UNBOUNDED, UNBOUNDED, false,
                        "Temperature of the wall, or of the fluid that comes in."));
    rows.push_back(real(prefix + "heat_flux", object, "Heat", "Heat flux", "W/m²", "0",
                        -UNBOUNDED, UNBOUNDED, false,
                        "Heat into the fluid. Negative cools it."));
}

/// The condition of a side and what it has to do with heat. Only a surface in the domain, which has a
/// name of its own, can be a fan.
void addSide(std::vector<Setting>& rows, const QString& side, const QString& object, bool named = false)
{
    std::vector<Choice> types{{"WALL", "Wall"},
                                    {"INLET", "Inlet"},
                                    {"PARABOLIC_INLET", "Parabolic inlet"},
                                    {"PRESSURE_INLET", "Pressure inlet"},
                                    {"OUTLET", "Outlet"},
                                    {"SYMMETRY", "Symmetry"},
                                    {"", "Not set"}};
    if (named)
        types.push_back({"FAN", "Fan"});
    const QString prefix = "bc." + side + ".";
    rows.push_back(choice(prefix + "type", object, "Condition", "Type", "", types,
                          "A wall holds the fluid at the wall speed. An inlet prescribes "
                          "the velocity. A pressure inlet and an outlet prescribe the pressure, and "
                          "the flow between them follows."));
    rows.push_back(real(prefix + "pressure", object, "Condition", "Pressure", "Pa", "0",
                        -UNBOUNDED, UNBOUNDED, false,
                        "At a pressure inlet the total pressure: that of the fluid at rest, before "
                        "it comes in. At an outlet the static pressure."));
    rows.push_back(choice(prefix + "sound", object, "Condition", "Sound", "reflect",
                          {{"reflect", "Is reflected"}, {"leave", "Leaves"}},
                          "An outlet that holds its pressure sends sound back. If sound leaves, only the mean "
                          "pressure is held, as at a long pipe or an open space."));
    if (named)
        rows.push_back(text(prefix + "curve", object, "Condition", "Fan curve", "",
                        "A file with the pressure rise at each flow through the fan, in place of one rise. "
                        "Its first line names the columns: flow (m³/s, or m²/s per metre of depth in 2D) and "
                        "pressure (Pa). It counts for the part of the fan in the domain, so for half a fan "
                        "halve the flows."));
    if (named)
        rows.push_back(real(prefix + "pressure_jump", object, "Condition", "Pressure rise", "Pa", "0",
                        -UNBOUNDED, UNBOUNDED, false,
                        "By how much the pressure behind the fan is above that in front of it. In 2D the fan "
                        "blows to the right, or straight up. In 3D, before the surface is turned, it blows to the right, up or to the front, "
                        "whichever is across it. A negative rise blows the other way."));
    rows.push_back(text(prefix + "profile", object, "Condition", "Profile", "",
                        "A file with the speed at points along this inlet, in place of the speeds "
                        "below. Its first line names the columns: y (or x), speed, and if you have "
                        "them k and epsilon. Fluent profiles (.prof) work too."));
    rows.push_back(real(prefix + "value_x", object, "Condition", "Horizontal speed", "m/s", "0",
                        -UNBOUNDED, UNBOUNDED, false, "Velocity in x on this boundary."));
    rows.push_back(real(prefix + "value_y", object, "Condition", "Vertical speed", "m/s", "0",
                        -UNBOUNDED, UNBOUNDED, false, "Velocity in y on this boundary."));
    rows.push_back(real(prefix + "value_z", object, "Condition", "Speed to the front", "m/s", "0",
                        -UNBOUNDED, UNBOUNDED, false, "Velocity in z on this boundary."));
    addThermal(rows, side, object, false);
}

std::vector<Setting> buildSettings()
{
    std::vector<Setting> rows{
        choice("mesh.dimensions", "domain", "Size", "Dimensions", "2", {{"2", "2D"}, {"3", "3D"}},
               "3D adds a depth and two more sides."),
        text("mesh.file", "mesh", "From a file", "Mesh file", "",
             "A mesh from Gmsh, saved as version 2 ASCII, a drawing (.draw) or a sketch (.sketch). Its size, cells and sides replace those "
             "of the domain. Lengths in the view start at its lower left corner. Leave it empty "
             "for a rectangle or a box."),
        positive("mesh.Lx", "domain", "Size", "Width", "m", "1", "Length of the domain in x."),
        positive("mesh.Ly", "domain", "Size", "Height", "m", "1", "Length of the domain in y."),
        choice("mesh.axis", "domain", "Size", "Around an axis", "none",
               {{"none", "No"}, {"x", "Around y = 0"}},
               "For pipes and other round things. The flow is the same all around the line y = 0, "
               "and y is the distance from it. Give the side on the line the type Symmetry. Forces "
               "and flow rates are those all the way around."),
        positive("mesh.Lz", "domain", "Size", "Depth", "m", "1", "Length of the domain in z."),
        text("case.title", "domain", "Case", "Title", "", "Name shown in the case list."),

        integer("mesh.Nx", "mesh", "Cells", "Across", "", "16", 1, MAX_CELLS_SIDE,
                "Number of cells in x."),
        integer("mesh.Ny", "mesh", "Cells", "Up", "", "16", 1, MAX_CELLS_SIDE,
                "Number of cells in y."),
        integer("mesh.Nz", "mesh", "Cells", "Deep", "", "16", 1, MAX_CELLS_SIDE,
                "Number of cells in z."),
        real("mesh.cell", "mesh", "Cells", "Size", "m", "", 0.0, UNBOUNDED, true,
             "Length of the sides of the triangles. Empty for a 40th of the domain."),
        real("mesh.wall_cell", "mesh", "Cells", "First at walls", "m", "0", 0.0, UNBOUNDED, false,
             "Thickness of the first cell at walls. They grow by 20 % each until they have the "
             "normal size. 0 leaves the mesh as it is. Around a solid in 3D only the solid gets "
             "them, unless there are thin walls too. Turbulent flow needs a y+ of about 1 or less, which the status bar shows."),
        derived("=cells", "mesh", "Cells", "Total", "", "Number of cells in the whole domain."),
        choice("mesh.adapt", "mesh", "While it runs", "Refine by itself", "false",
               {{"false", "Off"}, {"true", "On"}},
               "Splits cells where the flow changes much, and joins them again where it does not. "
               "For steady flow in 2D, without a rotor or a solid that conducts heat, and for a steady gas in 3D."),
        choice("mesh.adapt_by", "mesh", "While it runs", "Look at", "auto",
               {{"auto", "Automatic"},
                {"pressure", "Pressure"},
                {"velocity", "Velocity"},
                {"temperature", "Temperature"}},
               "Which change counts. Automatic takes the pressure in a gas, which shows shocks, and "
               "the velocity otherwise."),
        integer("mesh.adapt_every", "mesh", "While it runs", "Every", "steps", "100", 1, 1000000,
                "The flow needs some steps to settle on the new cells."),
        integer("mesh.adapt_levels", "mesh", "While it runs", "Split up to", "times", "2", 1, 5,
                "Each time makes a cell half as large. In 3D one cell then becomes eight."),
        positive("mesh.adapt_refine", "mesh", "While it runs", "Split above", "", "2",
                 "Change across a cell, over its mean. Smaller gives more cells."),
        real("mesh.adapt_coarsen", "mesh", "While it runs", "Join below", "", "0.5", 0.0, UNBOUNDED,
             false, "Must be smaller than the value above."),
        derived("=angle", "mesh", "Quality", "Smallest angle", "°",
                "The sharpest corner of all cells in the mesh shown. Flat triangles make a result "
                "less accurate: 60 is the best, and below 15 is worth a look. Worst cells in the "
                "Show menu marks ten of them. Make the mesh counts the thin cells at walls too."),
        derived("=steepest", "mesh", "Quality", "Steepest face", "°",
                "The line from cell to cell should go straight through the face between them. This is the "
                "largest angle between the two: 0 is the best, and above 75 a result becomes inaccurate. The console "
                "says where it is when a run starts."),
        derived("=aspect", "mesh", "Quality", "Aspect ratio", "", "Cell width over cell height."),
        derived("=peclet", "mesh", "Quality", "Cell Péclet number", "",
                "Largest boundary speed times cell width over viscosity. Central convection "
                "tends to be unstable above 2."),

        choice("shape.type", "shape", "Shape", "Type", "none",
               {{"none", "None"}, {"circle", "Circle"}, {"rectangle", "Rectangle"},
                {"outline", "Outline from a file"}, {"stl", "STL file"}},
               "A solid body in the flow. The domain is then meshed around it, with triangles in "
               "2D and tetrahedra in 3D."),
        text("shape.file", "shape", "Shape", "File", "",
             "In 2D a text file with one point of the outline per line, x and y. In 3D an STL "
             "file of a closed surface."),
        positive("shape.scale", "shape", "Shape", "Scale", "", "1",
                 "Multiplies the coordinates in the file. An STL file in millimetres needs 0.001."),
        positive("shape.width", "shape", "Size", "Width", "m", "0.2",
                 "Width of the rectangle, or diameter of the circle."),
        positive("shape.height", "shape", "Size", "Height", "m", "0.2",
                 "Height of the rectangle before it is turned."),
        real("shape.x", "shape", "Position", "Centre x", "m", "", -UNBOUNDED, UNBOUNDED, false,
             "Distance from the left edge. For an outline, where its origin goes."),
        real("shape.y", "shape", "Position", "Centre y", "m", "", -UNBOUNDED, UNBOUNDED, false,
             "Height above the bottom edge."),
        real("shape.z", "shape", "Position", "Centre z", "m", "", -UNBOUNDED, UNBOUNDED, false,
             "Distance from the back."),
        real("shape.angle_x", "shape", "Position", "Angle about x", "°", "0", -360.0, 360.0, false,
             "Rotation about the direction of the width, before the other two."),
        real("shape.angle_y", "shape", "Position", "Angle about y", "°", "0", -360.0, 360.0, false,
             "Rotation about the vertical direction, after the one about x."),
        real("shape.angle", "shape", "Position", "Angle", "°", "0", -360.0, 360.0, false,
             "Counter-clockwise rotation. In 3D about the z axis, after the other two."),
        real("shape.refinement", "shape", "Mesh", "Refinement", "", "4", 1.0, 50.0, false,
             "How many times smaller the cells at the shape are than those far away."),

        choice("solver.compressible", "fluid", "Properties", "Density is", "false",
               {{"false", "Constant"}, {"true", "That of a gas"}},
               "Constant is right for liquids, and for air below about 100 m/s. A gas can be "
               "squeezed, which it needs for shocks and supersonic flow (Mach 1 and more). All pressures are then "
               "absolute, so the air around us has 101325 Pa."),
        positive("gas.constant", "fluid", "Gas", "Gas constant", "J/(kg·K)", "287.05",
                 "Of this gas: 8314 over its molar mass in g/mol. Air has 287."),
        real("gas.gamma", "fluid", "Gas", "Ratio of heats", "", "1.4", 1.0, 2.0, true,
             "Specific heat at constant pressure over that at constant volume. Air has 1.4."),
        real("gas.viscosity", "fluid", "Gas", "Dynamic viscosity", "Pa·s", "1.789e-5", 0.0,
             UNBOUNDED, false, "Zero means that the gas slips along walls."),
        positive("gas.prandtl", "fluid", "Gas", "Prandtl number", "", "0.72",
                 "Viscosity over how well heat is conducted. Air has 0.72."),
        positive("solver.rho", "fluid", "Properties", "Density", "kg/m³", "1", "Fluid density."),
        real("solver.nu", "fluid", "Properties", "Kinematic viscosity", "m²/s", "0.01", 0.0,
             UNBOUNDED, false, "Viscosity divided by density. Zero means inviscid."),
        real("rotor.speed", "rotor", "Rotation", "Speed", "rad/s", "0", -UNBOUNDED, UNBOUNDED, false,
             "Counter-clockwise; negative the other way round. 0 for no rotor. The mesh stands still, "
             "and the flow is that at one position of the rotor (frozen rotor)."),
        real("rotor.x", "rotor", "Zone", "Centre x", "m", "0", -UNBOUNDED, UNBOUNDED, false,
             "The axis, in the coordinates of the mesh file or drawing."),
        real("rotor.y", "rotor", "Zone", "Centre y", "m", "0", -UNBOUNDED, UNBOUNDED, false,
             "The axis, in the coordinates of the mesh file or drawing."),
        positive("rotor.radius", "rotor", "Zone", "Radius", "m", "1",
                 "Everything within this circle turns, also its walls. It should lie between the "
                 "blades and the housing."),
        real("rotor.inner_radius", "rotor", "Zone", "Inner radius", "m", "0", 0.0, UNBOUNDED, false,
             "What lies within this circle stands still, such as the inlet of a fan."),
        positive("rotor.cell", "rotor", "Mesh", "Cell size", "m", "",
                 "Length of the sides of the triangles in the zone of the rotor."),
        derived("=mu", "fluid", "Properties", "Dynamic viscosity", "Pa·s",
                "Density times kinematic viscosity."),
        derived("=re", "fluid", "Flow", "Reynolds number", "",
                "Largest boundary speed times the height of the domain, or of the shape if there "
                "is one, over kinematic viscosity."),
        choice("solver.turbulence", "turbulence", "Turbulence", "Model", "laminar",
               {{"laminar", "None, laminar"}, {"SA", "Spalart-Allmaras"}, {"SST", "k-omega SST"},
                {"KE", "k-epsilon"}},
               "For steady flow at high Reynolds numbers. It needs thin cells at the walls and "
               "does not work together with heat."),
        real("turbulence.inlet_ratio", "turbulence", "Turbulence", "At inlets", "", "3", 0.0, UNBOUNDED,
             false, "How turbulent the incoming flow is: with Spalart-Allmaras its variable over "
             "kinematic viscosity, with the other models the eddy viscosity over kinematic viscosity."),
        positive("turbulence.intensity", "turbulence", "Turbulence", "Intensity", "", "0.01",
                 "Speed fluctuations of the incoming flow over its speed; 0.01 is 1 %."),
        real("turbulence.hydraulic_diameter", "turbulence", "Turbulence", "Inlet diameter", "m",
             "0", 0.0, UNBOUNDED, false,
             "Of a pipe the flow comes out of. The eddies are 7 % of it in size. With 0 the "
             "viscosity at the inlets says how large they are."),
        choice("turbulence.wall_treatment", "turbulence", "Turbulence", "At walls",
               "wall_functions",
               {{"wall_functions", "Wall functions"}, {"two_layer", "Resolved, two layers"}},
               "Wall functions need a first cell with a y+ from 30 to 300. The other choice needs "
               "thin cells, with a y+ of about 1. The status bar shows the largest y+."),

        choice("heat.enabled", "heat", "Heat", "Temperature", "false",
               {{"false", "Off"}, {"true", "On"}},
               "Solves for the temperature. Warm fluid is lighter and rises."),
        positive("heat.conductivity", "heat", "Fluid", "Conductivity", "W/(m·K)", "0.01",
                 "Thermal conductivity. Air has about 0.026."),
        positive("heat.specific_heat", "heat", "Fluid", "Specific heat", "J/(kg·K)", "1",
                 "Heat needed to warm 1 kg by 1 K at constant pressure. Air has about 1006."),
        real("heat.expansion", "heat", "Fluid", "Thermal expansion", "1/K", "0.0034", -UNBOUNDED,
             UNBOUNDED, false,
             "Relative change of volume per kelvin. For a gas, 1 over the temperature in K."),
        derived("=pr", "heat", "Fluid", "Prandtl number", "",
                "Kinematic viscosity over thermal diffusivity. Air has about 0.71."),
        real("heat.reference_temperature", "heat", "Buoyancy", "Reference temperature", "K",
             "293.15", -UNBOUNDED, UNBOUNDED, false,
             "Temperature at the start, and the one at which the fluid neither rises nor sinks."),
        real("heat.gravity_x", "heat", "Buoyancy", "Gravity x", "m/s²", "0", -UNBOUNDED,
             UNBOUNDED, false, "Acceleration of gravity to the right."),
        real("heat.gravity_y", "heat", "Buoyancy", "Gravity y", "m/s²", "-9.81", -UNBOUNDED,
             UNBOUNDED, false, "Acceleration of gravity upwards, so it is normally negative."),
        real("heat.gravity_z", "heat", "Buoyancy", "Gravity z", "m/s²", "0", -UNBOUNDED,
             UNBOUNDED, false, "Acceleration of gravity to the front."),
        derived("=ra", "heat", "Buoyancy", "Rayleigh number", "",
                "Strength of buoyancy against viscosity and conduction, from the largest "
                "temperature difference and the height of the domain, or of the shape if there is "
                "one."),
    };
    addThermal(rows, "shape", "shape", true);
    rows.push_back(positive("solid.conductivity", "shape", "Heat", "Conductivity", "W/(m·K)", "1",
                            "Thermal conductivity of the solid. Steel has about 50, wood 0.15."));
    rows.push_back(positive("solid.density", "shape", "Heat", "Density", "kg/m³", "1",
                            "Density of the solid. It only matters in a time-accurate run."));
    rows.push_back(positive("solid.specific_heat", "shape", "Heat", "Specific heat", "J/(kg·K)",
                            "1", "Of the solid. It only matters in a time-accurate run."));
    rows.push_back(real("solid.heat_source", "shape", "Heat", "Heat source", "W/m³", "0",
                        -UNBOUNDED, UNBOUNDED, false,
                        "Heat made inside the solid, for example by a chip."));

    for (const char* side : {"top", "left", "right", "bottom", "back", "front"})
        addSide(rows, side, side);

    const std::vector<Setting> solution{
        choice("solver.convection_scheme", "schemes", "Convection", "Velocity", "upwind",
               {{"upwind", "Upwind"}, {"van_leer", "Van Leer"}, {"central", "Central"},
                {"linear_upwind", "Linear upwind"}},
               "Upwind is robust but smears the flow. Van Leer is second order and bounded. "
               "Central can diverge on coarse meshes. With a shape or heat, use Upwind or Linear upwind "
               "(second order)."),
        integer("solver.pressure_corrections_per_step", "schemes", "Coupling",
                "Pressure corrections", "", "1", 1, 100,
                "Pressure-correction passes in each SIMPLE step."),

        real("solver.alpha_u", "relaxation", "Factors", "Velocity", "", "0.7", 0.0, 1.0, true,
             "Lower is steadier, higher is faster."),
        real("solver.alpha_p", "relaxation", "Factors", "Pressure", "", "0.3", 0.0, 1.0, true,
             "Lower is steadier, higher is faster."),
        real("turbulence.alpha", "relaxation", "Factors", "Turbulence", "", "0.7", 0.0, 1.0, true,
             "Lower is steadier, higher is faster."),
        real("solver.alpha_t", "relaxation", "Factors", "Temperature", "", "1", 0.0, 1.0, true,
             "Lower is steadier, higher is faster."),

        choice("solver.time_scheme", "timestep", "Step", "Run", "steady",
               {{"steady", "Steady"}, {"bdf2", "Time-accurate"}},
               "A steady run goes straight to the final flow. A time-accurate run follows it in "
               "time, for example vortex shedding."),
        positive("solver.cfl", "timestep", "Step", "Courant number", "", "100",
                 "How far sound travels in a step, counted in cells. Larger is faster, smaller is "
                 "steadier. With Linear upwind around 50, with Upwind up to 300."),
        positive("solver.dt", "timestep", "Step", "Time step", "s", "0.01",
                 "Largest time step. The CFL limits can shorten it."),
        positive("solver.max_cfl_conv", "timestep", "Limits", "Convective CFL", "", "0.5",
                 "Shortens the step when the flow crosses cells quickly."),
        positive("solver.max_cfl_diff", "timestep", "Limits", "Diffusive CFL", "", "0.5",
                 "Shortens the step when viscosity is large for the cell size."),

        positive("solver.tolerance", "stopping", "Limits", "Velocity residual below", "", "1e-6",
                 "Relative change of velocity in one step."),
        positive("solver.tolerance_continuity", "stopping", "Limits", "Continuity residual below",
                 "", "1e-4", "Mass imbalance relative to the first five steps."),
        integer("solver.max_iter", "stopping", "Limits", "Most steps", "steps", "1000", 1,
                MAX_STEPS, "The run stops here even if the residuals are still high."),

        choice("output.vtk_format", "export", "Files", "VTK format", "ascii",
               {{"ascii", "ASCII"}, {"binary", "Binary"}},
               "Encoding of result.vtu, for Export results and for lgflow."),
        integer("output.vtk_interval", "export", "Files", "Save every", "steps", "100", 1,
                MAX_STEPS, "lgflow also writes a numbered .vtu file this often. Export results writes "
                "only the final fields."),
        text("output.dir", "export", "Files", "Folder", "output",
             "Where lgflow writes, and the folder Export results offers first."),
    };
    rows.insert(rows.end(), solution.begin(), solution.end());

    // View state of the section plot. The position default is the middle of the domain.
    rows.push_back(view(choice("section.axis", "section", "Line", "Direction", "vertical",
                               {{"vertical", "Vertical"}, {"horizontal", "Horizontal"}},
                               "A vertical line plots over y, a horizontal one over x.")));
    rows.push_back(view(real("section.position", "section", "Line", "At x", "m", "",
                             -UNBOUNDED, UNBOUNDED, false,
                             "Drag the line in the flow view, or use the arrow keys there.")));
    rows.push_back(view(choice("section.quantity", "section", "Line", "Plot", "velocity",
                               {{"velocity", "Velocity"}, {"along", "Velocity along it"},
                                {"speed", "Speed"},
                                {"pressure", "Pressure"},
                                {"temperature", "Temperature"},
                                {"energy", "Turbulent energy, k"},
                                {"mach", "Mach number"},
                                {"friction", "Wall friction"}},
                               "Velocity is u on a vertical line and v on a horizontal one, "
                               "which cross the line. "
                               "Friction is that of the nearest wall along the line, positive to "
                               "the right or up. Where it changes sign the flow separates or comes "
                               "back.")));
    rows.push_back(view(real("section.speed", "section", "Line", "Divide by speed", "m/s", "0", 0.0,
                             UNBOUNDED, false,
                             "Shows numbers without units: speeds over this one, k over its square, "
                             "and pressure and friction over half the density times its square. 0 "
                             "shows the values as they are.")));
    rows.push_back(view(choice("section.reference", "section", "Compare", "Reference", "auto",
                               {{"auto", "Automatic"}, {"file", "From a file"},
                                {"none", "None"}},
                               "Automatic: Ghia et al. 1982 for the cavity at Re 100 or 1000, "
                               "plane Poiseuille flow for a channel.")));
    rows.push_back(view(text("section.file", "section", "Compare", "Points", "",
                             "Text file with two columns in the order of the plot: the value "
                             "across, then the one upwards. Lines that do not start with two "
                             "numbers are skipped. Lengths are those of the drawing or the mesh "
                             "file.")));
    for (const FieldName& field : FIELD_NAMES)
    {
        const QString prefix = QString("colours.") + field.id + ".";
        rows.push_back(view(choice(prefix + "range", "colours", field.title, "Range", "auto",
                                   {{"auto", "Automatic"}, {"hand", "By hand"}},
                                   "Automatic goes from the lowest to the highest value of each "
                                   "result. By hand stays the same, to compare runs. What lies "
                                   "outside has the colour at the end.")));
        rows.push_back(view(real(prefix + "low", "colours", field.title, "Lowest", field.unit, "0",
                                 -UNBOUNDED, UNBOUNDED, false, "Value at the lower end.")));
        rows.push_back(view(real(prefix + "high", "colours", field.title, "Highest", field.unit, "1",
                                 -UNBOUNDED, UNBOUNDED, false, "Value at the upper end.")));
    }
    for (int k = 1; k <= Sheet::MAX_COUNT; ++k)
    {
        const QString prefix = QString("sheet.%1.").arg(k), object = QString("sheet:%1").arg(k);
        rows.push_back(text(prefix + "file", object, "Surface", "Shape", "",
                            "A drawing (.draw) or a sketch (.sketch) of the surface as seen from "
                            "straight ahead. Clear it to remove the surface."));
        rows.push_back(text(prefix + "name", object, "Surface", "Name", QString("sheet%1").arg(k),
                            "Its side in the list of boundaries, where you choose whether it is a "
                            "wall or a fan."));
        rows.push_back(choice(prefix + "plane", object, "Position", "Drawn in", "xy",
                              {{"xy", "x and y"}, {"xz", "x and z"}, {"yz", "y and z"}},
                              "The directions in the domain in which the two axes of the drawing "
                              "point, before it is turned."));
        for (const char* axis : {"x", "y", "z"})
            rows.push_back(real(prefix + axis, object, "Position", QString("Origin ") + axis, "m",
                                "0", -UNBOUNDED, UNBOUNDED, false,
                                "Where the origin of the drawing goes."));
        for (const auto& [name, label, hint] :
             {std::tuple{"angle_x", "Angle about x", "Before the other two."},
              std::tuple{"angle_y", "Angle about y", "After the one about x."},
              std::tuple{"angle", "Angle about z", "After the other two."}})
            rows.push_back(real(prefix + name, object, "Position", label, "°", "0", -360.0, 360.0,
                                false, QString("Turns it around the origin of the drawing. ") + hint));
        rows.push_back(positive(prefix + "cell", object, "Mesh", "Cell size", "m", "",
                                "Size of the cells on it. Away from it they grow back to the normal "
                                "size."));
    }
    for (int k = 1; k <= FineRegion::MAX_COUNT; ++k)
    {
        const QString prefix = QString("mesh.region.%1.").arg(k), title = QString("Fine region %1").arg(k);
        rows.push_back(choice(prefix + "shape", "mesh", title, "Shape", "none",
                              {{"none", "None"}, {"box", "Box"}, {"circle", "Circle"},
                               {"sphere", "Sphere"}},
                              "Smaller cells in a part of the domain, for example behind a body. Around it "
                              "the cells grow back to the normal size."));
        for (const auto& [name, label] : {std::pair{"x", "Centre x"}, std::pair{"y", "Centre y"},
                                          std::pair{"z", "Centre z"}})
            rows.push_back(real(prefix + name, "mesh", title, label, "m", "0", -UNBOUNDED, UNBOUNDED,
                                false, "In the coordinates of the drawing, in 3D from the lower left back corner."));
        for (const auto& [name, label] : {std::pair{"width", "Width"}, std::pair{"height", "Height"},
                                          std::pair{"depth", "Depth"}, std::pair{"radius", "Radius"}})
            rows.push_back(positive(prefix + name, "mesh", title, label, "m", "",
                                    "It may reach out of the domain."));
        rows.push_back(positive(prefix + "cell", "mesh", title, "Cell size", "m", "",
                                "Only a size below that of the other cells makes a difference."));
    }
    for (Setting& setting : rows)
        setting.more = setting.key == "solver.pressure_corrections_per_step"
                       || setting.key.startsWith("solver.max_cfl")
                       || setting.key == "rotor.inner_radius" || setting.key == "case.title"
                       || setting.key.startsWith("output.vtk");
    return rows;
}
}  // namespace

namespace
{
std::vector<SettingObject> buildObjects()
{
    std::vector<SettingObject> table{
        {"domain", "Geometry and mesh", "Domain", "The space filled with fluid.", "", "domain"},
        {"mesh", "Geometry and mesh", "Mesh", "The cells the flow is computed on.", "", "mesh"},
        {"shape", "Geometry and mesh", "Shape", "A solid body in the domain.", "", "shape"},
        {"fluid", "Physics", "Fluid", "Incompressible, with constant properties.", "",
         "fluid"},
        {"turbulence", "Physics", "Turbulence", "Small eddies that the mesh cannot show.", "",
         "turbulence"},
        {"rotor", "Physics", "Rotor", "A part of the flow that turns, such as the wheel of a fan.",
         "", "rotor"},
        {"heat", "Physics", "Heat", "Temperature and buoyancy.", "", "heat"},
        {"top", "Boundaries", "Top", "The upper side of the domain.", "top", "top"},
        {"left", "Boundaries", "Left", "The left side of the domain.", "left", "left"},
        {"right", "Boundaries", "Right", "The right side of the domain.", "right", "right"},
        {"bottom", "Boundaries", "Bottom", "The lower side of the domain.", "bottom", "bottom"},
        {"back", "Boundaries", "Back", "The far side, z = 0.", "back", "back"},
        {"front", "Boundaries", "Front", "The near side, z = depth.", "front", "front"},
        {"schemes", "Solution", "Accuracy", "How the equations are put on the mesh.", "",
         "schemes"},
        {"relaxation", "Solution", "Relaxation", "How much of each update is kept.", "",
         "relaxation"},
        {"timestep", "Solution", "Time", "How the solution moves on from step to step.", "",
         "timestep"},
        {"stopping", "Solution", "When to stop", "The run ends at whichever comes first.", "",
         "stopping"},
        {"section", "Results", "Section line", "Drag the line in the flow view to move it.", "",
         "section"},
        {"colours", "Results", "Colours", "The scale of the quantity shown. Each has its own.", "",
         "colours"},
        {"export", "Results", "Export and report", "Files with the results. lgflow writes them when a run ends; here, use the buttons.", "",
         "table"},
    };
    std::vector<SettingObject> sheets;
    for (int k = 1; k <= Sheet::MAX_COUNT; ++k)
        sheets.push_back({QString("sheet:%1").arg(k), "Geometry and mesh", "Thin surface",
                          "A wall without thickness, such as a wing, or a fan.", "", "shape"});
    table.insert(std::ranges::find(table, "fluid", &SettingObject::id), sheets.begin(), sheets.end());
    return table;
}
}  // namespace

const std::vector<SettingObject>& SettingsTable::objects()
{
    static const std::vector<SettingObject> table = buildObjects();
    return table;
}

const std::vector<Setting>& SettingsTable::settings()
{
    static const std::vector<Setting> table = buildSettings();
    return table;
}

const SettingsTable::Patch& SettingsTable::patch(const QString& name)
{
    static std::map<QString, Patch> known;
    const auto [entry, added] = known.try_emplace(name);
    if (added)
    {
        // A patch may be called like another tree entry, for example "shape".
        const QString id     = "patch:" + name;
        entry->second.object = {id, "Boundaries", name, "A side of the mesh file.", name, "shape"};
        addSide(entry->second.settings, name, id, true);
        entry->second.settings.push_back(
            real("mesh.cell." + name, "mesh", "Along sides", name, "m", "", 0.0, UNBOUNDED, true,
                 "Size of the cells along this side. Only a size below the one above makes a "
                 "difference; away from the side the cells grow back to that."));
    }
    return entry->second;
}

const Setting* SettingsTable::find(const QString& key)
{
    for (const Setting& s : settings())
        if (s.key == key)
            return &s;
    return nullptr;
}

QString SettingsTable::validate(const Setting& setting, const QString& text)
{
    const QString value = text.trimmed();
    switch (setting.type)
    {
    case SettingType::REAL:
    {
        bool ok = false;
        const double v = value.toDouble(&ok);
        if (!ok || !std::isfinite(v))
            return "Enter a number, for example 0.5 or 1e-5.";
        if (setting.minimumExclusive && v <= setting.minimum)
        {
            return std::isfinite(setting.maximum)
                       ? QString("Must be above %1 and at most %2.")
                             .arg(setting.minimum).arg(setting.maximum)
                       : QString("Must be greater than %1.").arg(setting.minimum);
        }
        if (!setting.minimumExclusive && v < setting.minimum)
            return QString("Must be %1 or more.").arg(setting.minimum);
        if (v > setting.maximum)
            return QString("Must be at most %1.").arg(setting.maximum);
        return {};
    }
    case SettingType::INTEGER:
    {
        // The solver reads integers with a stream, which would take "1e5" as 1.
        bool ok = false;
        const int v = value.toInt(&ok);
        if (!ok)
            return "Enter a whole number.";
        if (v < setting.minimum || v > setting.maximum)
            return QString("Must be from %1 to %2.")
                .arg(static_cast<int>(setting.minimum))
                .arg(static_cast<int>(setting.maximum));
        return {};
    }
    case SettingType::CHOICE:
        for (const Choice& c : setting.choices)
            if (c.value.compare(value, Qt::CaseInsensitive) == 0)
                return {};
        return QString("\"%1\" is not supported. Pick one from the list.").arg(value);
    case SettingType::TEXT:
    case SettingType::DERIVED:
        break;
    }
    return {};
}
