#ifdef LGFLOW_HAS_VTK

#include "ui/VolumeScene.hpp"

#include "ui/OpenGLSupport.hpp"

#include <vtkActor.h>
#include <vtkCamera.h>
#include <vtkCellArray.h>
#include <vtkCutter.h>
#include <vtkDoubleArray.h>
#include <vtkLookupTable.h>
#include <vtkMatrix4x4.h>
#include <vtkNew.h>
#include <vtkOutlineSource.h>
#include <vtkOutputWindow.h>
#include <vtkPlane.h>
#include <vtkPlaneSource.h>
#include <vtkPointData.h>
#include <vtkPoints.h>
#include <vtkPolyData.h>
#include <vtkPolyDataMapper.h>
#include <vtkProperty.h>
#include <vtkRenderWindow.h>
#include <vtkRenderer.h>
#include <vtkStreamTracer.h>
#include <vtkTubeFilter.h>
#include <vtkUnsignedCharArray.h>
#include <vtkUnstructuredGrid.h>

#include <algorithm>
#include <cmath>
#include <numbers>
#include <optional>
#include <vector>

namespace
{
constexpr int    COLOURS     = 256;
constexpr int    SEEDS       = 4;       ///< Streamline starts along each axis. Even, to stay off the middle slice.
constexpr double LINE        = 0.6;     ///< Longest streamline each way, over the diagonal.
constexpr double TUBE        = 0.0022;  ///< Radius of a streamline over the diagonal.
constexpr double START_RIGHT = -30.0, START_UP = 22.0;  ///< First look at the box [degrees].
constexpr double STEEPEST    = 89.0;    ///< Straight above, left and right are not defined.

void setColour(vtkProperty& property, const QColor& colour)
{
    property.SetColor(colour.redF(), colour.greenF(), colour.blueF());
}

int vtkTypeOf(std::size_t nodes)
{
    return nodes == 4 ? VTK_TETRA : nodes == 5 ? VTK_PYRAMID : nodes == 6 ? VTK_WEDGE
                                                                          : VTK_HEXAHEDRON;
}

bool isSigned(FieldKind field)
{
    return field == FieldKind::U || field == FieldKind::V || field == FieldKind::W;
}
}  // namespace

struct VolumeScene::Parts
{
    std::array<double, 3>               size{1.0, 1.0, 1.0};
    std::shared_ptr<const VolumeResult> result;
    FieldKind                           field{FieldKind::SPEED};
    double                              low{0.0}, high{1.0};
    double                              right{START_RIGHT}, up{START_UP};

    vtkNew<vtkUnstructuredGrid> grid;
    vtkNew<vtkDoubleArray>      velocity;  // of the nodes
    vtkNew<vtkDoubleArray>      pressure;
    vtkNew<vtkDoubleArray>      temperature;  // 0 without heat
    vtkNew<vtkDoubleArray>      eddy;         // 0 in laminar flow
    vtkNew<vtkDoubleArray>      values;    // the field on show

    vtkNew<vtkLookupTable>    colours;
    vtkNew<vtkOutlineSource>  box;
    vtkNew<vtkPolyDataMapper> boxMapper;
    vtkNew<vtkActor>          boxActor;
    vtkNew<vtkPlane>          plane;
    vtkNew<vtkCutter>         cutter;
    vtkNew<vtkPolyDataMapper> sliceMapper;
    vtkNew<vtkActor>          sliceActor;
    vtkNew<vtkPolyData>       seeds;
    vtkNew<vtkStreamTracer>   tracer;
    vtkNew<vtkTubeFilter>     tubes;
    vtkNew<vtkPolyDataMapper> streamMapper;
    vtkNew<vtkActor>          streamActor;
    vtkNew<vtkPlaneSource>    side;
    vtkNew<vtkPolyDataMapper> sideMapper;
    vtkNew<vtkActor>          sideActor;
    vtkNew<vtkRenderer>       renderer;
    vtkNew<vtkRenderWindow>   window;
    bool                      streamlines{true};
    std::optional<bool>       supported;  ///< The graphics driver is good enough.

