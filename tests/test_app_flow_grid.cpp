#include "core/FlowGrid.hpp"
#include "core/Palette.hpp"

#include <gtest/gtest.h>

namespace
{
/// Uniform flow (u, v) on a 2 m by 1 m domain, every side an inlet of that velocity.
FlowSnapshot uniform(double u, double v)
{
    FlowSnapshot s;
    s.nx = 8;
    s.ny = 5;
    s.lx = 2.0;
    s.ly = 1.0;
    s.u.assign(40, u);
    s.v.assign(40, v);
    s.p.assign(40, 3.0);
    for (SideCondition& c : s.boundaries)
        c = {BoundaryType::INLET, u, v};
    return s;
}
}  // namespace

TEST(Palette, MapColour_Ends_AreTheFirstAndLastStops)
{
    EXPECT_EQ(mapColour(PaletteId::COOL, false, 0.0), qRgb(0x0d, 0x1b, 0x3e));
    EXPECT_EQ(mapColour(PaletteId::COOL, false, 1.0), qRgb(0xfb, 0xf6, 0xcf));
    EXPECT_EQ(mapColour(PaletteId::WARM, true, 0.5), qRgb(0xf1, 0xf0, 0xec));
    EXPECT_EQ(mapColour(PaletteId::WARM, false, -3.0), mapColour(PaletteId::WARM, false, 0.0));
    EXPECT_EQ(mapColour(PaletteId::WARM, false, 7.0), mapColour(PaletteId::WARM, false, 1.0));
}

TEST(ViewTransform, Fit_WideArea_KeepsAspectAndPointsYUp)
{
    const ViewTransform view(QRectF(10, 20, 800, 200), 4.0, 2.0);
    EXPECT_NEAR(view.rect().width(), 400.0, 1e-9);
    EXPECT_NEAR(view.rect().height(), 200.0, 1e-9);
    EXPECT_NEAR(view.rect().center().x(), 410.0, 1e-9);
    const QPointF origin = view.toPixel({0.0, 0.0});
    EXPECT_NEAR(origin.y(), view.rect().bottom(), 1e-9);
    const QPointF back = view.toPhysical(view.toPixel({1.5, 0.25}));
    EXPECT_NEAR(back.x(), 1.5, 1e-9);
    EXPECT_NEAR(back.y(), 0.25, 1e-9);
}

TEST(FlowGrid, Sample_BoundariesAndInterior_FollowTheData)
{
    FlowSnapshot s = uniform(0.0, 0.0);
    s.boundaries[static_cast<std::size_t>(Side::TOP)] = {BoundaryType::WALL, 1.0, 0.0};
    const FlowGrid grid(s);
    EXPECT_NEAR(grid.sample(FieldKind::U, 1.0, 1.0), 1.0, 1e-12);
    EXPECT_NEAR(grid.sample(FieldKind::U, 1.0, 0.9), 0.0, 1e-12);  // first cell centre
    EXPECT_NEAR(grid.sample(FieldKind::U, 1.0, 0.95), 0.5, 1e-12);
    EXPECT_NEAR(grid.sample(FieldKind::PRESSURE, 9.0, 9.0), 3.0, 1e-12);
}

TEST(StreamFunction, Solve_UniformFlow_IsLinearInXAndY)
{
    const FlowGrid grid(uniform(1.0, 0.5));
    StreamFunction stream;
    const std::vector<double> psi = stream.solve(grid);
    ASSERT_EQ(psi.size(), 9u * 6u);
    for (int i = 0; i <= 8; ++i)
        for (int j = 0; j <= 5; ++j)
            EXPECT_NEAR(psi[static_cast<std::size_t>(i * 6 + j)], j * 0.2 - 0.5 * i * 0.25, 1e-12);

    // The contour through the origin is the line y = x / 2.
    for (const QLineF& line : contourLines(psi, 8, 5, 2.0, 1.0, 1e-9))
        EXPECT_NEAR(line.p1().y(), 0.5 * line.p1().x(), 1e-6);
}

