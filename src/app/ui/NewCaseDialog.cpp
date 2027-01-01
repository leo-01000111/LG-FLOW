#include "ui/NewCaseDialog.hpp"

#include "ui/Style.hpp"
#include "ui/Widgets.hpp"

#include <QButtonGroup>
#include <QDir>
#include <QFileDialog>
#include <QFontMetrics>
#include <QGridLayout>
#include <QHBoxLayout>
#include <QLabel>
#include <QLineEdit>
#include <QLocale>
#include <QPushButton>
#include <QVBoxLayout>

#include <functional>
#include <utility>
#include <vector>

namespace
{
constexpr int WIDTH = 520;

/// A decimal comma counts as well. Not a number is refused later.
double sizeOf(const QLineEdit* field)
{
    bool         ok    = false;
    const double value = field->text().trimmed().replace(',', '.').toDouble(&ok);
    return ok ? value : 0.0;
}
}  // namespace

NewCaseDialog::NewCaseDialog(const QString& folder, QWidget* parent) : QDialog(parent), m_folder(folder)
{
    setWindowTitle("New case");
    setMinimumWidth(WIDTH);
    auto* layout = makeOwned<QVBoxLayout>(this);
    layout->setContentsMargins(18, 18, 18, 16);
    layout->setSpacing(14);
    auto* grid = makeOwned<QGridLayout>();
    grid->setHorizontalSpacing(14);
    grid->setVerticalSpacing(12);
    grid->setColumnStretch(1, 1);
    layout->addLayout(grid);

    int        line = 0;
    const auto add  = [&](const QString& text, QWidget* field) {
        auto* label = makeOwned<QLabel>(text);
        grid->addWidget(label, line, 0, Qt::AlignTop);
        label->setMinimumHeight(28);
        grid->addWidget(field, line++, 1);
        return label;
    };
    const auto field = [this](const QString& name, const QString& text, const QString& accessible) {
        auto* edit = makeOwned<QLineEdit>(text);
        edit->setObjectName(name);
        edit->setAccessibleName(accessible);
        connect(edit, &QLineEdit::textChanged, this, &NewCaseDialog::refresh);
        return edit;
    };
    // One of a few, side by side.
    const auto choice = [this](const std::vector<std::pair<QString, std::function<void()>>>& options) {
        auto* row    = makeOwned<QWidget>();
        auto* inside = makeOwned<QHBoxLayout>(row);
        inside->setContentsMargins(0, 0, 0, 0);
        inside->setSpacing(0);
        auto* group = makeOwned<QButtonGroup>(row);
        for (const auto& [text, pick] : options)
        {
            auto* b = makeOwned<QPushButton>(text);
            b->setObjectName("new:" + text);
            b->setCheckable(true);
            b->setAutoDefault(false);
            b->setChecked(group->buttons().isEmpty());
            b->setProperty("kind", "seg");
            group->addButton(b);
            inside->addWidget(b);
            connect(b, &QPushButton::clicked, this, [this, pick = pick] {
                pick();
                refresh();
            });
        }
        inside->addStretch(1);
        return row;
    };

    m_name = field("newName", m_wanted.name, "Name");
    m_name->selectAll();
    add("Name", m_name);

    using Shape = NewCase::Shape;
    const auto shape = [this](Shape s) { return [this, s] { m_wanted.shape = s; }; };
    add("Shape", choice({{"Draw it", shape(Shape::DRAWN)}, {"Rectangle", shape(Shape::RECTANGLE)},
                         {"Box, 3D", shape(Shape::BOX)}, {"From a file", shape(Shape::FILE)}}));

    m_sizes      = makeOwned<QWidget>();
    auto* across = makeOwned<QHBoxLayout>(m_sizes);
    across->setContentsMargins(0, 0, 0, 0);
    across->setSpacing(8);
    m_width  = field("newWidth", "1", "Width in metres");
    m_height = field("newHeight", "0.5", "Height in metres");
    m_depth  = field("newDepth", "0.5", "Depth in metres");
    for (QLineEdit* edit : {m_width, m_height, m_depth})
    {
        edit->setFixedWidth(78);
        edit->setAlignment(Qt::AlignRight);
        edit->setFont(Style::monoFont());
    }
    m_deep       = makeOwned<QWidget>();
    auto* deeper = makeOwned<QHBoxLayout>(m_deep);
    deeper->setContentsMargins(0, 0, 0, 0);
    deeper->setSpacing(8);
    deeper->addWidget(makeOwned<QLabel>("×"));
    deeper->addWidget(m_depth);
    across->addWidget(m_width);
    across->addWidget(makeOwned<QLabel>("×"));
    across->addWidget(m_height);
    across->addWidget(m_deep);
    across->addWidget(makeOwned<QLabel>("m"));
    across->addStretch(1);

    m_files    = makeOwned<QWidget>();
    auto* from = makeOwned<QHBoxLayout>(m_files);
    from->setContentsMargins(0, 0, 0, 0);
    from->setSpacing(8);
    m_file = field("newFile", {}, "File of the shape");
    m_file->setPlaceholderText("Sketch, drawing or Gmsh mesh");
    auto* browse = makeOwned<QPushButton>("Choose…");
    browse->setAutoDefault(false);
    connect(browse, &QPushButton::clicked, this, &NewCaseDialog::chooseFile);
    from->addWidget(m_file, 1);
    from->addWidget(browse);

    auto* where  = makeOwned<QWidget>();
    auto* either = makeOwned<QVBoxLayout>(where);
    either->setContentsMargins(0, 0, 0, 0);
    either->addWidget(m_sizes);
    either->addWidget(m_files);
    add("About this big", where)->setObjectName("newSizeLabel");

    add("Fluid", choice({{"Air", [this] { m_wanted.fluid = NewCase::Fluid::AIR; }},
                         {"Fast air", [this] { m_wanted.fluid = NewCase::Fluid::FAST_AIR; }},
                         {"Water", [this] { m_wanted.fluid = NewCase::Fluid::WATER; }}}));
    add("Flow", choice({{"Laminar", [this] { m_wanted.turbulent = false; }},
                        {"Turbulent", [this] { m_wanted.turbulent = true; }}}));
    add("In time", choice({{"Steady", [this] { m_wanted.changing = false; }},
                           {"Changes", [this] { m_wanted.changing = true; }}}));

    auto* keep = makeOwned<QWidget>();
    auto* row  = makeOwned<QHBoxLayout>(keep);
    row->setContentsMargins(0, 0, 0, 0);
    row->setSpacing(8);
    m_place = Widgets::label(QString(), "secondary");
    m_place->setSizePolicy(QSizePolicy::Ignored, QSizePolicy::Preferred);
    auto* other = makeOwned<QPushButton>("Choose…");
    other->setAccessibleName("Choose the folder");
    other->setAutoDefault(false);
    connect(other, &QPushButton::clicked, this, &NewCaseDialog::chooseFolder);
    row->addWidget(m_place, 1);
    row->addWidget(other);
    add("Kept in", keep);

    auto* bottom = makeOwned<QHBoxLayout>();
    m_note       = Widgets::label(QString(), "secondary");
    m_note->setObjectName("newNote");
    m_note->setWordWrap(true);
    bottom->addWidget(m_note, 1);
    auto* cancel = makeOwned<QPushButton>("Cancel");
    cancel->setAutoDefault(false);
    connect(cancel, &QPushButton::clicked, this, &QDialog::reject);
    m_create = makeOwned<QPushButton>("Create");
    m_create->setObjectName("newCreate");
    m_create->setProperty("kind", "main");
    m_create->setDefault(true);
    connect(m_create, &QPushButton::clicked, this, &QDialog::accept);
    bottom->addWidget(cancel);
    bottom->addWidget(m_create);
    layout->addLayout(bottom);
    refresh();
}