    [[nodiscard]] double diagonal() const { return std::hypot(size[0], size[1], size[2]); }

    void loadMesh(const VolumeMesh& mesh);
    void loadFields();
    void loadValues();
    void placeSeeds();
    void placeCamera();
};

void VolumeScene::Parts::loadMesh(const VolumeMesh& mesh)
{
    vtkNew<vtkPoints> points;
    points->SetDataTypeToDouble();
    points->SetNumberOfPoints(mesh.numNodes());
    for (int n = 0; n < mesh.numNodes(); ++n)
        points->SetPoint(n, mesh.position(NodeId{n}).data());
    grid->Initialize();
    grid->SetPoints(points);
    grid->Allocate(mesh.numCells());
    std::vector<vtkIdType> nodes;
    for (int c = 0; c < mesh.numCells(); ++c)
    {
        nodes.clear();
        for (const NodeId node : mesh.cell(CellId{c}).nodes)
            nodes.push_back(toInt(node));
        grid->InsertNextCell(vtkTypeOf(nodes.size()), static_cast<vtkIdType>(nodes.size()),
                             nodes.data());
    }
    grid->GetPointData()->SetVectors(velocity);
    grid->GetPointData()->SetScalars(values);
}

/// Values at the nodes: the mean of the cells around each.
void VolumeScene::Parts::loadFields()
{
    const VolumeMesh& mesh  = *result->mesh;
    const auto        nodes = static_cast<std::size_t>(mesh.numNodes());
    constexpr std::size_t VALUES = 6;
    std::vector<int>    count(nodes, 0);
    std::vector<double> sums(VALUES * nodes, 0.0);
    for (int c = 0; c < mesh.numCells(); ++c)
    {
        const auto cell = static_cast<std::size_t>(c);
        for (const NodeId node : mesh.cell(CellId{c}).nodes)
        {
            const auto n = static_cast<std::size_t>(toInt(node));
            ++count[n];
            for (std::size_t axis = 0; axis < 3; ++axis)
                sums[VALUES * n + axis] += result->velocity[axis][cell];
            sums[VALUES * n + 3] += result->pressure[cell];
            if (!result->temperature.empty())
                sums[VALUES * n + 4] += result->temperature[cell];
            if (!result->eddy.empty())
                sums[VALUES * n + 5] += result->eddy[cell];
        }
    }
    velocity->SetNumberOfTuples(mesh.numNodes());
    pressure->SetNumberOfTuples(mesh.numNodes());
    temperature->SetNumberOfTuples(mesh.numNodes());
    eddy->SetNumberOfTuples(mesh.numNodes());
    for (std::size_t n = 0; n < nodes; ++n)
    {
        const double share = 1.0 / std::max(count[n], 1);
        const auto   id    = static_cast<vtkIdType>(n);
        velocity->SetTuple3(id, sums[VALUES * n] * share, sums[VALUES * n + 1] * share,
                            sums[VALUES * n + 2] * share);
        pressure->SetValue(id, sums[VALUES * n + 3] * share);
        temperature->SetValue(id, sums[VALUES * n + 4] * share);
        eddy->SetValue(id, sums[VALUES * n + 5] * share);
    }
    velocity->Modified();
    grid->Modified();
}

void VolumeScene::Parts::loadValues()
{
    const vtkIdType nodes = velocity->GetNumberOfTuples();
    values->SetNumberOfTuples(nodes);
    for (vtkIdType n = 0; n < nodes; ++n)
    {
        std::array<double, 3> v{};
        velocity->GetTuple(n, v.data());
        values->SetValue(n, field == FieldKind::U                ? v[0]
                            : field == FieldKind::V              ? v[1]
                            : field == FieldKind::W              ? v[2]
                            : field == FieldKind::PRESSURE       ? pressure->GetValue(n)
                            : field == FieldKind::TEMPERATURE    ? temperature->GetValue(n)
                            : field == FieldKind::EDDY_VISCOSITY ? eddy->GetValue(n)
                                                                 : std::hypot(v[0], v[1], v[2]));
    }
    values->Modified();
    grid->Modified();
    std::array<double, 2> found{0.0, 1.0};
    if (nodes > 0)
        values->GetRange(found.data());
    low  = field == FieldKind::SPEED || field == FieldKind::EDDY_VISCOSITY ? 0.0 : found[0];
    high = found[1];
    if (isSigned(field))  // pale is zero
    {
        high = std::max(std::abs(low), std::abs(high));
        low  = -high;
    }
    if (!(high > low))
        high = low + 1.0;
}