TEST(StreamFunction, Solve_StagnationFlow_MatchesXTimesY)
{
    // u = x, v = -y is divergence free with psi = x y.
    FlowSnapshot s = uniform(0.0, 0.0);
    for (int i = 0; i < 8; ++i)
        for (int j = 0; j < 5; ++j)
        {
            s.u[static_cast<std::size_t>(i * 5 + j)] = (i + 0.5) * 0.25;
            s.v[static_cast<std::size_t>(i * 5 + j)] = -(j + 0.5) * 0.2;
        }
    for (SideCondition& c : s.boundaries)
        c = {BoundaryType::OUTLET, 0.0, 0.0};
    s.boundaries[static_cast<std::size_t>(Side::LEFT)]   = {BoundaryType::WALL, 0.0, 0.0};
    s.boundaries[static_cast<std::size_t>(Side::BOTTOM)] = {BoundaryType::WALL, 0.0, 0.0};
    StreamFunction stream;
    const std::vector<double> psi = stream.solve(FlowGrid(s));
    // Zero-gradient outlet faces repeat the last cell centre, so allow that offset.
    EXPECT_NEAR(psi[static_cast<std::size_t>(4 * 6 + 2)], 1.0 * 0.4, 0.05);
    EXPECT_NEAR(psi[0], 0.0, 0.0);
}

TEST(StreamLevels, Levels_ClosedAndThroughFlow_StayInsideTheRange)
{
    EXPECT_TRUE(streamLevels({0.0, 0.0}, false).empty());
    for (const double level : streamLevels({-0.1, 0.0, 1e-9}, false))
    {
        EXPECT_GT(level, -0.1);
        EXPECT_LT(level, 0.0);
    }
    EXPECT_EQ(streamLevels({0.0, 1.0}, true).size(), 12u);
}

TEST(FlowGrid, Vorticity_CouetteFlow_IsMinusTheShearRate)
{
    // u = y between a floor at rest and a lid at 1 m/s.
    FlowSnapshot s;
    s.nx = 4;
    s.ny = 4;
    for (int i = 0; i < 4; ++i)
        for (int j = 0; j < 4; ++j)
        {
            s.u.push_back((j + 0.5) / 4.0);
            s.v.push_back(0.0);
            s.p.push_back(0.0);
        }
    s.boundaries[static_cast<std::size_t>(Side::BOTTOM)] = {BoundaryType::WALL, 0.0, 0.0};
    s.boundaries[static_cast<std::size_t>(Side::TOP)]    = {BoundaryType::WALL, 1.0, 0.0};

    const FlowGrid grid(s);
    for (const double y : {0.0, 0.125, 0.5, 0.875, 1.0})
        EXPECT_NEAR(grid.sample(FieldKind::VORTICITY, 0.4, y), -1.0, 1e-12) << y;
    EXPECT_NEAR(grid.range(FieldKind::VORTICITY).first, -1.0, 1e-12);
    EXPECT_NEAR(grid.raster(FieldKind::VORTICITY, 3, 3)[4], -1.0, 1e-12);
    // One pixel of a part is a sample in its middle.
    EXPECT_NEAR(grid.raster(FieldKind::SPEED, 1, 1, QRectF(0.2, 0.6, 0.1, 0.2))[0],
                grid.sample(FieldKind::SPEED, 0.25, 0.7), 1e-12);
}

TEST(FlowGrid, TimesRadius_UniformFlow_HasTheStreamFunctionOfStokes)
{
    FlowSnapshot s;
    s.nx = 8;
    s.ny = 8;
    s.u.assign(64, 1.0);
    s.v.assign(64, 0.0);
    s.p.assign(64, 0.0);
    for (SideCondition& side : s.boundaries)
        side.type = BoundaryType::SYMMETRY;
    const FlowGrid scaled = FlowGrid(s).timesRadius(0.5);
    EXPECT_NEAR(scaled.sample(FieldKind::U, 0.5, 0.0), 0.5, 1e-12);
    EXPECT_NEAR(scaled.sample(FieldKind::U, 0.5, 1.0), 1.5, 1e-12);
    EXPECT_NEAR(scaled.sample(FieldKind::VORTICITY, 0.5, 0.5), -1.0, 1e-12);
}