void NewCaseDialog::refresh()
{
    if (!m_create)
        return;  // still being built
    m_wanted.name   = m_name->text().trimmed();
    m_wanted.file   = m_file->text().trimmed();
    m_wanted.width  = sizeOf(m_width);
    m_wanted.height = sizeOf(m_height);
    m_wanted.depth  = sizeOf(m_depth);
    const bool file = m_wanted.shape == NewCase::Shape::FILE;
    m_sizes->setVisible(!file);
    m_files->setVisible(file);
    m_deep->setVisible(m_wanted.shape == NewCase::Shape::BOX);
    findChild<QLabel*>("newSizeLabel")
        ->setText(file                                          ? "File"
                  : m_wanted.shape == NewCase::Shape::DRAWN ? "About this big"
                                                            : "Size");
    const QString place = QDir::toNativeSeparators(m_folder + '/' + m_wanted.fileName());
    m_place->setText(QFontMetrics(m_place->font()).elidedText(place, Qt::ElideMiddle, 300));
    m_place->setToolTip(place);
    const QString problem = m_wanted.problem();
    m_note->setText(problem.isEmpty() ? m_wanted.note() : problem);
    m_create->setEnabled(problem.isEmpty());
}

void NewCaseDialog::chooseFile()
{
    const QString path = QFileDialog::getOpenFileName(this, "Shape of the flow", m_folder,
                                                      "Shapes and meshes (*.sketch *.draw *.msh)");
    if (!path.isEmpty())
        m_file->setText(path);
}

void NewCaseDialog::chooseFolder()
{
    const QString path = QFileDialog::getExistingDirectory(this, "Keep the case in", m_folder);
    if (path.isEmpty())
        return;
    m_folder = path;
    refresh();
}