void VolumeScene::Parts::placeSeeds()
{
    vtkNew<vtkPoints> points;
    const auto at = [](int k, double length) { return length * (k + 0.5) / SEEDS; };
    for (int i = 0; i < SEEDS; ++i)
        for (int j = 0; j < SEEDS; ++j)
            for (int k = 0; k < SEEDS; ++k)
                points->InsertNextPoint(at(i, size[0]), at(j, size[1]), at(k, size[2]));
    seeds->SetPoints(points);
    tracer->SetMaximumPropagation(LINE * diagonal());
    tubes->SetRadius(TUBE * diagonal());
}

void VolumeScene::Parts::placeCamera()
{
    vtkCamera*   camera = renderer->GetActiveCamera();
    const double angle  = right * std::numbers::pi / 180.0;
    const double height = up * std::numbers::pi / 180.0;
    std::array<double, 3> centre{};
    camera->GetFocalPoint(centre.data());
    const double distance = camera->GetDistance();
    camera->SetPosition(centre[0] + distance * std::cos(height) * std::sin(angle),
                        centre[1] + distance * std::sin(height),
                        centre[2] + distance * std::cos(height) * std::cos(angle));
    camera->SetViewUp(0.0, 1.0, 0.0);
}

VolumeScene::VolumeScene() : m_parts(std::make_unique<Parts>())
{
    Parts& p = *m_parts;
    p.colours->SetNumberOfTableValues(COLOURS);
    p.velocity->SetName("velocity");
    p.velocity->SetNumberOfComponents(3);  // before the mesh takes it as its vectors
    p.values->SetName("values");

    p.boxMapper->SetInputConnection(p.box->GetOutputPort());
    p.boxActor->SetMapper(p.boxMapper);
    p.boxActor->GetProperty()->LightingOff();

    p.cutter->SetInputData(p.grid);
    p.cutter->SetCutFunction(p.plane);
    p.cutter->GenerateTrianglesOff();  // the edges on show are those of the cells
    p.sliceMapper->SetInputConnection(p.cutter->GetOutputPort());
    p.sliceMapper->SetLookupTable(p.colours);
    p.sliceMapper->InterpolateScalarsBeforeMappingOn();
    p.sliceActor->SetMapper(p.sliceMapper);
    p.sliceActor->GetProperty()->LightingOff();

    p.tracer->SetInputData(p.grid);
    p.tracer->SetSourceData(p.seeds);
    p.tracer->SetIntegratorTypeToRungeKutta45();
    p.tracer->SetIntegrationDirectionToBoth();
    p.tracer->SetMaximumNumberOfSteps(1000);
    p.tracer->SetComputeVorticity(false);
    p.tubes->SetInputConnection(p.tracer->GetOutputPort());
    p.tubes->SetNumberOfSides(8);
    p.streamMapper->SetInputConnection(p.tubes->GetOutputPort());
    p.streamMapper->SetLookupTable(p.colours);
    p.streamActor->SetMapper(p.streamMapper);
    p.streamActor->GetProperty()->SetAmbient(0.4);  // keeps the colours close to the bar
    p.streamActor->GetProperty()->SetDiffuse(0.7);

    p.sideMapper->SetInputConnection(p.side->GetOutputPort());
    p.sideActor->SetMapper(p.sideMapper);
    p.sideActor->GetProperty()->LightingOff();
    p.sideActor->GetProperty()->SetOpacity(0.2);
    p.sideActor->VisibilityOff();

    for (vtkActor* actor : {p.boxActor.Get(), p.sliceActor.Get(), p.streamActor.Get(),
                            p.sideActor.Get()})
        p.renderer->AddActor(actor);
    // VTK would otherwise open a window of its own for its messages.
    vtkOutputWindow::GetInstance()->SetDisplayModeToNever();
    p.window->SetOffScreenRendering(1);
    p.window->SetShowWindow(false);
    p.window->SetMultiSamples(4);
    p.window->AddRenderer(p.renderer);
    p.box->SetBounds(0.0, 1.0, 0.0, 1.0, 0.0, 1.0);
    p.placeSeeds();
    resetView();
}

