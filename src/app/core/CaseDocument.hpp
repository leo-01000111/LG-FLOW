#pragma once

#include "core/FieldNames.hpp"
#include "core/FlowGrid.hpp"
#include "core/Guide.hpp"
#include "core/PlaneMesh.hpp"
#include "core/Section.hpp"
#include "core/SettingsTable.hpp"
#include "core/VolumeSurface.hpp"
#include "utils/Config.hpp"

#include <QString>
#include <Eigen/Dense>
#include <functional>
#include <map>
#include <memory>
#include <optional>
#include <string>
#include <vector>

/** @brief A visible setting whose value the solver would not accept. */
struct Problem
{
    const Setting* setting;
    QString        message;
};

/**
 * @brief A case file plus the unsaved edits made to it.
 *
 * The original lines are kept, so saving preserves comments and keys the app does
 * not know. Only keys that are in the file or have been edited reach the solver,
 * exactly as with `lgflow <file>`.
 */
class CaseDocument
{
public:
    CaseDocument() = default;

    /**
     * @brief Reads a case file and drops all edits.
     * @param path Case file.
     * @throws std::runtime_error when the file cannot be read or has a malformed line.
     */
    void load(const QString& path);

    /**
     * @brief Writes the edited case and makes it the loaded one.
     * @param path Destination, replaced atomically.
     * @throws std::runtime_error when the file cannot be written.
     */
    void save(const QString& path);

    /** @brief File last loaded or saved. */
    [[nodiscard]] QString path() const;

    /** @brief Objects of this case: those of the table, and the sides of a mesh file. */
    [[nodiscard]] std::vector<std::reference_wrapper<const SettingObject>> objects() const;

    /** @brief Settings of this case, in the order of objects(). They stay where they are. */
    [[nodiscard]] std::vector<std::reference_wrapper<const Setting>> settings() const;

    /** @brief The setting with a key, also of a side of the mesh file; else nullptr. */
    [[nodiscard]] const Setting* find(const QString& key) const;

    /** @brief Current value: edit, else file, else table default. Derived rows are computed. */
    [[nodiscard]] QString value(const QString& key) const;

    /** @brief Value as loaded from the file, or the table default. */
    [[nodiscard]] QString loadedValue(const QString& key) const;

    /** @brief Changes a value; setting it back to the loaded value removes the edit. */
    void setValue(const QString& key, const QString& text);

    /** @brief Drops the edit of one key. */
    void reset(const QString& key);

    /** @brief True when the key differs from the loaded value. */
    [[nodiscard]] bool isEdited(const QString& key) const;

    /** @brief True when anything is unsaved. View settings never count. */
    [[nodiscard]] bool hasEdits() const;

    /** @brief False for boundary values that the boundary type ignores. */
    [[nodiscard]] bool isVisible(const Setting& setting) const;

    /** @brief False for objects that do not exist in 2D, or not yet in 3D. */
    [[nodiscard]] bool isShown(const SettingObject& object) const;

    /** @brief Empty when the value is acceptable, else what to do. */
    [[nodiscard]] QString problem(const Setting& setting) const;

    /** @brief All problems, in table order. */
    [[nodiscard]] std::vector<Problem> problems() const;

    /** @brief Problems that stop a run or a save: all but those of view settings. */
    [[nodiscard]] std::vector<Problem> blockingProblems() const;

    /** @brief True if anything moves the fluid: a side, a pressure, a rotor or heat. */
    [[nodiscard]] bool isDriven() const;

    /** @brief The section the view settings describe. */
    [[nodiscard]] SectionSpec section() const;

    /** @brief Field label, which depends on the boundary type for some rows. */
    [[nodiscard]] QString label(const Setting& setting) const;

    /** @brief Name shown; boundaries are named after what they are. */
    [[nodiscard]] QString objectName(const SettingObject& object) const;

    /** @brief What the settings of an object amount to, in a few words. */
    [[nodiscard]] QString summary(const SettingObject& object) const;

    /** @brief The case file text with the edits applied. */
    [[nodiscard]] std::string toText() const;

    /** @brief toText() with the state of the mesh file, which can change by itself. */
    [[nodiscard]] std::string fingerprint() const;

    /** @brief The file that a setting names, found beside the case if need be. */
    [[nodiscard]] QString fileOf(const QString& key) const;

    /** @brief Looks again at the mesh file, after it was written. */
    void reread();

    /** @brief Configuration to construct the solver from. */
    [[nodiscard]] Config toConfig() const;

    /** @brief Outline of the shape in the domain; empty without a valid one. */
    [[nodiscard]] std::vector<Eigen::Vector2d> shapeOutline() const;

