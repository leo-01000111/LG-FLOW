#include "core/FrameStore.hpp"
#include "core/ResultExport.hpp"

#include <QFile>
#include <QJsonArray>
#include <QJsonDocument>
#include <QJsonObject>
#include <QTemporaryDir>
#include <gtest/gtest.h>

namespace
{
/// A uniform flow as fast as its step number, one step a tenth of a second.
FlowSnapshot frameOf(int step, int every = 1)
{
    FlowSnapshot s;
    s.step       = step;
    s.time       = 0.1 * step;
    s.frameSteps = every;
    s.nx = s.ny = 20;
    s.u.assign(400, step);
    s.v.assign(400, 0.0);
    s.p.assign(400, step == 1 ? 1e6 : 2.0 * step);
    s.p[0]        = 0.0;
    s.streamlines = {QLineF(0.0, 0.5, 1.0, 0.5)};
    s.newResiduals.resize(3);
    return s;
}
}  // namespace

TEST(FrameStore, At_AnyFrame_IsWhatWasAdded)
{
    FrameStore frames;
    for (int step = 0; step <= 5; ++step)
        frames.add(frameOf(step));
    ASSERT_EQ(frames.size(), 5);  // without the start
    EXPECT_EQ(frames.step(2), 3);
    EXPECT_NEAR(frames.time(2), 0.3, 1e-12);
    const SnapshotPtr frame = frames.at(2);
    ASSERT_EQ(frame->u.size(), 400u);
    EXPECT_NEAR(frame->u[7], 3.0, 1e-6);
    EXPECT_NEAR(frame->p[7], 6.0, 1e-6);
    EXPECT_TRUE(frame->t.empty());
    EXPECT_TRUE(frame->newResiduals.empty());
    ASSERT_EQ(frame->streamlines.size(), 1u);
    EXPECT_NEAR(frame->streamlines[0].x2(), 1.0, 1e-6);
    ASSERT_TRUE(frame->grid);
    EXPECT_NEAR(frame->grid->sample(FieldKind::U, 0.5, 0.5), 3.0, 1e-6);
}

TEST(FrameStore, Add_SteadyOrEarlierStep_IsPassedOver)
{
    FrameStore   frames;
    FlowSnapshot steady = frameOf(1);
    steady.time.reset();
    frames.add(steady);
    EXPECT_EQ(frames.size(), 0);
    frames.add(frameOf(4));
    frames.add(frameOf(4));
    frames.add(frameOf(3));
    EXPECT_EQ(frames.size(), 1);
}

TEST(FrameStore, Add_MoreThanFits_KeepsEvenFramesAndTheLast)
{
    FrameStore one;
    one.add(frameOf(1));
    FrameStore frames(one.bytes() * 20 + 10);
    for (int step = 1; step <= 1001; ++step)
    {
        frames.add(frameOf(step));
        ASSERT_LE(frames.bytes(), one.bytes() * 20 + 10);
        ASSERT_EQ(frames.step(frames.size() - 1), step);
    }
    ASSERT_GE(frames.size(), 10);
    const int every = frames.step(1) - frames.step(0);
    for (int k = 0; k + 1 < frames.size(); ++k)
        EXPECT_EQ(frames.step(k), (k + 1) * every);
}

TEST(FrameStore, Add_RunThatSendsFewer_DropsTheOnesBetween)
{
    FrameStore frames;
    for (const auto& [step, every] : {std::pair{1, 1}, std::pair{2, 1}, std::pair{3, 1}, std::pair{4, 4},
                                      std::pair{8, 4}, std::pair{10, 4}})
        frames.add(frameOf(step, every));
    ASSERT_EQ(frames.size(), 3);
    EXPECT_EQ(frames.step(0), 4);
    EXPECT_EQ(frames.step(1), 8);
    EXPECT_EQ(frames.step(2), 10);
}

TEST(FrameStore, ColourRange_ManyFrames_CoversThemWithoutTheStart)
{
    FrameStore frames;
    for (int step = 1; step <= 50; ++step)
        frames.add(frameOf(step));
    const auto [low, high] = frames.colourRange(FieldKind::PRESSURE);
    EXPECT_NEAR(high, 100.0, 1e-3);  // not the 1e6 of the first step
    EXPECT_NEAR(low, 0.0, 1e-6);
    EXPECT_NEAR(frames.colourRange(FieldKind::SPEED).first, 0.0, 1e-9);
}

TEST(ResultExport, ExportFrames_TwoFrames_ListsThemWithTheirTimes)
{
    FrameStore frames;
    frames.add(frameOf(1));
    frames.add(frameOf(2));
    QTemporaryDir dir;
    const QString out = dir.filePath("film");
    ASSERT_TRUE(exportFrames(out, frames, "binary", [](int) { return true; }));
    QFile list(out + "/frames.vtu.series");
    ASSERT_TRUE(list.open(QIODevice::ReadOnly));
    const QJsonArray files = QJsonDocument::fromJson(list.readAll()).object()["files"].toArray();
    ASSERT_EQ(files.size(), 2);
    EXPECT_EQ(files[1].toObject()["name"].toString(), "frame_00001.vtu");
    EXPECT_NEAR(files[1].toObject()["time"].toDouble(), 0.2, 1e-12);
    EXPECT_TRUE(QFile::exists(out + "/frame_00000.vtu"));
    EXPECT_FALSE(exportFrames(dir.filePath("none"), frames, "binary", [](int) { return false; }));
    EXPECT_FALSE(QFile::exists(dir.filePath("none/frames.vtu.series")));
}