VolumeScene::~VolumeScene() = default;

bool VolumeScene::isAvailable() { return true; }

void VolumeScene::setBox(const std::array<double, 3>& size)
{
    Parts& p = *m_parts;
    if (std::equal(size.begin(), size.end(), p.size.begin(),
                   [](double a, double b) { return std::abs(a - b) <= 1e-12 * std::abs(b); }))
        return;
    p.size = size;
    p.box->SetBounds(0.0, size[0], 0.0, size[1], 0.0, size[2]);
    p.placeSeeds();
    resetView();
}

void VolumeScene::setResult(std::shared_ptr<const VolumeResult> result)
{
    Parts& p = *m_parts;
    const bool newMesh = result && (!p.result || p.result->mesh != result->mesh);
    p.result = std::move(result);
    if (!p.result)
        return;
    if (newMesh)
        p.loadMesh(*p.result->mesh);
    p.loadFields();
    p.loadValues();
}

void VolumeScene::setField(FieldKind field)
{
    m_parts->field = field;
    if (m_parts->result)
        m_parts->loadValues();
}

void VolumeScene::setSlice(int axis, double position)
{
    // Exactly between two layers of cells the cut would be drawn twice.
    const double length = m_parts->size[static_cast<std::size_t>(axis)];
    std::array<double, 3> normal{}, origin{};
    normal[static_cast<std::size_t>(axis)] = 1.0;
    origin[static_cast<std::size_t>(axis)] =
        std::clamp(position + 1e-6 * length, 1e-6 * length, (1.0 - 1e-6) * length);
    m_parts->plane->SetNormal(normal.data());
    m_parts->plane->SetOrigin(origin.data());
}

void VolumeScene::setStreamlines(bool on) { m_parts->streamlines = on; }

void VolumeScene::setMesh(bool on) { m_parts->sliceActor->GetProperty()->SetEdgeVisibility(on); }

void VolumeScene::setSide(const QString& side)
{
    Parts& p = *m_parts;
    const auto [x, y, z] = p.size;
    const auto place = [&p](double ox, double oy, double oz, double ax, double ay, double az,
                            double bx, double by, double bz) {
        p.side->SetOrigin(ox, oy, oz);
        p.side->SetPoint1(ax, ay, az);
        p.side->SetPoint2(bx, by, bz);
    };
    p.sideActor->SetVisibility(true);
    if (side == "left")
        place(0, 0, 0, 0, y, 0, 0, 0, z);
    else if (side == "right")
        place(x, 0, 0, x, y, 0, x, 0, z);
    else if (side == "bottom")
        place(0, 0, 0, x, 0, 0, 0, 0, z);
    else if (side == "top")
        place(0, y, 0, x, y, 0, 0, y, z);
    else if (side == "back")
        place(0, 0, 0, x, 0, 0, 0, y, 0);
    else if (side == "front")
        place(0, 0, z, x, 0, z, 0, y, z);
    else
        p.sideActor->SetVisibility(false);
}

std::pair<double, double> VolumeScene::range() const { return {m_parts->low, m_parts->high}; }

void VolumeScene::turn(double right, double up)
{
    m_parts->right = std::remainder(m_parts->right + right, 360.0);
    m_parts->up    = std::clamp(m_parts->up + up, -STEEPEST, STEEPEST);
    m_parts->placeCamera();
}