    /** @brief solver.max_iter, with the default of lgflow. */
    [[nodiscard]] int maxIterations() const;

    /** @brief solver.dt. */
    [[nodiscard]] double timeStep() const;

    /** @brief Boundary conditions of the current values. */
    [[nodiscard]] BoundarySet boundaries() const;

    /** @brief Largest speed prescribed on a boundary; the mean one of a parabolic inlet [m/s]. */
    [[nodiscard]] double largestBoundarySpeed() const;

    /** @brief True if the case uses a turbulence model. */
    /** @brief The settings that name a file the solver reads. */
    [[nodiscard]] std::vector<QString> fileKeys() const;
    [[nodiscard]] bool isTurbulent() const;
    /** @brief True if the 2D result has the energy k of the turbulence. */
    [[nodiscard]] bool hasTurbulentEnergy() const;
    /** @brief True for the k-epsilon model. */
    [[nodiscard]] bool usesKEpsilon() const;

    /** @brief True for a case in three dimensions. */
    [[nodiscard]] bool is3D() const;

    /** @brief True if a choice of a setting is possible in 2D or 3D, whichever the case is. */
    [[nodiscard]] bool offers(const Setting& setting, const QString& choice) const;

    /** @brief True for a case that runs on a mesh file, readable or not. In 2D a shape comes first,
     *         as in the solver. */
    [[nodiscard]] bool usesMeshFile() const;

    /**
     * @brief Circles and boxes that the settings of an object describe: the zone of the rotor, or
     *        the regions with finer cells. In the coordinates of the view.
     */
    [[nodiscard]] std::vector<Guide> guides(const QString& objectId) const;

    /** @brief True if that file is a drawing, which the solver meshes itself. */
    [[nodiscard]] bool usesDrawing() const { return usesMeshFile() && m_mesh.drawing; }

    /** @brief The outside of a 3D case: the box or the mesh file. Null in 2D or without one. */
    [[nodiscard]] std::shared_ptr<const VolumeSurface> surface() const;

    /** @brief The mesh file of a 2D case; null in 3D or without one. */
    [[nodiscard]] std::shared_ptr<const PlaneMesh> planeMesh() const;
    /** @brief Everything that the mesh of a drawing depends on, as one text. */
    [[nodiscard]] QString meshKey() const;
    /**
     * @brief Shows the mesh of a run in place of the quick one, until something it depends on
     *        changes.
     * @param key  meshKey() when it was asked for.
     * @param mesh The mesh.
     */
    void takeRunMesh(const QString& key, std::shared_ptr<const PlaneMesh> mesh);
    /** @brief Tells which quantity the picture shows, whose colours the settings are about. */
    void showField(FieldKind field) { m_shownField = field; }
    /** @brief The colour scales set by hand. */
    [[nodiscard]] ColourRanges colourRanges() const;
    /** @brief True if planeMesh() is the mesh that a run would use. */
    [[nodiscard]] bool hasRunMesh() const;

    /** @brief Width of the domain, or of the rectangle around a 2D mesh file [m]. */
    [[nodiscard]] double width() const;

    /** @brief Height of the domain, or of the rectangle around a 2D mesh file [m]. */
    [[nodiscard]] double height() const;

    /** @brief True if the mesh refines itself during the run. */
    [[nodiscard]] bool adapts() const;
    /** @brief Number of cells of the mesh file; 0 without one. */
    [[nodiscard]] int meshFileCells() const;

    /** @brief Length in the Reynolds number [m]: characteristicSize(), but the chord of an outline. */
    [[nodiscard]] double flowLength() const;
    /** @brief Length in the Rayleigh number: the height of the shape, or of the domain without one.
     *  In a mesh file the longest side of the body, or the height without one [m]. */
    [[nodiscard]] double characteristicSize() const;

    /** @brief True if a part of a 2D flow turns. */
    [[nodiscard]] bool hasRotor() const;

    /** @brief True if there is a shape in the domain that the solver meshes around. */
    [[nodiscard]] bool hasShape() const;

    /** @brief True if the fluid is a gas that can be squeezed. */
    [[nodiscard]] bool isCompressible() const;

    /** @brief Kinematic viscosity [m²/s]. Of a gas: at the pressure of the outlet. */
    [[nodiscard]] double kinematicViscosity() const;

    /** @brief True if the case solves for the temperature. */
    [[nodiscard]] bool hasHeat() const;

    /** @brief True for a mesh whose cells do not lie in a grid: from a file, or around thin surfaces. */
    [[nodiscard]] bool hasFreeMesh() const;

private:
    /// Largest total pressure and its temperature at the inlets of a gas, lowest pressure at outlets.
    struct GasEnds
    {
        double inlet{0.0};
        double outlet{0.0};
        double temperature{0.0};
    };
    [[nodiscard]] GasEnds gasEnds() const;

    [[nodiscard]] double number(const QString& key) const;
    /// The value of a choice as shown.
    [[nodiscard]] QString choiceLabel(const QString& key) const;
    /// The condition of a side with its main values.
    [[nodiscard]] QString sideSummary(const QString& side) const;
    /// The case names a shape, which 3D cases ignore if they have a mesh file.
    [[nodiscard]] bool namesShape() const;
    /// The unstructured solver runs this case: 3D, a mesh file, a shape, heat or turbulence.
    [[nodiscard]] bool usesUnstructured() const;
    /// The case is of a kind for which that works.
    [[nodiscard]] bool canAdapt() const;
    /** @brief True for a flow around the line y = 0. */
    [[nodiscard]] bool isAxisymmetric() const;
    /// Given temperature of a side or the shape; none where it is not given.
    [[nodiscard]] std::optional<double> givenTemperature(const QString& object) const;
    [[nodiscard]] QString defaultValue(const Setting& setting) const;
    [[nodiscard]] QString derived(const QString& key) const;
    /// Names of the boundaries of the case, without the shape.
    [[nodiscard]] std::vector<QString> sides() const;
    /// Path of a file named in the case, which may lie beside it.
    [[nodiscard]] QString resolved(const QString& file) const;
    /// True for the side that a thin surface becomes.
    [[nodiscard]] bool isSheet(const QString& side) const;
    /// Reads the STL file or the thin surfaces of a 3D case if anything about them has changed.
    void refreshSolid();
    void refreshSheets(const Config& config);
    /// True if a key changes the mesh file or the solid.
    [[nodiscard]] static bool movesSurface(const QString& key);

    /// Reads the mesh file if the case names another one now, or it has changed.
    void refreshMesh();
    /** @brief Key under which the file holds a setting (bc.side.value is an alias). */
    [[nodiscard]] std::string fileKey(const std::string& key) const;

    QString                            m_path;
    std::vector<std::string>           m_lines;
    std::map<std::string, std::string> m_entries;  ///< Keys in the file, last one wins.
    std::map<QString, QString>         m_edits;
    std::map<QString, QString>         m_view;  ///< View settings that differ from default.

    /// What the app needs of a mesh file.
    struct MeshFile
    {
        QString                              stamp;    ///< Path, size and time; empty if none.
        QString                              problem;  ///< Why it cannot be used.
        std::shared_ptr<const VolumeSurface> surface;  ///< In 3D.
        std::shared_ptr<const PlaneMesh>     plane;    ///< In 2D.
        std::vector<QString>                 patches;
        std::vector<QString>                 thin;     ///< Those that are thin lines of a drawing.
        int                                  cells{0};
        double                               steepest{0.0};  ///< Angle of VolumeQuality, in 3D.
        bool                                 drawing{false};
        QString                              drawingProblem;  ///< With the cells or the rotor.
    };
    /// The settings given whose keys begin like this.
    [[nodiscard]] std::map<QString, QString> keysFrom(const std::vector<QString>& beginnings) const;
    /// Meshes a drawing for the view: without thin cells at walls, and coarser than asked if
    /// that takes too long while typing. The run makes its own mesh.
    [[nodiscard]] UnstructuredMesh previewMesh(const std::string& file);
    /// What the case or an edit says, without a default.
    [[nodiscard]] QString rawValue(const QString& key) const;
    /// The names of the thin lines in a drawing; none if it cannot be read.
    [[nodiscard]] static std::vector<QString> thinSides(const std::string& file);
    MeshFile m_mesh;
    FieldKind                        m_shownField{FieldKind::SPEED};
    QString                          m_runMeshKey;  ///< meshKey() of m_runMesh.
    std::shared_ptr<const PlaneMesh> m_runMesh;     ///< From takeRunMesh().

    /// What the app needs of the solid in a 3D case.
    struct Solid
    {
        QString                              stamp;    ///< File and settings; empty if none.
        QString                              problem;  ///< Why it cannot be used.
        std::shared_ptr<const VolumeSurface> surface;  ///< With the box around it.
        std::vector<QString>                 sheets;   ///< Names of the thin surfaces.
        std::map<QString, double>            lengths;  ///< Of the thin surfaces [m].
    };
    Solid m_solid;
};