void VolumeScene::move(const QPointF& by)
{
    vtkCamera*   camera = m_parts->renderer->GetActiveCamera();
    const double height = 2.0 * camera->GetDistance()
                          * std::tan(camera->GetViewAngle() * std::numbers::pi / 360.0);
    vtkMatrix4x4* view = camera->GetViewTransformMatrix();
    std::array<double, 3> focus{}, position{};
    camera->GetFocalPoint(focus.data());
    camera->GetPosition(position.data());
    for (int k = 0; k < 3; ++k)
    {
        const double shift = height * (by.x() * view->GetElement(0, k)
                                       + by.y() * view->GetElement(1, k));
        focus[static_cast<std::size_t>(k)] -= shift;
        position[static_cast<std::size_t>(k)] -= shift;
    }
    camera->SetFocalPoint(focus.data());
    camera->SetPosition(position.data());
}

void VolumeScene::zoom(double factor)
{
    const double far     = 20.0 * m_parts->diagonal();
    vtkCamera*   camera  = m_parts->renderer->GetActiveCamera();
    const double nearest = 0.05 * m_parts->diagonal();
    camera->Dolly(camera->GetDistance()
                  / std::clamp(camera->GetDistance() / factor, nearest, far));
}

void VolumeScene::resetView()
{
    Parts& p = *m_parts;
    vtkCamera* camera = p.renderer->GetActiveCamera();
    camera->SetFocalPoint(0.5 * p.size[0], 0.5 * p.size[1], 0.5 * p.size[2]);
    p.right = START_RIGHT;
    p.up    = START_UP;
    camera->SetPosition(0.5 * p.size[0], 0.5 * p.size[1],
                        0.5 * p.size[2]
                            + 0.55 * p.diagonal()
                                  / std::sin(camera->GetViewAngle() * std::numbers::pi / 360.0));
    p.placeCamera();
}

std::array<QPointF, 3> VolumeScene::axes() const
{
    vtkMatrix4x4* view = m_parts->renderer->GetActiveCamera()->GetViewTransformMatrix();
    std::array<QPointF, 3> result;
    for (int k = 0; k < 3; ++k)
        result[static_cast<std::size_t>(k)] = {view->GetElement(0, k), view->GetElement(1, k)};
    return result;
}

QImage VolumeScene::render(const QSize& pixels, const Theme& theme)
{
    if (pixels.isEmpty())
        return {};
    Parts& p = *m_parts;
    for (int k = 0; k < COLOURS; ++k)
    {
        const QColor c = QColor::fromRgb(
            mapColour(theme.palette, isSigned(p.field), static_cast<double>(k) / (COLOURS - 1)));
        p.colours->SetTableValue(k, c.redF(), c.greenF(), c.blueF());
    }
    p.sliceMapper->SetScalarRange(p.low, p.high);
    p.streamMapper->SetScalarRange(p.low, p.high);
    p.sliceActor->SetVisibility(p.result != nullptr);
    p.streamActor->SetVisibility(p.result != nullptr && p.streamlines);
    setColour(*p.boxActor->GetProperty(), theme.ink2);
    setColour(*p.sideActor->GetProperty(), theme.dye);
    p.sliceActor->GetProperty()->SetEdgeColor(theme.ink.redF(), theme.ink.greenF(),
                                              theme.ink.blueF());
    p.renderer->SetBackground(theme.field.redF(), theme.field.greenF(), theme.field.blueF());

    if (!p.supported)
        p.supported = hasModernOpenGL() && p.window->SupportsOpenGL() != 0;
    if (!*p.supported)
        return {};
    p.window->SetSize(pixels.width(), pixels.height());
    p.renderer->ResetCameraClippingRange();
    p.window->Render();
    vtkNew<vtkUnsignedCharArray> data;
    p.window->GetPixelData(0, 0, pixels.width() - 1, pixels.height() - 1, 0, data);
    if (data->GetNumberOfValues() < 3LL * pixels.width() * pixels.height())
        return {};
    // OpenGL starts at the bottom row.
    return QImage(data->GetPointer(0), pixels.width(), pixels.height(), 3LL * pixels.width(),
                  QImage::Format_RGB888)
        .mirrored();
}

#endif
