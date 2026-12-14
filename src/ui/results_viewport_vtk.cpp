#include "ui/results_viewport.h"

#include "backends/openfoam/visualization_case.h"

#include <QCheckBox>
#include <QComboBox>
#include <QCoreApplication>
#include <QDoubleSpinBox>
#include <QDir>
#include <QEvent>
#include <QFile>
#include <QFileInfo>
#include <QGridLayout>
#include <QGroupBox>
#include <QHBoxLayout>
#include <QLabel>
#include <QLineEdit>
#include <QListWidget>
#include <QListWidgetItem>
#include <QMetaObject>
#include <QMouseEvent>
#include <QPointer>
#include <QPushButton>
#include <QSignalBlocker>
#include <QSpinBox>
#include <QStandardItemModel>
#include <QThreadPool>
#include <QTimer>
#include <QVBoxLayout>
#include <QRunnable>
#include <QVTKOpenGLNativeWidget.h>

#include <vtkActor.h>
#include <vtkArrowSource.h>
#include <vtkCamera.h>
#include <vtkCellData.h>
#include <vtkCellDataToPointData.h>
#include <vtkCellPicker.h>
#include <vtkCompositeDataGeometryFilter.h>
#include <vtkCompositeDataIterator.h>
#include <vtkContourFilter.h>
#include <vtkBandedPolyDataContourFilter.h>
#include <vtkCutter.h>
#include <vtkDataArray.h>
#include <vtkDataObject.h>
#include <vtkDataSet.h>
#include <vtkFieldData.h>
#include <vtkDataSetMapper.h>
#include <vtkDoubleArray.h>
#include <vtkGlyph3D.h>
#include <vtkGenericOpenGLRenderWindow.h>
#include <vtkLineSource.h>
#include <vtkLookupTable.h>
#include <vtkLODActor.h>
#include <vtkMaskPoints.h>
#include <vtkMultiBlockDataSet.h>
#include <vtkOpenFOAMReader.h>
#include <vtkPointData.h>
#include <vtkPlane.h>
#include <vtkPolyData.h>
#include <vtkPolyDataMapper.h>
#include <vtkProperty.h>
#include <vtkRenderer.h>
#include <vtkRungeKutta45.h>
#include <vtkScalarBarActor.h>
#include <vtkSmartPointer.h>
#include <vtkStreamTracer.h>
#include <vtkTubeFilter.h>
#include <vtkUnstructuredGrid.h>

#include <algorithm>
#include <array>
#include <cmath>
#include <filesystem>
#include <iterator>
#include <limits>
#include <optional>
#include <string>
#include <utility>
#include <unordered_map>
#include <vector>

namespace {

struct DataSetStatistics {
    std::unordered_map<std::string, std::array<double, 2>> pointScalarRanges;
    std::unordered_map<std::string, std::array<double, 2>> cellScalarRanges;
};

DataSetStatistics collectDataSetStatistics(vtkDataSet* dataset);

struct VtkReadResult {
    vtkSmartPointer<vtkMultiBlockDataSet> output;
    DataSetStatistics surfaceStatistics;
    DataSetStatistics sliceStatistics;
    // Exterior geometry and its point-associated fields are prepared in the
    // read worker. The GUI thread only attaches already-prepared datasets.
    vtkSmartPointer<vtkPolyData> preparedSurface;
    vtkSmartPointer<vtkPolyData> preparedSurfacePointData;
    vtkSmartPointer<vtkPolyData> preparedSlicePointData;
    int sliceNormalAxis = 2;
    QStringList fields;
    QStringList patches;
    std::vector<double> times;
    double time = 0.0;
    double latestCompletedTime = 0.0;
    bool unchanged = false;
    bool stale = false;
    bool isTwoDimensional = false;
    vtkIdType points = 0;
    vtkIdType cells = 0;
    bool hasVelocity = false;
    double maximumVelocity = 0.0;
    QString error;
};

vtkDataSet* firstInternalMesh(vtkMultiBlockDataSet* data)
{
    if (data == nullptr) return nullptr;
    vtkSmartPointer<vtkCompositeDataIterator> iterator;
    iterator.TakeReference(data->NewIterator());
    iterator->SkipEmptyNodesOn();
    for (iterator->InitTraversal(); !iterator->IsDoneWithTraversal(); iterator->GoToNextItem()) {
        if (auto* grid = vtkUnstructuredGrid::SafeDownCast(iterator->GetCurrentDataObject())) {
            if (grid->GetNumberOfCells() > 0) return grid;
        }
    }
    return nullptr;
}

vtkDataArray* fieldArrayWithValidAssociation(vtkDataSet* data,
                                              const QString& field,
                                              int components,
                                              QString& error)
{
    if (data == nullptr) {
        error = QStringLiteral("The OpenFOAM reader did not return an internal mesh dataset.");
        return nullptr;
    }
    const QByteArray name = field.toUtf8();
    vtkDataArray* array = data->GetCellData() != nullptr
        ? data->GetCellData()->GetArray(name.constData()) : nullptr;
    if (array == nullptr || array->GetNumberOfTuples() != data->GetNumberOfCells()) {
        array = data->GetPointData() != nullptr
            ? data->GetPointData()->GetArray(name.constData()) : nullptr;
        if (array == nullptr || array->GetNumberOfTuples() != data->GetNumberOfPoints()) {
            error = QStringLiteral("The selected time has no complete internal-mesh %1 array (expected %2 components with one tuple per cell or point).")
                .arg(field).arg(components);
            return nullptr;
        }
    }
    if (array->GetNumberOfComponents() != components) {
        error = QStringLiteral("The internal-mesh %1 array has %2 components; expected %3.")
            .arg(field).arg(array->GetNumberOfComponents()).arg(components);
        return nullptr;
    }
    for (vtkIdType tuple = 0; tuple < array->GetNumberOfTuples(); ++tuple) {
        for (int component = 0; component < components; ++component) {
            if (!std::isfinite(array->GetComponent(tuple, component))) {
                error = QStringLiteral("The internal-mesh %1 field contains non-finite values in VTK output (the reader may have overflowed its numeric array representation) at the selected time.").arg(field);
                return nullptr;
            }
        }
    }
    return array;
}

bool isSupportedVisualizationField(const QString& field)
{
    static const QStringList common = {
        QStringLiteral("p"), QStringLiteral("p_rgh"), QStringLiteral("U"),
        QStringLiteral("k"), QStringLiteral("epsilon"), QStringLiteral("omega"),
        QStringLiteral("nut"), QStringLiteral("nuTilda"), QStringLiteral("rho"),
        QStringLiteral("T")
    };
    if (common.contains(field)) return true;
    for (const QString& prefix : {QStringLiteral("alpha."), QStringLiteral("U."),
                                  QStringLiteral("e."), QStringLiteral("T."),
                                  QStringLiteral("rho."), QStringLiteral("k."),
                                  QStringLiteral("epsilon."), QStringLiteral("omega."),
                                  QStringLiteral("nut."), QStringLiteral("nuTilda.")}) {
        if (field.startsWith(prefix) && field.size() > prefix.size()) return true;
    }
    return false;
}

double maximumVelocityMagnitude(vtkDataArray* velocity)
{
    if (velocity == nullptr || velocity->GetNumberOfComponents() < 3) return 0.0;
    double maximum = 0.0;
    for (vtkIdType tuple = 0; tuple < velocity->GetNumberOfTuples(); ++tuple) {
        double vector[3] = {0.0, 0.0, 0.0};
        velocity->GetTuple(tuple, vector);
        maximum = std::max(maximum, std::hypot(vector[0], vector[1], vector[2]));
    }
    return maximum;
}

void addVelocityComponentArrays(vtkPointData* pointData);

VtkReadResult readOpenFoamSnapshot(const std::string& markerFile,
                                   double requestedTime,
                                   const QStringList& enabledPatches,
                                   bool explicitPatchFilter,
                                   bool patchesOnly,
                                   bool isTwoDimensional)
{
    VtkReadResult result;
    result.time = requestedTime;
    result.isTwoDimensional = isTwoDimensional;
    auto reader = vtkSmartPointer<vtkOpenFOAMReader>::New();
    reader->SetFileName(markerFile.c_str());
    reader->SetCreateCellToPoint(false);
    reader->SetCacheMesh(true);
    // A running foamRun may append time directories while the reader is active.
    reader->SetRefresh();
    reader->UpdateInformation();

    const auto discoverField = [&](const char* name) {
        if (name == nullptr) return;
        const QString field = QString::fromUtf8(name);
        if (isSupportedVisualizationField(field) && !result.fields.contains(field))
            result.fields.append(field);
    };
    for (int index = 0; index < reader->GetNumberOfCellArrays(); ++index) {
        const char* name = reader->GetCellArrayName(index);
        if (name == nullptr) continue;
        const QString field = QString::fromUtf8(name);
        const bool enable = isSupportedVisualizationField(field);
        reader->SetCellArrayStatus(name, enable ? 1 : 0);
        discoverField(name);
    }
    for (int index = 0; index < reader->GetNumberOfPointArrays(); ++index) {
        const char* name = reader->GetPointArrayName(index);
        if (name == nullptr) continue;
        const QString field = QString::fromUtf8(name);
        const bool enable = isSupportedVisualizationField(field);
        reader->SetPointArrayStatus(name, enable ? 1 : 0);
        discoverField(name);
    }
    if (result.fields.isEmpty()) {
        result.error = QStringLiteral("VTK could not discover pressure, velocity, phase-fraction, turbulence or other supported scalar fields. Confirm that the selected OpenFOAM time directories contain supported field files.");
        return result;
    }

    bool internalMeshFound = false;
    for (int index = 0; index < reader->GetNumberOfPatchArrays(); ++index) {
        const char* name = reader->GetPatchArrayName(index);
        if (name == nullptr) continue;
        const QString patch = QString::fromUtf8(name);
        if (patch == QStringLiteral("internalMesh")) {
            reader->SetPatchArrayStatus(name, patchesOnly ? 0 : 1);
            internalMeshFound = true;
            continue;
        }
        result.patches.append(patch);
        const bool enabled = !explicitPatchFilter || enabledPatches.contains(patch);
        reader->SetPatchArrayStatus(name, enabled ? 1 : 0);
    }
    if (!internalMeshFound && reader->GetNumberOfPatchArrays() == 0) {
        reader->EnableAllPatchArrays();
    }

    vtkDoubleArray* availableTimes = reader->GetTimeValues();
    if (availableTimes != nullptr) {
        result.times.reserve(static_cast<std::size_t>(availableTimes->GetNumberOfValues()));
        for (vtkIdType index = 0; index < availableTimes->GetNumberOfValues(); ++index) {
            const double value = availableTimes->GetValue(index);
            if (std::isfinite(value)) result.times.push_back(value);
        }
    }
    std::sort(result.times.begin(), result.times.end());
    result.times.erase(std::unique(result.times.begin(), result.times.end()), result.times.end());

    if (!reader->SetTimeValue(requestedTime) && !result.times.empty()) {
        const auto nearest = std::min_element(result.times.begin(), result.times.end(),
            [requestedTime](double left, double right) {
                return std::abs(left - requestedTime) < std::abs(right - requestedTime);
            });
        reader->SetTimeValue(*nearest);
    }
    // Explicitly mark the reader modified so a refreshed time directory is
    // not hidden behind a cached pipeline execution state.
    reader->Modified();
    reader->Update();

    vtkMultiBlockDataSet* readerOutput = reader->GetOutput();
    if (readerOutput == nullptr) {
        result.error = QStringLiteral("VTK OpenFOAM reader returned no dataset.");
        return result;
    }
    result.output = vtkSmartPointer<vtkMultiBlockDataSet>::New();
    result.output->ShallowCopy(readerOutput);

    vtkDataSet* internalMesh = firstInternalMesh(result.output);
    if (!patchesOnly) {
        if (internalMesh == nullptr) {
            result.error = QStringLiteral("VTK did not return the OpenFOAM internalMesh volume dataset. The previous valid frame is retained.");
            result.output = nullptr;
            return result;
        }
        result.points = internalMesh->GetNumberOfPoints();
        result.cells = internalMesh->GetNumberOfCells();
        QStringList fieldsPresentAtSelectedTime;
        for (const QString& field : result.fields) {
            const bool velocityField = field == QStringLiteral("U") || field.startsWith(QStringLiteral("U."));
            const int expectedComponents = velocityField ? 3 : 1;
            QString fieldError;
            vtkDataArray* array = fieldArrayWithValidAssociation(
                internalMesh, field, expectedComponents, fieldError);
            // Optional turbulence/thermal/phase fields are allowed to be absent
            // at a selected older time. Keep the fields that really exist rather
            // than rejecting an otherwise displayable p/U/alpha snapshot.
            if (array == nullptr) continue;
            fieldsPresentAtSelectedTime.append(field);
            if (velocityField) {
                result.hasVelocity = true;
                const double fieldMaximum = maximumVelocityMagnitude(array);
                if (!std::isfinite(fieldMaximum)) {
                    result.error = QStringLiteral("The internal-mesh velocity magnitude overflowed or is non-finite at the selected time.");
                    result.output = nullptr;
                    return result;
                }
                result.maximumVelocity = std::max(result.maximumVelocity, fieldMaximum);
            }
        }
        result.fields = fieldsPresentAtSelectedTime;
        if (result.fields.isEmpty()) {
            result.error = QStringLiteral("The selected OpenFOAM time contains no supported scalar or velocity arrays on the internal mesh.");
            result.output = nullptr;
            return result;
        }
    } else {
        vtkSmartPointer<vtkCompositeDataIterator> iterator;
        iterator.TakeReference(result.output->NewIterator());
        iterator->SkipEmptyNodesOn();
        for (iterator->InitTraversal(); !iterator->IsDoneWithTraversal(); iterator->GoToNextItem()) {
            if (auto* dataset = vtkDataSet::SafeDownCast(iterator->GetCurrentDataObject())) {
                result.points += dataset->GetNumberOfPoints();
                result.cells += dataset->GetNumberOfCells();
            }
        }
    }
    if (result.points == 0 || result.cells == 0) {
        result.error = QStringLiteral("VTK read the case but found no mesh cells. Check constant/polyMesh and the selected time directory.");
        result.output = nullptr;
        return result;
    }
    result.time = reader->GetTimeValue();
    if (!std::isfinite(result.time)) result.time = requestedTime;

    // Surface extraction on a large volume mesh can take seconds. Build the
    // exterior polydata while this QRunnable is on the worker thread; the GUI
    // thread receives ready-to-map geometry and only attaches render actors.
    auto surfaceFilter = vtkSmartPointer<vtkCompositeDataGeometryFilter>::New();
    surfaceFilter->SetInputData(result.output);
    surfaceFilter->Update();
    if (surfaceFilter->GetOutput() == nullptr || surfaceFilter->GetOutput()->GetNumberOfCells() == 0) {
        result.error = QStringLiteral("VTK read the result fields but could not extract an exterior surface from the selected time.");
        result.output = nullptr;
        return result;
    }
    result.preparedSurface = vtkSmartPointer<vtkPolyData>::New();
    result.preparedSurface->ShallowCopy(surfaceFilter->GetOutput());

    // Cell-to-point interpolation is expensive for large meshes. Prepare the
    // exterior display dataset here, on the worker, so the GUI renderer only
    // receives a ready-to-map vtkPolyData object.
    auto surfacePointFilter = vtkSmartPointer<vtkCellDataToPointData>::New();
    surfacePointFilter->SetInputData(result.preparedSurface);
    surfacePointFilter->PassCellDataOn();
    surfacePointFilter->Update();
    if (surfacePointFilter->GetOutput() == nullptr
        || surfacePointFilter->GetOutput()->GetNumberOfPoints() == 0) {
        result.error = QStringLiteral("VTK extracted the exterior surface but could not prepare point-associated result fields.");
        result.output = nullptr;
        return result;
    }
    result.preparedSurfacePointData = vtkSmartPointer<vtkPolyData>::New();
    result.preparedSurfacePointData->ShallowCopy(surfacePointFilter->GetOutput());
    addVelocityComponentArrays(result.preparedSurfacePointData->GetPointData());
    result.preparedSurfacePointData->GetPointData()->Modified();
    result.surfaceStatistics = collectDataSetStatistics(result.preparedSurfacePointData);

    // 3D result views need a mid-plane cut to reveal the wake in the internal
    // volume. Create the cut and interpolate its fields off the GUI thread.
    if (!isTwoDimensional && internalMesh != nullptr && internalMesh->GetNumberOfCells() > 0) {
        double bounds[6] = {0.0, 0.0, 0.0, 0.0, 0.0, 0.0};
        internalMesh->GetBounds(bounds);
        const std::array<double, 3> spans = {
            std::max(bounds[1] - bounds[0], 0.0),
            std::max(bounds[3] - bounds[2], 0.0),
            std::max(bounds[5] - bounds[4], 0.0)
        };
        result.sliceNormalAxis = static_cast<int>(std::distance(
            spans.begin(), std::min_element(spans.begin(), spans.end())));
        if (spans[static_cast<std::size_t>(result.sliceNormalAxis)] > 1.0e-12) {
            const double origin[3] = {
                0.5 * (bounds[0] + bounds[1]),
                0.5 * (bounds[2] + bounds[3]),
                0.5 * (bounds[4] + bounds[5])
            };
            double normal[3] = {0.0, 0.0, 0.0};
            normal[result.sliceNormalAxis] = 1.0;
            auto plane = vtkSmartPointer<vtkPlane>::New();
            plane->SetOrigin(origin);
            plane->SetNormal(normal);
            auto cutter = vtkSmartPointer<vtkCutter>::New();
            cutter->SetCutFunction(plane);
            cutter->SetInputData(internalMesh);
            cutter->Update();
            if (cutter->GetOutput() != nullptr && cutter->GetOutput()->GetNumberOfCells() > 0) {
                auto slicePointFilter = vtkSmartPointer<vtkCellDataToPointData>::New();
                slicePointFilter->SetInputConnection(cutter->GetOutputPort());
                slicePointFilter->PassCellDataOn();
                slicePointFilter->Update();
                if (slicePointFilter->GetOutput() != nullptr
                    && slicePointFilter->GetOutput()->GetNumberOfPoints() > 0) {
                    result.preparedSlicePointData = vtkSmartPointer<vtkPolyData>::New();
                    result.preparedSlicePointData->ShallowCopy(slicePointFilter->GetOutput());
                    addVelocityComponentArrays(result.preparedSlicePointData->GetPointData());
                    result.preparedSlicePointData->GetPointData()->Modified();
                    result.sliceStatistics = collectDataSetStatistics(result.preparedSlicePointData);
                }
            }
        }
    }
    return result;
}

QString fieldArrayName(const QString& fieldKey)
{
    if (fieldKey == QStringLiteral("U")) return QStringLiteral("U_Magnitude");
    if (fieldKey == QStringLiteral("Ux")) return QStringLiteral("U_X");
    if (fieldKey == QStringLiteral("Uy")) return QStringLiteral("U_Y");
    if (fieldKey == QStringLiteral("Uz")) return QStringLiteral("U_Z");
    if (fieldKey.startsWith(QStringLiteral("U."))) return fieldKey + QStringLiteral("_Magnitude");
    return fieldKey;
}

QString fieldTitle(const QString& fieldKey)
{
    if (fieldKey == QStringLiteral("p")) return QStringLiteral("Pressure p");
    if (fieldKey == QStringLiteral("p_rgh")) return QStringLiteral("Modified pressure p_rgh");
    if (fieldKey == QStringLiteral("U")) return QStringLiteral("Velocity magnitude |U|");
    if (fieldKey == QStringLiteral("Ux")) return QStringLiteral("Velocity X component Ux");
    if (fieldKey == QStringLiteral("Uy")) return QStringLiteral("Velocity Y component Uy");
    if (fieldKey == QStringLiteral("Uz")) return QStringLiteral("Velocity Z component Uz");
    if (fieldKey.startsWith(QStringLiteral("alpha.")))
        return QStringLiteral("Volume fraction α — %1").arg(fieldKey);
    if (fieldKey.startsWith(QStringLiteral("U.")))
        return QStringLiteral("Phase velocity magnitude |%1|").arg(fieldKey);
    if (fieldKey.startsWith(QStringLiteral("e.")))
        return QStringLiteral("Phase internal energy — %1").arg(fieldKey);
    if (fieldKey == QStringLiteral("k") || fieldKey.startsWith(QStringLiteral("k.")))
        return QStringLiteral("Turbulent kinetic energy — %1").arg(fieldKey);
    if (fieldKey == QStringLiteral("omega") || fieldKey.startsWith(QStringLiteral("omega.")))
        return QStringLiteral("Specific dissipation rate — %1").arg(fieldKey);
    if (fieldKey == QStringLiteral("epsilon") || fieldKey.startsWith(QStringLiteral("epsilon.")))
        return QStringLiteral("Turbulent dissipation rate — %1").arg(fieldKey);
    if (fieldKey == QStringLiteral("nut") || fieldKey.startsWith(QStringLiteral("nut.")))
        return QStringLiteral("Turbulent kinematic viscosity — %1").arg(fieldKey);
    if (fieldKey == QStringLiteral("nuTilda") || fieldKey.startsWith(QStringLiteral("nuTilda.")))
        return QStringLiteral("Spalart–Allmaras working variable — %1").arg(fieldKey);
    if (fieldKey == QStringLiteral("rho") || fieldKey.startsWith(QStringLiteral("rho.")))
        return QStringLiteral("Density — %1").arg(fieldKey);
    if (fieldKey == QStringLiteral("T") || fieldKey.startsWith(QStringLiteral("T.")))
        return QStringLiteral("Temperature — %1").arg(fieldKey);
    if (fieldKey.startsWith(QStringLiteral("T.")))
        return QStringLiteral("Phase temperature — %1").arg(fieldKey);
    return fieldKey;
}

void addVelocityComponentArrays(vtkPointData* pointData)
{
    if (pointData == nullptr) return;
    const int originalCount = pointData->GetNumberOfArrays();
    for (int index = 0; index < originalCount; ++index) {
        vtkDataArray* velocity = pointData->GetArray(index);
        if (velocity == nullptr || velocity->GetNumberOfComponents() < 3) continue;
        const char* rawName = velocity->GetName();
        if (rawName == nullptr) continue;
        const QString fieldName = QString::fromUtf8(rawName);
        if (fieldName != QStringLiteral("U") && !fieldName.startsWith(QStringLiteral("U."))) continue;
        const QString magnitudeName = fieldName + QStringLiteral("_Magnitude");
        if (pointData->HasArray(magnitudeName.toUtf8().constData())) continue;
        auto magnitude = vtkSmartPointer<vtkDoubleArray>::New();
        magnitude->SetName(magnitudeName.toUtf8().constData());
        magnitude->SetNumberOfComponents(1);
        magnitude->SetNumberOfTuples(velocity->GetNumberOfTuples());
        for (vtkIdType tuple = 0; tuple < velocity->GetNumberOfTuples(); ++tuple) {
            double vector[3] = {0.0, 0.0, 0.0};
            velocity->GetTuple(tuple, vector);
            magnitude->SetValue(tuple, std::hypot(vector[0], vector[1], vector[2]));
        }
        pointData->AddArray(magnitude);
        for (int component = 0; component < 3; ++component) {
            const QString suffix = component == 0 ? QStringLiteral("_X")
                : component == 1 ? QStringLiteral("_Y") : QStringLiteral("_Z");
            const QString componentName = fieldName + suffix;
            if (pointData->HasArray(componentName.toUtf8().constData())) continue;
            auto values = vtkSmartPointer<vtkDoubleArray>::New();
            values->SetName(componentName.toUtf8().constData());
            values->SetNumberOfComponents(1);
            values->SetNumberOfTuples(velocity->GetNumberOfTuples());
            for (vtkIdType tuple = 0; tuple < velocity->GetNumberOfTuples(); ++tuple)
                values->SetValue(tuple, velocity->GetComponent(tuple, component));
            pointData->AddArray(values);
        }
    }
}

bool finiteScalarRange(vtkDataArray* array, double range[2])
{
    if (array == nullptr || array->GetNumberOfComponents() != 1 || array->GetNumberOfTuples() <= 0) return false;
    bool found = false;
    double minimum = std::numeric_limits<double>::infinity();
    double maximum = -std::numeric_limits<double>::infinity();
    for (vtkIdType index = 0; index < array->GetNumberOfTuples(); ++index) {
        const double value = array->GetComponent(index, 0);
        if (!std::isfinite(value)) continue;
        minimum = std::min(minimum, value);
        maximum = std::max(maximum, value);
        found = true;
    }
    if (!found) return false;
    range[0] = minimum;
    range[1] = maximum;
    return true;
}

DataSetStatistics collectDataSetStatistics(vtkDataSet* dataset)
{
    DataSetStatistics statistics;
    if (dataset == nullptr) return statistics;
    const auto collect = [](vtkFieldData* attributes,
                            std::unordered_map<std::string, std::array<double, 2>>& destination) {
        if (attributes == nullptr) return;
        for (int index = 0; index < attributes->GetNumberOfArrays(); ++index) {
            vtkDataArray* array = attributes->GetArray(index);
            if (array == nullptr || array->GetName() == nullptr || array->GetNumberOfComponents() != 1)
                continue;
            double range[2] = {0.0, 0.0};
            if (finiteScalarRange(array, range))
                destination.emplace(array->GetName(), std::array<double, 2>{range[0], range[1]});
        }
    };
    collect(dataset->GetPointData(), statistics.pointScalarRanges);
    collect(dataset->GetCellData(), statistics.cellScalarRanges);
    return statistics;
}

} // namespace

struct ResultsViewport::VisualizationState {
    QVTKOpenGLNativeWidget* renderWidget = nullptr;
    QLabel* fieldCaption = nullptr;
    QComboBox* fieldSelector = nullptr;
    QWidget* vectorControlsWidget = nullptr;
    QWidget* streamlineControlsWidget = nullptr;
    QWidget* seedControlsWidget = nullptr;
    QWidget* contourControlsWidget = nullptr;
    QWidget* rangeControlsWidget = nullptr;
    QString workspaceMode = QStringLiteral("pressure");
    bool scalarFieldValid = false;
    bool bandedContourValid = false;
    bool phaseFractionPaletteInitialized = false;
    QComboBox* timeSelector = nullptr;
    QComboBox* representationSelector = nullptr;
    QComboBox* cameraSelector = nullptr;
    QComboBox* colourMapSelector = nullptr;
    QComboBox* streamlineDirection = nullptr;
    QListWidget* patchList = nullptr;
    QCheckBox* vectorsCheck = nullptr;
    QCheckBox* streamlinesCheck = nullptr;
    QCheckBox* legendCheck = nullptr;
    QCheckBox* autoRefreshCheck = nullptr;
    QCheckBox* autoRangeCheck = nullptr;
    QCheckBox* surfaceOnlyCheck = nullptr;
    QComboBox* refreshIntervalSelector = nullptr;
    QComboBox* visualizationQualitySelector = nullptr;
    QDoubleSpinBox* vectorScale = nullptr;
    QSpinBox* vectorSamples = nullptr;
    QSpinBox* contourLevels = nullptr;
    QDoubleSpinBox* seedXFraction = nullptr;
    QDoubleSpinBox* seedSpanStart = nullptr;
    QDoubleSpinBox* seedSpanEnd = nullptr;
    QDoubleSpinBox* streamlineLength = nullptr;
    QLineEdit* rangeMinimum = nullptr;
    QLineEdit* rangeMaximum = nullptr;
    QPushButton* refreshButton = nullptr;
    QPushButton* fitButton = nullptr;
    QPushButton* applyRangeButton = nullptr;
    QPushButton* showAllPatchesButton = nullptr;
    QPushButton* hideAllPatchesButton = nullptr;
    QLabel* statusLabel = nullptr;
    QLabel* selectionLabel = nullptr;
    QTimer* refreshTimer = nullptr;
    QTimer* patchReloadTimer = nullptr;

    vtkSmartPointer<vtkGenericOpenGLRenderWindow> renderWindow;
    vtkSmartPointer<vtkRenderer> renderer;
    vtkSmartPointer<vtkCellPicker> picker;
    vtkSmartPointer<vtkMultiBlockDataSet> caseData;
    vtkSmartPointer<vtkLODActor> caseActor;
    vtkSmartPointer<vtkActor> contourActor;
    vtkSmartPointer<vtkActor> vectorActor;
    vtkSmartPointer<vtkActor> streamlineActor;
    vtkSmartPointer<vtkDataSetMapper> caseMapper;
    vtkSmartPointer<vtkPolyDataMapper> contourMapper;
    vtkSmartPointer<vtkPolyDataMapper> vectorMapper;
    vtkSmartPointer<vtkPolyDataMapper> streamlineMapper;
    vtkSmartPointer<vtkScalarBarActor> scalarBar;
    vtkSmartPointer<vtkLookupTable> lookupTable;
    vtkSmartPointer<vtkPolyData> preparedSurfaceGeometry;
    vtkSmartPointer<vtkPolyData> preparedSurfacePointData;
    vtkSmartPointer<vtkPolyData> preparedSlicePointData;
    vtkSmartPointer<vtkDataSet> preparedInternalPointData;
    DataSetStatistics surfaceStatistics;
    DataSetStatistics sliceStatistics;
    DataSetStatistics internalStatistics;
    vtkDataSet* internalDataSet = nullptr;
    bool internalPreparationPending = false;
    vtkSmartPointer<vtkCellDataToPointData> contourCellToPointData;
    vtkSmartPointer<vtkContourFilter> contourFilter;
    vtkSmartPointer<vtkBandedPolyDataContourFilter> bandedContourFilter;
    vtkSmartPointer<vtkPolyDataMapper> bandedContourMapper;
    vtkSmartPointer<vtkActor> bandedContourActor;
    vtkSmartPointer<vtkMaskPoints> vectorMask;
    vtkSmartPointer<vtkArrowSource> arrowSource;
    vtkSmartPointer<vtkGlyph3D> glyph;
    vtkSmartPointer<vtkDataSet> streamlinePointData;
    vtkSmartPointer<vtkLineSource> streamlineSeeds;
    vtkSmartPointer<vtkStreamTracer> streamTracer;
    vtkSmartPointer<vtkTubeFilter> streamlineTube;

    QString caseDirectory;
    QString markerFile;
    QStringList availableFields;
    QStringList availablePatches;
    std::vector<double> availableTimes;
    double latestTime = 0.0;
    double selectedTime = 0.0;
    double domainBounds[6] = {0.0, 1.0, 0.0, 1.0, 0.0, 0.0};
    int sliceNormalAxis = 2;
    quint64 requestGeneration = 0;
    bool loading = false;
    bool hasCase = false;
    bool isTwoDimensional = false;
    bool loadedPatchesOnly = false;
    bool hasLoadedSnapshot = false;
    bool pendingRead = false;
    bool pendingLatest = false;
    bool pendingRefreshTimeList = false;
    bool hasConfiguredCamera = false;
    double pendingTime = 0.0;
    std::optional<std::pair<double, double>> manualScalarRange;

    void setStatus(const QString& text)
    {
        if (statusLabel != nullptr) statusLabel->setText(text);
    }

    bool usesMidPlaneSlice() const
    {
        if (representationSelector == nullptr) return false;
        const QString representation = representationSelector->currentData().toString();
        return representation == QStringLiteral("slice")
            || representation == QStringLiteral("sliceContours");
    }

    vtkDataSet* displayPointData()
    {
        if (usesMidPlaneSlice() && preparedSlicePointData != nullptr) return preparedSlicePointData;
        if (surfaceOnlyCheck == nullptr || surfaceOnlyCheck->isChecked() || internalDataSet == nullptr
            || preparedInternalPointData == nullptr)
            return preparedSurfacePointData;
        return preparedInternalPointData;
    }

    const DataSetStatistics& displayStatistics() const
    {
        if (usesMidPlaneSlice() && preparedSlicePointData != nullptr) return sliceStatistics;
        if (surfaceOnlyCheck != nullptr && !surfaceOnlyCheck->isChecked()
            && preparedInternalPointData != nullptr) return internalStatistics;
        return surfaceStatistics;
    }

    void applyVisualizationQuality()
    {
        if (caseActor == nullptr || renderWindow == nullptr) return;
        const QString quality = visualizationQualitySelector != nullptr
            ? visualizationQualitySelector->currentData().toString() : QStringLiteral("balanced");
        int cloudPoints = 18000;
        double interactionRate = 20.0;
        double stillRate = 8.0;
        if (quality == QStringLiteral("performance")) {
            cloudPoints = 6000;
            interactionRate = 30.0;
            stillRate = 6.0;
        } else if (quality == QStringLiteral("high")) {
            cloudPoints = 45000;
            interactionRate = 12.0;
            stillRate = 4.0;
        }
        caseActor->SetNumberOfCloudPoints(cloudPoints);
        if (auto* interactor = renderWindow->GetInteractor()) {
            interactor->SetDesiredUpdateRate(interactionRate);
            interactor->SetStillUpdateRate(stillRate);
        }
        caseActor->GetProperty()->SetPointSize(quality == QStringLiteral("performance") ? 3.0 : 2.0);
        renderWindow->Render();
    }

    void setSliceDisplayAvailability(bool available)
    {
        if (representationSelector == nullptr) return;
        auto* model = qobject_cast<QStandardItemModel*>(representationSelector->model());
        if (model == nullptr) return;
        for (const QString& key : {QStringLiteral("slice"), QStringLiteral("sliceContours")}) {
            const int index = representationSelector->findData(key);
            if (index >= 0 && model->item(index) != nullptr) model->item(index)->setEnabled(available);
        }
        if (!available && usesMidPlaneSlice()) {
            const int surfaceIndex = representationSelector->findData(QStringLiteral("surface"));
            if (surfaceIndex >= 0) representationSelector->setCurrentIndex(surfaceIndex);
        }
    }

    void setDarkTheme(bool dark)
    {
        if (renderer == nullptr) return;
        if (dark) {
            renderer->SetBackground(0.105, 0.105, 0.105);
            if (vectorActor != nullptr) vectorActor->GetProperty()->SetColor(0.92, 0.92, 0.92);
            if (streamlineActor != nullptr) streamlineActor->GetProperty()->SetColor(1.0, 0.83, 0.28);
        } else {
            renderer->SetBackground(0.94, 0.96, 0.98);
            if (vectorActor != nullptr) vectorActor->GetProperty()->SetColor(0.12, 0.18, 0.24);
            if (streamlineActor != nullptr) streamlineActor->GetProperty()->SetColor(0.10, 0.18, 0.32);
        }
        if (renderWindow != nullptr) renderWindow->Render();
    }

    vtkDataSet* resultInternalDataSet() const
    {
        if (caseData == nullptr) return nullptr;
        vtkSmartPointer<vtkCompositeDataIterator> iterator;
        iterator.TakeReference(caseData->NewIterator());
        iterator->SkipEmptyNodesOn();
        // vtkOpenFOAMReader emits internalMesh before patch datasets. Prefer a
        // volume grid; if the reader presents a genuine 2D dataset, accept it.
        vtkDataSet* firstDataSet = nullptr;
        for (iterator->InitTraversal(); !iterator->IsDoneWithTraversal(); iterator->GoToNextItem()) {
            auto* dataset = vtkDataSet::SafeDownCast(iterator->GetCurrentDataObject());
            if (dataset == nullptr || dataset->GetNumberOfCells() == 0) continue;
            if (firstDataSet == nullptr) firstDataSet = dataset;
            if (vtkUnstructuredGrid::SafeDownCast(dataset) != nullptr) return dataset;
        }
        return firstDataSet;
    }

    void resetCamera()
    {
        if (renderer == nullptr) return;
        renderer->ResetCamera();
        renderer->ResetCameraClippingRange();
        if (renderWindow != nullptr) renderWindow->Render();
    }

    void applyCameraPreset(const QString& preset)
    {
        if (renderer == nullptr) return;
        double bounds[6];
        renderer->ComputeVisiblePropBounds(bounds);
        if (bounds[0] > bounds[1] || bounds[2] > bounds[3] || bounds[4] > bounds[5]) return;
        const double center[3] = {
            (bounds[0] + bounds[1]) * 0.5,
            (bounds[2] + bounds[3]) * 0.5,
            (bounds[4] + bounds[5]) * 0.5
        };
        const double span = std::max({bounds[1] - bounds[0], bounds[3] - bounds[2],
                                      bounds[5] - bounds[4], 1.0e-6});
        const double distance = span * 2.8;
        double direction[3] = {1.0, 1.0, 1.0};
        double viewUp[3] = {0.0, 0.0, 1.0};
        if (preset == QStringLiteral("+X")) { direction[0] = 1.0; direction[1] = 0.0; direction[2] = 0.0; }
        else if (preset == QStringLiteral("-X")) { direction[0] = -1.0; direction[1] = 0.0; direction[2] = 0.0; }
        else if (preset == QStringLiteral("+Y")) { direction[0] = 0.0; direction[1] = 1.0; direction[2] = 0.0; }
        else if (preset == QStringLiteral("-Y")) { direction[0] = 0.0; direction[1] = -1.0; direction[2] = 0.0; }
        else if (preset == QStringLiteral("Top +Z")) {
            direction[0] = 0.0; direction[1] = 0.0; direction[2] = 1.0;
            viewUp[0] = 0.0; viewUp[1] = 1.0; viewUp[2] = 0.0;
        } else if (preset == QStringLiteral("Bottom -Z")) {
            direction[0] = 0.0; direction[1] = 0.0; direction[2] = -1.0;
            viewUp[0] = 0.0; viewUp[1] = 1.0; viewUp[2] = 0.0;
        }
        const double norm = std::sqrt(direction[0] * direction[0]
                                    + direction[1] * direction[1]
                                    + direction[2] * direction[2]);
        for (double& component : direction) component /= norm;
        auto* camera = renderer->GetActiveCamera();
        camera->SetFocalPoint(center);
        camera->SetPosition(center[0] + direction[0] * distance,
                            center[1] + direction[1] * distance,
                            center[2] + direction[2] * distance);
        camera->SetViewUp(viewUp);
        camera->OrthogonalizeViewUp();
        camera->ParallelProjectionOn();
        renderer->ResetCameraClippingRange();
        if (renderWindow != nullptr) renderWindow->Render();
    }

    void updateColourMap()
    {
        if (lookupTable == nullptr || colourMapSelector == nullptr) return;
        const QString map = colourMapSelector->currentData().toString();
        lookupTable->SetNumberOfTableValues(256);
        lookupTable->SetRampToLinear();
        if (map == QStringLiteral("grayscale")) {
            lookupTable->SetHueRange(0.0, 0.0);
            lookupTable->SetSaturationRange(0.0, 0.0);
            lookupTable->SetValueRange(0.05, 1.0);
        } else if (map == QStringLiteral("paraview-bwr")) {
            // Diverging three-stop blue-white-red map for phase fractions.
            // The fixed midpoint makes the alpha=0.5 interface easy to read.
            constexpr double blue[3] = {0.230, 0.299, 0.754};
            constexpr double white[3] = {0.965, 0.965, 0.965};
            constexpr double red[3] = {0.706, 0.016, 0.150};
            for (int index = 0; index < 256; ++index) {
                const double position = static_cast<double>(index) / 255.0;
                const bool lowerHalf = position <= 0.5;
                const double fraction = lowerHalf ? position * 2.0 : (position - 0.5) * 2.0;
                const double* first = lowerHalf ? blue : white;
                const double* last = lowerHalf ? white : red;
                lookupTable->SetTableValue(index,
                    first[0] + (last[0] - first[0]) * fraction,
                    first[1] + (last[1] - first[1]) * fraction,
                    first[2] + (last[2] - first[2]) * fraction, 1.0);
            }
        } else if (map == QStringLiteral("blue-red")) {
            lookupTable->SetHueRange(0.667, 0.0);
            lookupTable->SetSaturationRange(0.82, 0.95);
            lookupTable->SetValueRange(0.95, 0.88);
        } else {
            lookupTable->SetHueRange(0.667, 0.0);
            lookupTable->SetSaturationRange(1.0, 1.0);
            lookupTable->SetValueRange(1.0, 1.0);
        }
        lookupTable->Build();
    }

    void updateVectorScale()
    {
        // Glyphs are sampled from the interior volume, not from the extracted
        // exterior skin. A no-slip wall can have U ~= 0 everywhere on that
        // skin, making surface-based velocity glyphs appear blank.
        vtkDataSet* activePointData = preparedInternalPointData;
        if (glyph == nullptr || activePointData == nullptr || vectorScale == nullptr || fieldSelector == nullptr) return;
        QString vectorName = fieldSelector->currentData().toString();
        if (vectorName.isEmpty() || (!vectorName.startsWith(QStringLiteral("U.")) && vectorName != QStringLiteral("U"))) {
            vectorName = availableFields.contains(QStringLiteral("U")) ? QStringLiteral("U")
                : [&]() { for (const auto& candidate : availableFields)
                    if (candidate.startsWith(QStringLiteral("U."))) return candidate;
                    return QString{}; }();
        }
        const QByteArray vectorNameBytes = vectorName.toUtf8();
        vtkDataArray* velocity = activePointData->GetPointData() != nullptr
            ? activePointData->GetPointData()->GetArray(vectorNameBytes.constData()) : nullptr;
        if (velocity == nullptr || velocity->GetNumberOfComponents() < 3) return;
        const auto magnitudeName = vectorName.toStdString() + "_Magnitude";
        const auto& ranges = internalStatistics.pointScalarRanges;
        const auto magnitudeRange = ranges.find(magnitudeName);
        if (magnitudeRange == ranges.end()) return;
        const double maxSpeed = std::max(std::abs(magnitudeRange->second[1]), 1.0e-12);
        const double diagonal = std::sqrt(
            std::pow(domainBounds[1] - domainBounds[0], 2.0)
          + std::pow(domainBounds[3] - domainBounds[2], 2.0)
          + std::pow(domainBounds[5] - domainBounds[4], 2.0));
        glyph->SetScaleFactor(std::max(diagonal, 1.0e-12) * vectorScale->value() / maxSpeed);
        if (renderWindow != nullptr) renderWindow->Render();
    }

    void updateStreamlineSeeds()
    {
        if (streamlineSeeds == nullptr || streamlineLength == nullptr
            || seedXFraction == nullptr || seedSpanStart == nullptr || seedSpanEnd == nullptr
            || streamlineDirection == nullptr) return;
        const double xSpan = std::max(domainBounds[1] - domainBounds[0], 1.0e-9);
        const double ySpan = std::max(domainBounds[3] - domainBounds[2], 1.0e-9);
        const double z = (domainBounds[4] + domainBounds[5]) * 0.5;
        const double x = domainBounds[0] + seedXFraction->value() * xSpan;
        const double y0 = domainBounds[2] + seedSpanStart->value() * ySpan;
        const double y1 = domainBounds[2] + seedSpanEnd->value() * ySpan;
        streamlineSeeds->SetPoint1(x, y0, z);
        streamlineSeeds->SetPoint2(x, y1, z);
        streamlineSeeds->SetResolution(20);
        if (streamTracer != nullptr) {
            const double diagonal = std::sqrt(xSpan * xSpan + ySpan * ySpan
                + std::pow(std::max(domainBounds[5] - domainBounds[4], 0.0), 2.0));
            streamTracer->SetMaximumPropagation(std::max(diagonal * streamlineLength->value(), 1.0e-8));
            if (streamlineDirection->currentData().toString() == QStringLiteral("backward")) {
                streamTracer->SetIntegrationDirectionToBackward();
            } else if (streamlineDirection->currentData().toString() == QStringLiteral("both")) {
                streamTracer->SetIntegrationDirectionToBoth();
            } else {
                streamTracer->SetIntegrationDirectionToForward();
            }
            streamTracer->Update();
        }
        if (renderWindow != nullptr) renderWindow->Render();
    }

    void configureFieldSelectorForMode()
    {
        if (fieldSelector == nullptr || fieldCaption == nullptr) return;
        const QString previous = fieldSelector->currentData().toString();
        const QSignalBlocker blocker(fieldSelector);
        fieldSelector->clear();
        QString preferred;
        if (workspaceMode == QStringLiteral("pressure")) {
            fieldCaption->setText(QStringLiteral("Pressure field:"));
            if (availableFields.contains(QStringLiteral("p")))
                fieldSelector->addItem(QStringLiteral("Pressure p"), QStringLiteral("p"));
            if (availableFields.contains(QStringLiteral("p_rgh")))
                fieldSelector->addItem(QStringLiteral("Modified pressure p_rgh"), QStringLiteral("p_rgh"));
            preferred = (previous == QStringLiteral("p") || previous == QStringLiteral("p_rgh"))
                ? previous : (availableFields.contains(QStringLiteral("p")) ? QStringLiteral("p") : QStringLiteral("p_rgh"));
            fieldCaption->setVisible(true);
            fieldSelector->setVisible(true);
        } else if (workspaceMode == QStringLiteral("phaseFraction")) {
            fieldCaption->setText(QStringLiteral("Phase fraction field:"));
            for (const QString& field : availableFields) {
                if (field.startsWith(QStringLiteral("alpha.")))
                    fieldSelector->addItem(QStringLiteral("Volume fraction α — %1").arg(field), field);
            }
            preferred = previous.startsWith(QStringLiteral("alpha.")) ? previous
                : (fieldSelector->count() > 0 ? fieldSelector->itemData(0).toString() : QString{});
            fieldCaption->setVisible(true);
            fieldSelector->setVisible(true);
        } else if (workspaceMode == QStringLiteral("velocityComponents")) {
            fieldCaption->setText(QStringLiteral("Velocity component:"));
            QStringList velocityFields;
            for (const QString& field : availableFields)
                if (field == QStringLiteral("U") || field.startsWith(QStringLiteral("U."))) velocityFields.append(field);
            for (const QString& field : velocityFields) {
                fieldSelector->addItem(QStringLiteral("%1 — X component").arg(field), field + QStringLiteral("_X"));
                fieldSelector->addItem(QStringLiteral("%1 — Y component").arg(field), field + QStringLiteral("_Y"));
                fieldSelector->addItem(QStringLiteral("%1 — Z component").arg(field), field + QStringLiteral("_Z"));
            }
            const QString defaultVelocity = velocityFields.contains(QStringLiteral("U")) ? QStringLiteral("U")
                : (velocityFields.isEmpty() ? QString{} : velocityFields.front());
            preferred = (previous.endsWith(QStringLiteral("_X")) || previous.endsWith(QStringLiteral("_Y"))
                || previous.endsWith(QStringLiteral("_Z"))) ? previous : defaultVelocity + QStringLiteral("_X");
            fieldCaption->setVisible(true);
            fieldSelector->setVisible(true);
        } else if (workspaceMode == QStringLiteral("velocity")) {
            fieldCaption->setText(QStringLiteral("Velocity field:"));
            for (const QString& field : availableFields) {
                if (field == QStringLiteral("U") || field.startsWith(QStringLiteral("U.")))
                    fieldSelector->addItem(field == QStringLiteral("U")
                        ? QStringLiteral("Velocity magnitude |U|")
                        : QStringLiteral("Phase velocity magnitude |%1|").arg(field), field);
            }
            preferred = (previous == QStringLiteral("U") || previous.startsWith(QStringLiteral("U.")))
                ? previous : (fieldSelector->count() > 0 ? fieldSelector->itemData(0).toString() : QString{});
            fieldCaption->setVisible(true);
            fieldSelector->setVisible(true);
        } else if (workspaceMode == QStringLiteral("scalarField")) {
            fieldCaption->setText(QStringLiteral("Scalar field:"));
            for (const QString& field : availableFields) {
                if (field == QStringLiteral("k") || field == QStringLiteral("epsilon")
                    || field == QStringLiteral("omega") || field == QStringLiteral("nut")
                    || field == QStringLiteral("nuTilda") || field == QStringLiteral("rho")
                    || field == QStringLiteral("T")
                    || field.startsWith(QStringLiteral("e.")) || field.startsWith(QStringLiteral("T."))
                    || field.startsWith(QStringLiteral("rho.")) || field.startsWith(QStringLiteral("k."))
                    || field.startsWith(QStringLiteral("epsilon.")) || field.startsWith(QStringLiteral("omega."))
                    || field.startsWith(QStringLiteral("nut.")) || field.startsWith(QStringLiteral("nuTilda.")))
                    fieldSelector->addItem(fieldTitle(field), field);
            }
            preferred = previous;
            if (preferred.isEmpty() || fieldSelector->findData(preferred) < 0)
                preferred = fieldSelector->count() > 0 ? fieldSelector->itemData(0).toString() : QString{};
            fieldCaption->setVisible(true);
            fieldSelector->setVisible(true);
        } else {
            // Vector and streamline views use an actual phase velocity vector.
            // Keep the vector field selector visible when a case has multiple phases.
            for (const QString& field : availableFields) {
                if (field == QStringLiteral("U") || field.startsWith(QStringLiteral("U.")))
                    fieldSelector->addItem(field == QStringLiteral("U")
                        ? QStringLiteral("Velocity vector U") : QStringLiteral("Phase velocity vector %1").arg(field), field);
            }
            preferred = (previous == QStringLiteral("U") || previous.startsWith(QStringLiteral("U.")))
                ? previous : (fieldSelector->count() > 0 ? fieldSelector->itemData(0).toString() : QString{});
            fieldCaption->setText(QStringLiteral("Vector field:"));
            fieldCaption->setVisible(fieldSelector->count() > 1);
            fieldSelector->setVisible(fieldSelector->count() > 1);
        }
        const int index = fieldSelector->findData(preferred);
        if (index >= 0) fieldSelector->setCurrentIndex(index);
    }

    void updateField()
    {
        if (caseMapper == nullptr || fieldSelector == nullptr) return;
        vtkDataSet* fieldPointData = displayPointData();
        if (fieldPointData == nullptr) return;
        caseMapper->SetInputData(fieldPointData);
        if (contourFilter != nullptr) contourFilter->SetInputData(fieldPointData);
        if (vectorMask != nullptr) vectorMask->SetInputData(fieldPointData);
        const QString key = fieldSelector->currentData().toString();
        const QString arrayName = fieldArrayName(key);
        const QString title = fieldTitle(key);
        bandedContourValid = false;
        auto* pointData = fieldPointData->GetPointData();
        auto* cellData = fieldPointData->GetCellData();
        vtkDataArray* pointArray = pointData != nullptr
            ? pointData->GetArray(arrayName.toUtf8().constData()) : nullptr;
        vtkDataArray* cellArray = cellData != nullptr
            ? cellData->GetArray(key.toUtf8().constData()) : nullptr;

        const bool vectorWorkspace = workspaceMode == QStringLiteral("vectors")
            || workspaceMode == QStringLiteral("streamlines");
        if (vectorWorkspace) {
            // Do not silently draw boundary-surface arrows as if they were an
            // interior velocity field. The full-volume point data is prepared
            // asynchronously by requestInternalRepresentation().
            vtkDataSet* vectorData = preparedInternalPointData;
            if (vectorData == nullptr) {
                scalarFieldValid = false;
                if (vectorActor != nullptr) vectorActor->SetVisibility(false);
                if (streamlineActor != nullptr) streamlineActor->SetVisibility(false);
                setStatus(internalPreparationPending
                    ? QStringLiteral("Preparing the full internal-mesh velocity field for vector visualization…")
                    : QStringLiteral("Vector visualization requires the prepared internal-mesh velocity field. Enable the vector view to prepare it."));
                if (renderWindow != nullptr) renderWindow->Render();
                return;
            }
            const QByteArray vectorName = key.toUtf8();
            vtkDataArray* selectedVector = vectorData->GetPointData() != nullptr
                ? vectorData->GetPointData()->GetArray(vectorName.constData()) : nullptr;
            if (selectedVector == nullptr || selectedVector->GetNumberOfComponents() < 3
                || selectedVector->GetNumberOfTuples() == 0) {
                scalarFieldValid = false;
                if (vectorActor != nullptr) vectorActor->SetVisibility(false);
                if (streamlineActor != nullptr) streamlineActor->SetVisibility(false);
                setStatus(QStringLiteral("Selected phase velocity vector %1 is not available as a three-component point field.")
                    .arg(key));
                if (renderWindow != nullptr) renderWindow->Render();
                return;
            }
            if (glyph != nullptr) {
                if (vectorMask != nullptr) vectorMask->SetInputData(vectorData);
                glyph->SetInputArrayToProcess(1, 0, 0,
                    vtkDataObject::FIELD_ASSOCIATION_POINTS, vectorName.constData());
                glyph->Update();
            }
            if (streamTracer != nullptr) {
                streamTracer->SetInputData(vectorData);
                streamTracer->SetInputArrayToProcess(0, 0, 0,
                    vtkDataObject::FIELD_ASSOCIATION_POINTS, vectorName.constData());
                streamTracer->Update();
            }
            scalarFieldValid = false;
            bandedContourValid = false;
            // Interior glyphs and streamlines otherwise sit behind the opaque
            // exterior mesh skin. Keep the geometry as a translucent spatial
            // reference in vector workspaces; scalar workspaces restore full
            // opacity below.
            if (caseActor != nullptr) caseActor->GetProperty()->SetOpacity(0.20);
            caseMapper->ScalarVisibilityOff();
            if (scalarBar != nullptr) scalarBar->SetVisibility(false);
            if (contourActor != nullptr) contourActor->SetVisibility(false);
            if (bandedContourActor != nullptr) bandedContourActor->SetVisibility(false);
            updateVectorScale();
            updateRepresentation();
            setStatus(QStringLiteral("Displaying vector field %1 from the selected OpenFOAM time.").arg(key));
            if (renderWindow != nullptr) renderWindow->Render();
            return;
        }

        if (caseActor != nullptr) caseActor->GetProperty()->SetOpacity(1.0);
        int renderAssociation = vtkDataObject::FIELD_ASSOCIATION_POINTS;
        vtkDataArray* scalarArray = pointArray;
        QString renderArrayName = arrayName;
        if (scalarArray == nullptr && cellArray != nullptr) {
            scalarArray = cellArray;
            renderAssociation = vtkDataObject::FIELD_ASSOCIATION_CELLS;
            renderArrayName = key;
        }
        if (scalarArray == nullptr || scalarArray->GetNumberOfComponents() != 1) {
            scalarFieldValid = false;
            contourCellToPointData = nullptr;
            bandedContourValid = false;
            setStatus(QStringLiteral("Selected scalar %1 is not available as a one-component point or cell array in this result snapshot. The renderer will not substitute another field or a vector component.").arg(title));
            caseMapper->ScalarVisibilityOff();
            if (scalarBar != nullptr) scalarBar->SetVisibility(false);
            if (contourActor != nullptr) contourActor->SetVisibility(false);
            if (bandedContourActor != nullptr) bandedContourActor->SetVisibility(false);
            if (renderWindow != nullptr) renderWindow->Render();
            return;
        }

        // Some VTK filter versions inspect the active point scalars even when
        // an explicit array selection is supplied. Make the selected scalar
        // active before contouring, especially for derived U_Magnitude/U_X/Y/Z
        // arrays that vtkCellDataToPointData does not create itself.
        if (renderAssociation == vtkDataObject::FIELD_ASSOCIATION_POINTS
            && pointData != nullptr) {
            const QByteArray activeName = renderArrayName.toUtf8();
            pointData->SetActiveScalars(activeName.constData());
            pointData->Modified();
        }

        scalarFieldValid = true;
        caseMapper->ScalarVisibilityOn();
        if (renderAssociation == vtkDataObject::FIELD_ASSOCIATION_POINTS) {
            caseMapper->SetScalarModeToUsePointFieldData();
        } else {
            caseMapper->SetScalarModeToUseCellFieldData();
        }
        const QByteArray renderArrayNameBytes = renderArrayName.toUtf8();
        caseMapper->SelectColorArray(renderArrayNameBytes.constData());

        double dataRange[2] = {0.0, 1.0};
        const auto& statistics = displayStatistics();
        const auto& rangeMap = renderAssociation == vtkDataObject::FIELD_ASSOCIATION_POINTS
            ? statistics.pointScalarRanges : statistics.cellScalarRanges;
        const std::string rangeKey = renderArrayName.toStdString();
        const auto range = rangeMap.find(rangeKey);
        if (range == rangeMap.end()) {
            scalarFieldValid = false;
            contourCellToPointData = nullptr;
            bandedContourValid = false;
            setStatus(QStringLiteral("Selected scalar %1 has no finite precomputed range in this result snapshot. The previous valid frame remains available.").arg(title));
            caseMapper->ScalarVisibilityOff();
            if (scalarBar != nullptr) scalarBar->SetVisibility(false);
            if (contourActor != nullptr) contourActor->SetVisibility(false);
            if (bandedContourActor != nullptr) bandedContourActor->SetVisibility(false);
            if (renderWindow != nullptr) renderWindow->Render();
            return;
        }
        dataRange[0] = range->second[0];
        dataRange[1] = range->second[1];
        const bool phaseFractionField = key.startsWith(QStringLiteral("alpha."));
        const bool automaticRange = autoRangeCheck != nullptr && autoRangeCheck->isChecked();
        if (automaticRange) {
            manualScalarRange.reset();
            // VOF and Eulerian volume fractions are bounded to [0,1]. Use a
            // stable range across timesteps so the interface colour does not
            // drift when a frame contains only one phase.
            if (phaseFractionField) {
                dataRange[0] = 0.0;
                dataRange[1] = 1.0;
            }
        } else if (manualScalarRange.has_value()) {
            dataRange[0] = manualScalarRange->first;
            dataRange[1] = manualScalarRange->second;
        }
        if (std::abs(dataRange[1] - dataRange[0]) < 1.0e-14) {
            const double delta = std::max(1.0, std::abs(dataRange[0]) * 1.0e-6);
            dataRange[0] -= 0.5 * delta;
            dataRange[1] += 0.5 * delta;
        }
        lookupTable->SetRange(dataRange);
        updateColourMap();
        lookupTable->SetRange(dataRange);
        lookupTable->Build();
        caseMapper->SetLookupTable(lookupTable);
        caseMapper->SetScalarRange(dataRange);
        if (scalarBar != nullptr) {
            scalarBar->SetTitle(title.toUtf8().constData());
            scalarBar->SetVisibility(legendCheck != nullptr && legendCheck->isChecked());
        }

        const QString selectedRepresentation = representationSelector != nullptr
            ? representationSelector->currentData().toString() : QStringLiteral("surface");
        const bool contourRequested = selectedRepresentation == QStringLiteral("contours")
            || selectedRepresentation == QStringLiteral("sliceContours");
        if (contourRequested) {
            const QByteArray selectedRenderArrayBytes = renderArrayName.toUtf8();
            if (contourFilter != nullptr) {
                contourFilter->SetInputArrayToProcess(0, 0, 0, renderAssociation,
                                                      selectedRenderArrayBytes.constData());
                const int count = contourLevels != nullptr ? contourLevels->value() : 12;
                contourFilter->GenerateValues(count, dataRange);
                contourFilter->Update();
            }

            // vtkBandedPolyDataContourFilter requires point-associated scalars.
            // When the selected field is only present as cell data, explicitly map
            // that selected cell array to points and use its converted output.
            vtkDataArray* bandedPointArray = pointArray;
            QByteArray bandedArrayNameBytes = arrayName.toUtf8();
            if (pointArray == nullptr && cellArray != nullptr) {
                contourCellToPointData = vtkSmartPointer<vtkCellDataToPointData>::New();
                contourCellToPointData->SetInputData(fieldPointData);
                contourCellToPointData->PassCellDataOn();
                contourCellToPointData->Update();
                auto* convertedPointData = contourCellToPointData->GetOutput() != nullptr
                    ? contourCellToPointData->GetOutput()->GetPointData() : nullptr;
                bandedPointArray = convertedPointData != nullptr
                    ? convertedPointData->GetArray(key.toUtf8().constData()) : nullptr;
                bandedArrayNameBytes = key.toUtf8();
                if (convertedPointData != nullptr && bandedPointArray != nullptr) {
                    convertedPointData->SetActiveScalars(bandedArrayNameBytes.constData());
                    convertedPointData->Modified();
                }
                if (bandedContourFilter != nullptr && contourCellToPointData != nullptr) {
                    bandedContourFilter->SetInputConnection(contourCellToPointData->GetOutputPort());
                }
            } else {
                contourCellToPointData = nullptr;
                if (bandedContourFilter != nullptr) {
                    bandedContourFilter->SetInputData(fieldPointData);
                }
            }

            const bool bandedScalarValid = bandedPointArray != nullptr
                && bandedPointArray->GetNumberOfComponents() == 1
                && bandedPointArray->GetNumberOfTuples() > 0;
            if (bandedContourFilter != nullptr && bandedContourMapper != nullptr && bandedScalarValid) {
                const vtkIdType expectedPointTuples = contourCellToPointData != nullptr
                    && contourCellToPointData->GetOutput() != nullptr
                    ? contourCellToPointData->GetOutput()->GetNumberOfPoints()
                    : fieldPointData->GetNumberOfPoints();
                if (bandedPointArray->GetNumberOfTuples() != expectedPointTuples) {
                    bandedContourValid = false;
                    if (bandedContourActor != nullptr) bandedContourActor->SetVisibility(false);
                    setStatus(QStringLiteral("The selected field has an invalid point-data tuple count for filled contours. The scalar surface view remains available."));
                    updateRepresentation();
                    return;
                }
                bandedContourFilter->SetInputArrayToProcess(
                    0, 0, 0, vtkDataObject::FIELD_ASSOCIATION_POINTS,
                    bandedArrayNameBytes.constData());
                const int bands = contourLevels != nullptr ? contourLevels->value() : 12;
                bandedContourFilter->SetScalarModeToValue();
                bandedContourFilter->GenerateValues(std::max(2, bands + 1), dataRange);
                bandedContourFilter->GenerateContourEdgesOff();
                bandedContourFilter->Update();
                bandedContourMapper->SetLookupTable(lookupTable);
                bandedContourMapper->SetScalarModeToUseCellData();
                bandedContourMapper->SetColorModeToMapScalars();
                bandedContourMapper->SetScalarRange(dataRange);
                bandedContourMapper->UseLookupTableScalarRangeOff();
                bandedContourMapper->ScalarVisibilityOn();
                bandedContourValid = true;
            } else {
                bandedContourValid = false;
                if (bandedContourActor != nullptr) bandedContourActor->SetVisibility(false);
                setStatus(QStringLiteral(
                    "The selected field is available for surface colouring, but no point-associated scalar could be supplied to the filled-contour filter. Try refreshing the selected time or inspect the field association."));
            }
        } else {
            // Surface colouring is the common live mode. Do not run contour and
            // band-generation filters for every incoming time unless requested.
            contourCellToPointData = nullptr;
            bandedContourValid = false;
            if (contourActor != nullptr) contourActor->SetVisibility(false);
            if (bandedContourActor != nullptr) bandedContourActor->SetVisibility(false);
        }

        if (rangeMinimum != nullptr) {
            const QSignalBlocker minBlocker(rangeMinimum);
            const QSignalBlocker maxBlocker(rangeMaximum);
            rangeMinimum->setText(QString::number(dataRange[0], 'g', 8));
            rangeMaximum->setText(QString::number(dataRange[1], 'g', 8));
        }
        updateRepresentation();
        updateVectorScale();
    }

    void updateRepresentation()
    {
        if (caseActor == nullptr || representationSelector == nullptr) return;
        const QString representation = representationSelector->currentData().toString();
        const bool patchesOnly = representation == QStringLiteral("patches");
        const bool filledContours = (representation == QStringLiteral("contours")
            || representation == QStringLiteral("sliceContours")) && scalarFieldValid
            && bandedContourValid && bandedContourActor != nullptr;
        caseActor->SetVisibility(!filledContours);
        if (representation == QStringLiteral("wireframe") || patchesOnly) {
            caseActor->GetProperty()->SetRepresentationToWireframe();
            caseActor->GetProperty()->SetLineWidth(patchesOnly ? 2.0 : 1.0);
        } else {
            caseActor->GetProperty()->SetRepresentationToSurface();
        }
        if (contourActor != nullptr) {
            // The legacy contour actor is retained for any future isoline-only view;
            // the Filled contours mode now uses actual band polygons below.
            contourActor->SetVisibility(false);
        }
        if (bandedContourActor != nullptr) bandedContourActor->SetVisibility(filledContours);
        if (vectorActor != nullptr) {
            const bool hasVector = std::any_of(availableFields.begin(), availableFields.end(), [](const QString& field) {
                return field == QStringLiteral("U") || field.startsWith(QStringLiteral("U."));
            });
            vectorActor->SetVisibility(!patchesOnly && vectorsCheck != nullptr && vectorsCheck->isChecked() && hasVector);
        }
        if (streamlineActor != nullptr) {
            streamlineActor->SetVisibility(!patchesOnly && streamlinesCheck != nullptr && streamlinesCheck->isChecked()
                && streamTracer != nullptr);
        }
        if (renderWindow != nullptr) renderWindow->Render();
    }

    void clearCaseActors()
    {
        if (renderer != nullptr) {
            if (caseActor != nullptr) renderer->RemoveActor(caseActor);
            if (contourActor != nullptr) renderer->RemoveActor(contourActor);
            if (bandedContourActor != nullptr) renderer->RemoveActor(bandedContourActor);
            if (vectorActor != nullptr) renderer->RemoveActor(vectorActor);
            if (streamlineActor != nullptr) renderer->RemoveActor(streamlineActor);
            if (scalarBar != nullptr) renderer->RemoveActor2D(scalarBar);
        }
        caseActor = nullptr;
        contourActor = nullptr;
        bandedContourActor = nullptr;
        vectorActor = nullptr;
        streamlineActor = nullptr;
        scalarBar = nullptr;
        caseData = nullptr;
        preparedSurfaceGeometry = nullptr;
        preparedSurfacePointData = nullptr;
        preparedSlicePointData = nullptr;
        preparedInternalPointData = nullptr;
        surfaceStatistics = {};
        sliceStatistics = {};
        internalStatistics = {};
        internalPreparationPending = false;
        internalDataSet = nullptr;
        contourFilter = nullptr;
        bandedContourFilter = nullptr;
        bandedContourMapper = nullptr;
        vectorMask = nullptr;
        arrowSource = nullptr;
        glyph = nullptr;
        streamlinePointData = nullptr;
        streamlineSeeds = nullptr;
        streamTracer = nullptr;
        streamlineTube = nullptr;
        caseMapper = nullptr;
        contourMapper = nullptr;
        vectorMapper = nullptr;
        streamlineMapper = nullptr;
        lookupTable = nullptr;
        contourCellToPointData = nullptr;
        availableFields.clear();
        scalarFieldValid = false;
        bandedContourValid = false;
        setSliceDisplayAvailability(false);
    }

    void configureCasePipeline(bool resetCameraOnBuild)
    {
        if (caseData == nullptr || renderer == nullptr) return;
        const auto retainedData = caseData;
        const auto retainedSurfaceGeometry = preparedSurfaceGeometry;
        const auto retainedSurfacePointData = preparedSurfacePointData;
        const auto retainedSlicePointData = preparedSlicePointData;
        const auto retainedInternalPointData = preparedInternalPointData;
        const auto retainedSurfaceStatistics = surfaceStatistics;
        const auto retainedSliceStatistics = sliceStatistics;
        const auto retainedInternalStatistics = internalStatistics;
        const QStringList retainedFields = availableFields;
        clearCaseActors();
        caseData = retainedData;
        preparedSurfaceGeometry = retainedSurfaceGeometry;
        preparedSurfacePointData = retainedSurfacePointData;
        preparedSlicePointData = retainedSlicePointData;
        preparedInternalPointData = retainedInternalPointData;
        surfaceStatistics = retainedSurfaceStatistics;
        sliceStatistics = retainedSliceStatistics;
        internalStatistics = retainedInternalStatistics;
        availableFields = retainedFields;

        internalDataSet = resultInternalDataSet();
        if (preparedSurfacePointData == nullptr || preparedSurfacePointData->GetNumberOfPoints() == 0) {
            setStatus(QStringLiteral("The background reader did not provide a prepared exterior surface. The previous valid frame is retained."));
            return;
        }
        double surfaceBounds[6];
        preparedSurfacePointData->GetBounds(surfaceBounds);
        if (surfaceBounds[0] <= surfaceBounds[1] && surfaceBounds[2] <= surfaceBounds[3]
            && surfaceBounds[4] <= surfaceBounds[5]) {
            std::copy(surfaceBounds, surfaceBounds + 6, domainBounds);
        }
        setSliceDisplayAvailability(preparedSlicePointData != nullptr);
        if (preparedSlicePointData != nullptr && representationSelector != nullptr
            && representationSelector->currentData().toString() == QStringLiteral("surface")) {
            const int sliceIndex = representationSelector->findData(QStringLiteral("slice"));
            if (sliceIndex >= 0) representationSelector->setCurrentIndex(sliceIndex);
        }

        lookupTable = vtkSmartPointer<vtkLookupTable>::New();
        lookupTable->SetNumberOfTableValues(256);
        updateColourMap();

        caseMapper = vtkSmartPointer<vtkDataSetMapper>::New();
        caseMapper->SetInputData(preparedSurfacePointData);
        caseMapper->SetLookupTable(lookupTable);
        caseMapper->SetColorModeToMapScalars();
        caseMapper->SetScalarModeToUsePointFieldData();
        caseMapper->ScalarVisibilityOff();
        caseActor = vtkSmartPointer<vtkLODActor>::New();
        caseActor->SetMapper(caseMapper);
        caseActor->GetProperty()->SetInterpolationToPhong();
        caseActor->GetProperty()->SetSpecular(0.10);
        caseActor->GetProperty()->SetSpecularPower(18.0);
        renderer->AddActor(caseActor);
        applyVisualizationQuality();

        scalarBar = vtkSmartPointer<vtkScalarBarActor>::New();
        scalarBar->SetLookupTable(lookupTable);
        scalarBar->SetTitle("Field value");
        scalarBar->SetNumberOfLabels(6);
        scalarBar->SetWidth(0.09);
        scalarBar->SetHeight(0.58);
        scalarBar->SetPosition(0.89, 0.20);
        scalarBar->SetVisibility(legendCheck != nullptr && legendCheck->isChecked());
        renderer->AddActor2D(scalarBar);

        contourFilter = vtkSmartPointer<vtkContourFilter>::New();
        contourFilter->SetInputData(preparedSurfacePointData);
        contourFilter->SetNumberOfContours(contourLevels != nullptr ? contourLevels->value() : 12);
        contourMapper = vtkSmartPointer<vtkPolyDataMapper>::New();
        contourMapper->SetInputConnection(contourFilter->GetOutputPort());
        contourMapper->ScalarVisibilityOff();
        contourActor = vtkSmartPointer<vtkActor>::New();
        contourActor->SetMapper(contourMapper);
        contourActor->GetProperty()->SetColor(0.10, 0.13, 0.17);
        contourActor->GetProperty()->SetLineWidth(1.0);
        contourActor->GetProperty()->SetLighting(false);
        contourActor->SetVisibility(false);
        renderer->AddActor(contourActor);

        bandedContourFilter = vtkSmartPointer<vtkBandedPolyDataContourFilter>::New();
        bandedContourFilter->SetInputData(preparedSurfacePointData);
        bandedContourFilter->SetScalarModeToValue();
        bandedContourFilter->GenerateContourEdgesOff();
        bandedContourMapper = vtkSmartPointer<vtkPolyDataMapper>::New();
        bandedContourMapper->SetInputConnection(bandedContourFilter->GetOutputPort());
        bandedContourMapper->SetLookupTable(lookupTable);
        bandedContourMapper->SetScalarModeToUseCellData();
        bandedContourMapper->SetColorModeToMapScalars();
        bandedContourActor = vtkSmartPointer<vtkActor>::New();
        bandedContourActor->SetMapper(bandedContourMapper);
        bandedContourActor->GetProperty()->SetLighting(false);
        bandedContourActor->SetVisibility(false);
        renderer->AddActor(bandedContourActor);

        const QString vectorField = availableFields.contains(QStringLiteral("U"))
            ? QStringLiteral("U")
            : [&]() { for (const auto& candidate : availableFields) if (candidate.startsWith(QStringLiteral("U."))) return candidate; return QString{}; }();
        // Full-volume point interpolation is intentionally on demand. Build
        // vectors and streamlines only once the actual internal mesh is ready;
        // the exterior surface is not a substitute for the flow domain.
        if (!vectorField.isEmpty() && preparedInternalPointData != nullptr) {
            vectorMask = vtkSmartPointer<vtkMaskPoints>::New();
            vectorMask->SetInputData(preparedInternalPointData);
            vectorMask->SetMaximumNumberOfPoints(vectorSamples != nullptr ? vectorSamples->value() : 600);
            vectorMask->RandomModeOff();
            arrowSource = vtkSmartPointer<vtkArrowSource>::New();
            glyph = vtkSmartPointer<vtkGlyph3D>::New();
            glyph->SetInputConnection(vectorMask->GetOutputPort());
            glyph->SetSourceConnection(arrowSource->GetOutputPort());
            glyph->SetInputArrayToProcess(1, 0, 0, vtkDataObject::FIELD_ASSOCIATION_POINTS, vectorField.toUtf8().constData());
            glyph->SetVectorModeToUseVector();
            glyph->SetScaleModeToScaleByVector();
            glyph->OrientOn();
            vectorMapper = vtkSmartPointer<vtkPolyDataMapper>::New();
            vectorMapper->SetInputConnection(glyph->GetOutputPort());
            vectorMapper->ScalarVisibilityOff();
            vectorActor = vtkSmartPointer<vtkActor>::New();
            vectorActor->SetMapper(vectorMapper);
            vectorActor->GetProperty()->SetColor(0.12, 0.18, 0.24);
            vectorActor->SetVisibility(false);
            renderer->AddActor(vectorActor);
            updateVectorScale();

            vtkDataSet* internalData = preparedInternalPointData;
            if (internalData != nullptr) {
                streamlinePointData = internalData;
                vtkDataArray* velocity = internalData->GetPointData() != nullptr
                    ? internalData->GetPointData()->GetArray(vectorField.toUtf8().constData()) : nullptr;
                if (velocity != nullptr && velocity->GetNumberOfComponents() >= 3
                    && velocity->GetNumberOfTuples() > 0) {
                    streamlineSeeds = vtkSmartPointer<vtkLineSource>::New();
                    streamlineSeeds->SetPoint1(domainBounds[0] + 0.01 * (domainBounds[1] - domainBounds[0]),
                                               domainBounds[2] + 0.20 * (domainBounds[3] - domainBounds[2]),
                                               (domainBounds[4] + domainBounds[5]) * 0.5);
                    streamlineSeeds->SetPoint2(domainBounds[0] + 0.01 * (domainBounds[1] - domainBounds[0]),
                                               domainBounds[2] + 0.80 * (domainBounds[3] - domainBounds[2]),
                                               (domainBounds[4] + domainBounds[5]) * 0.5);
                    streamlineSeeds->SetResolution(20);
                    streamTracer = vtkSmartPointer<vtkStreamTracer>::New();
                    streamTracer->SetInputData(streamlinePointData);
                    streamTracer->SetSourceConnection(streamlineSeeds->GetOutputPort());
                    streamTracer->SetInputArrayToProcess(0, 0, 0,
                        vtkDataObject::FIELD_ASSOCIATION_POINTS, vectorField.toUtf8().constData());
                    streamTracer->SetIntegratorTypeToRungeKutta45();
                    streamTracer->SetIntegrationDirectionToForward();
                    const double xSpan = std::max(domainBounds[1] - domainBounds[0], 1.0e-9);
                    const double ySpan = std::max(domainBounds[3] - domainBounds[2], 1.0e-9);
                    const double zSpan = std::max(domainBounds[5] - domainBounds[4], 0.0);
                    const double diagonal = std::sqrt(xSpan * xSpan + ySpan * ySpan + zSpan * zSpan);
                    streamTracer->SetMaximumPropagation(std::max(diagonal * 8.0, 1.0e-8));
                    streamTracer->SetMaximumNumberOfSteps(2500);
                    streamTracer->SetInitialIntegrationStep(std::max(diagonal / 300.0, 1.0e-8));
                    streamTracer->SetMinimumIntegrationStep(std::max(diagonal / 30000.0, 1.0e-10));
                    streamTracer->SetMaximumIntegrationStep(std::max(diagonal / 40.0, 1.0e-7));
                    streamlineTube = vtkSmartPointer<vtkTubeFilter>::New();
                    streamlineTube->SetInputConnection(streamTracer->GetOutputPort());
                    streamlineTube->SetRadius(std::max(diagonal / 1200.0, 1.0e-9));
                    streamlineTube->SetNumberOfSides(8);
                    streamlineTube->CappingOn();
                    streamlineMapper = vtkSmartPointer<vtkPolyDataMapper>::New();
                    streamlineMapper->SetInputConnection(streamlineTube->GetOutputPort());
                    streamlineMapper->ScalarVisibilityOff();
                    streamlineActor = vtkSmartPointer<vtkActor>::New();
                    streamlineActor->SetMapper(streamlineMapper);
                    streamlineActor->GetProperty()->SetColor(0.10, 0.18, 0.32);
                    streamlineActor->GetProperty()->SetLineWidth(1.8);
                    streamlineActor->SetVisibility(false);
                    renderer->AddActor(streamlineActor);
                }
            }
        }

        updateField();
        if (!hasConfiguredCamera || resetCameraOnBuild) {
        if (isTwoDimensional && cameraSelector != nullptr) {
            const QSignalBlocker blocker(cameraSelector);
            const int topIndex = cameraSelector->findData(QStringLiteral("Top +Z"));
            if (topIndex >= 0) cameraSelector->setCurrentIndex(topIndex);
            applyCameraPreset(QStringLiteral("Top +Z"));
        } else {
            resetCamera();
        }
        hasConfiguredCamera = true;
        }
        updateRepresentation();
    }
};

ResultsViewport::ResultsViewport(QWidget* parent)
    : QWidget(parent), m_visualization(std::make_unique<VisualizationState>())
{
    setObjectName(QStringLiteral("resultsViewport"));
    setMinimumSize(560, 380);
    setAccessibleName(QStringLiteral("Embedded OpenFOAM CFD results viewport"));
    setAccessibleDescription(QStringLiteral("Embedded VTK viewport for two-dimensional and three-dimensional OpenFOAM results, pressure and velocity contours, vectors, streamlines, time selection and boundary patch visibility."));

    auto* root = new QVBoxLayout(this);
    root->setContentsMargins(7, 7, 7, 7);
    root->setSpacing(5);

    auto* primaryControls = new QHBoxLayout();
    primaryControls->setSpacing(6);
    m_visualization->fieldCaption = new QLabel(QStringLiteral("Field:"), this);
    primaryControls->addWidget(m_visualization->fieldCaption);
    m_visualization->fieldSelector = new QComboBox(this);
    m_visualization->fieldSelector->setObjectName(QStringLiteral("resultsFieldSelector"));
    m_visualization->fieldSelector->setMinimumWidth(160);
    primaryControls->addWidget(m_visualization->fieldSelector);

    primaryControls->addWidget(new QLabel(QStringLiteral("Time:"), this));
    m_visualization->timeSelector = new QComboBox(this);
    m_visualization->timeSelector->setObjectName(QStringLiteral("resultsTimeSelector"));
    m_visualization->timeSelector->setMinimumWidth(100);
    m_visualization->timeSelector->setEnabled(false);
    primaryControls->addWidget(m_visualization->timeSelector);

    primaryControls->addWidget(new QLabel(QStringLiteral("Display:"), this));
    m_visualization->representationSelector = new QComboBox(this);
    m_visualization->representationSelector->setObjectName(QStringLiteral("resultsRepresentationSelector"));
    m_visualization->representationSelector->addItem(QStringLiteral("Surface"), QStringLiteral("surface"));
    m_visualization->representationSelector->addItem(QStringLiteral("Mid-plane slice"), QStringLiteral("slice"));
    m_visualization->representationSelector->addItem(QStringLiteral("Filled contours"), QStringLiteral("contours"));
    m_visualization->representationSelector->addItem(QStringLiteral("Slice filled contours"), QStringLiteral("sliceContours"));
    m_visualization->representationSelector->addItem(QStringLiteral("Wireframe mesh"), QStringLiteral("wireframe"));
    m_visualization->representationSelector->addItem(QStringLiteral("Boundary patches only"), QStringLiteral("patches"));
    primaryControls->addWidget(m_visualization->representationSelector);
    m_visualization->surfaceOnlyCheck = new QCheckBox(QStringLiteral("Surface only"), this);
    m_visualization->surfaceOnlyCheck->setObjectName(QStringLiteral("resultsSurfaceOnlyToggle"));
    m_visualization->surfaceOnlyCheck->setChecked(true);
    m_visualization->surfaceOnlyCheck->setToolTip(QStringLiteral("Render the exterior surface only. Turn this off to inspect the volume-cell mesh; this builds the internal cell-to-point representation on demand."));
    primaryControls->addWidget(m_visualization->surfaceOnlyCheck);

    m_visualization->cameraSelector = new QComboBox(this);
    m_visualization->cameraSelector->setObjectName(QStringLiteral("resultsCameraSelector"));
    for (const QString& preset : {QStringLiteral("Isometric"), QStringLiteral("+X"), QStringLiteral("-X"),
                                  QStringLiteral("+Y"), QStringLiteral("-Y"), QStringLiteral("Top +Z"),
                                  QStringLiteral("Bottom -Z")}) {
        m_visualization->cameraSelector->addItem(preset, preset);
    }
    primaryControls->addWidget(m_visualization->cameraSelector);
    m_visualization->fitButton = new QPushButton(QStringLiteral("Fit"), this);
    m_visualization->fitButton->setObjectName(QStringLiteral("resultsFitViewButton"));
    primaryControls->addWidget(m_visualization->fitButton);
    root->addLayout(primaryControls);

    auto* secondaryControls = new QHBoxLayout();
    secondaryControls->setSpacing(8);

    auto* vectorGroup = new QGroupBox(QStringLiteral("Vectors (Beta)"), this);
    auto* vectorLayout = new QHBoxLayout(vectorGroup);
    vectorLayout->setContentsMargins(8, 3, 8, 3);
    m_visualization->vectorsCheck = new QCheckBox(QStringLiteral("Show"), vectorGroup);
    m_visualization->vectorsCheck->setToolTip(QStringLiteral("BETA: velocity-vector rendering is experimental; inspect against the underlying velocity field and use external post-processing for validated figures."));
    m_visualization->vectorsCheck->setObjectName(QStringLiteral("resultsVectorsToggle"));
    vectorLayout->addWidget(m_visualization->vectorsCheck);
    vectorLayout->addWidget(new QLabel(QStringLiteral("Samples:"), vectorGroup));
    m_visualization->vectorSamples = new QSpinBox(vectorGroup);
    m_visualization->vectorSamples->setRange(20, 10000);
    m_visualization->vectorSamples->setSingleStep(100);
    m_visualization->vectorSamples->setValue(600);
    m_visualization->vectorSamples->setObjectName(QStringLiteral("resultsVectorSamples"));
    vectorLayout->addWidget(m_visualization->vectorSamples);
    vectorLayout->addWidget(new QLabel(QStringLiteral("Scale:"), vectorGroup));
    m_visualization->vectorScale = new QDoubleSpinBox(vectorGroup);
    m_visualization->vectorScale->setRange(0.02, 1.0);
    m_visualization->vectorScale->setSingleStep(0.02);
    m_visualization->vectorScale->setValue(0.16);
    m_visualization->vectorScale->setObjectName(QStringLiteral("resultsVectorScale"));
    vectorLayout->addWidget(m_visualization->vectorScale);
    m_visualization->vectorControlsWidget = vectorGroup;
    secondaryControls->addWidget(vectorGroup);

    auto* streamlineGroup = new QGroupBox(QStringLiteral("Streamlines (Beta)"), this);
    auto* streamlineLayout = new QHBoxLayout(streamlineGroup);
    streamlineLayout->setContentsMargins(8, 3, 8, 3);
    m_visualization->streamlinesCheck = new QCheckBox(QStringLiteral("Show"), streamlineGroup);
    m_visualization->streamlinesCheck->setToolTip(QStringLiteral("BETA: streamline rendering is experimental; seed placement and integration may not represent all flow configurations reliably."));
    m_visualization->streamlinesCheck->setObjectName(QStringLiteral("resultsStreamlinesToggle"));
    streamlineLayout->addWidget(m_visualization->streamlinesCheck);
    streamlineLayout->addWidget(new QLabel(QStringLiteral("Direction:"), streamlineGroup));
    m_visualization->streamlineDirection = new QComboBox(streamlineGroup);
    m_visualization->streamlineDirection->setObjectName(QStringLiteral("resultsStreamlineDirection"));
    m_visualization->streamlineDirection->addItem(QStringLiteral("Forward"), QStringLiteral("forward"));
    m_visualization->streamlineDirection->addItem(QStringLiteral("Backward"), QStringLiteral("backward"));
    m_visualization->streamlineDirection->addItem(QStringLiteral("Both"), QStringLiteral("both"));
    streamlineLayout->addWidget(m_visualization->streamlineDirection);
    streamlineLayout->addWidget(new QLabel(QStringLiteral("Length ×:"), streamlineGroup));
    m_visualization->streamlineLength = new QDoubleSpinBox(streamlineGroup);
    m_visualization->streamlineLength->setRange(0.1, 100.0);
    m_visualization->streamlineLength->setDecimals(1);
    m_visualization->streamlineLength->setValue(8.0);
    m_visualization->streamlineLength->setObjectName(QStringLiteral("resultsStreamlineLength"));
    streamlineLayout->addWidget(m_visualization->streamlineLength);
    m_visualization->streamlineControlsWidget = streamlineGroup;
    secondaryControls->addWidget(streamlineGroup);
    secondaryControls->addStretch(1);
    auto* secondaryWidget = new QWidget(this);
    secondaryWidget->setLayout(secondaryControls);
    root->addWidget(secondaryWidget);

    auto* displayControls = new QHBoxLayout();
    auto* seedGroup = new QGroupBox(QStringLiteral("Streamline seed locations"), this);
    auto* seedControls = new QHBoxLayout(seedGroup);
    seedControls->setContentsMargins(8, 3, 8, 3);
    seedControls->addWidget(new QLabel(QStringLiteral("X fraction:"), seedGroup));
    m_visualization->seedXFraction = new QDoubleSpinBox(seedGroup);
    m_visualization->seedXFraction->setRange(0.0, 1.0);
    m_visualization->seedXFraction->setSingleStep(0.01);
    m_visualization->seedXFraction->setValue(0.02);
    m_visualization->seedXFraction->setObjectName(QStringLiteral("resultsSeedXFraction"));
    seedControls->addWidget(m_visualization->seedXFraction);
    seedControls->addWidget(new QLabel(QStringLiteral("Y start:"), seedGroup));
    m_visualization->seedSpanStart = new QDoubleSpinBox(seedGroup);
    m_visualization->seedSpanStart->setRange(0.0, 0.95);
    m_visualization->seedSpanStart->setSingleStep(0.05);
    m_visualization->seedSpanStart->setValue(0.20);
    m_visualization->seedSpanStart->setObjectName(QStringLiteral("resultsSeedYStart"));
    seedControls->addWidget(m_visualization->seedSpanStart);
    seedControls->addWidget(new QLabel(QStringLiteral("Y end:"), seedGroup));
    m_visualization->seedSpanEnd = new QDoubleSpinBox(seedGroup);
    m_visualization->seedSpanEnd->setRange(0.05, 1.0);
    m_visualization->seedSpanEnd->setSingleStep(0.05);
    m_visualization->seedSpanEnd->setValue(0.80);
    m_visualization->seedSpanEnd->setObjectName(QStringLiteral("resultsSeedYEnd"));
    seedControls->addWidget(m_visualization->seedSpanEnd);
    m_visualization->seedControlsWidget = seedGroup;
    displayControls->addWidget(seedGroup);

    auto* contourGroup = new QGroupBox(QStringLiteral("Contours"), this);
    auto* contourControls = new QHBoxLayout(contourGroup);
    contourControls->setContentsMargins(8, 3, 8, 3);
    m_visualization->contourLevels = new QSpinBox(contourGroup);
    m_visualization->contourLevels->setRange(3, 100);
    m_visualization->contourLevels->setValue(12);
    m_visualization->contourLevels->setObjectName(QStringLiteral("resultsContourCount"));
    contourControls->addWidget(m_visualization->contourLevels);
    m_visualization->legendCheck = new QCheckBox(QStringLiteral("Legend"), contourGroup);
    m_visualization->legendCheck->setObjectName(QStringLiteral("resultsLegendToggle"));
    m_visualization->legendCheck->setChecked(true);
    contourControls->addWidget(m_visualization->legendCheck);
    m_visualization->contourControlsWidget = contourGroup;
    displayControls->addWidget(contourGroup);
    auto* displayControlsWidget = new QWidget(this);
    displayControlsWidget->setLayout(displayControls);
    root->addWidget(displayControlsWidget);

    auto* rangeControls = new QHBoxLayout();
    m_visualization->autoRangeCheck = new QCheckBox(QStringLiteral("Auto colour range"), this);
    m_visualization->autoRangeCheck->setObjectName(QStringLiteral("resultsAutoRangeToggle"));
    m_visualization->autoRangeCheck->setChecked(true);
    rangeControls->addWidget(m_visualization->autoRangeCheck);
    rangeControls->addWidget(new QLabel(QStringLiteral("Min:"), this));
    m_visualization->rangeMinimum = new QLineEdit(this);
    m_visualization->rangeMinimum->setObjectName(QStringLiteral("resultsRangeMinimum"));
    m_visualization->rangeMinimum->setMaximumWidth(110);
    m_visualization->rangeMinimum->setPlaceholderText(QStringLiteral("minimum"));
    rangeControls->addWidget(m_visualization->rangeMinimum);
    rangeControls->addWidget(new QLabel(QStringLiteral("Max:"), this));
    m_visualization->rangeMaximum = new QLineEdit(this);
    m_visualization->rangeMaximum->setObjectName(QStringLiteral("resultsRangeMaximum"));
    m_visualization->rangeMaximum->setMaximumWidth(110);
    m_visualization->rangeMaximum->setPlaceholderText(QStringLiteral("maximum"));
    rangeControls->addWidget(m_visualization->rangeMaximum);
    m_visualization->applyRangeButton = new QPushButton(QStringLiteral("Apply range"), this);
    m_visualization->applyRangeButton->setObjectName(QStringLiteral("resultsApplyRangeButton"));
    rangeControls->addWidget(m_visualization->applyRangeButton);
    rangeControls->addWidget(new QLabel(QStringLiteral("Colour map:"), this));
    m_visualization->colourMapSelector = new QComboBox(this);
    m_visualization->colourMapSelector->setObjectName(QStringLiteral("resultsColourMapSelector"));
    m_visualization->colourMapSelector->addItem(QStringLiteral("Rainbow"), QStringLiteral("rainbow"));
    m_visualization->colourMapSelector->addItem(QStringLiteral("Blue → Red"), QStringLiteral("blue-red"));
    m_visualization->colourMapSelector->addItem(QStringLiteral("Blue → White → Red (ParaView)"), QStringLiteral("paraview-bwr"));
    m_visualization->colourMapSelector->addItem(QStringLiteral("Grayscale"), QStringLiteral("grayscale"));
    rangeControls->addWidget(m_visualization->colourMapSelector);
    m_visualization->refreshButton = new QPushButton(QStringLiteral("Refresh"), this);
    m_visualization->refreshButton->setObjectName(QStringLiteral("resultsRefreshButton"));
    rangeControls->addWidget(m_visualization->refreshButton);
    m_visualization->autoRefreshCheck = new QCheckBox(QStringLiteral("Live follow"), this);
    m_visualization->autoRefreshCheck->setObjectName(QStringLiteral("resultsAutoRefreshToggle"));
    m_visualization->autoRefreshCheck->setToolTip(QStringLiteral("Follow newly completed OpenFOAM result times. Pausing this view does not pause or stop the solver."));
    rangeControls->addWidget(m_visualization->autoRefreshCheck);
    rangeControls->addWidget(new QLabel(QStringLiteral("Update:"), this));
    m_visualization->refreshIntervalSelector = new QComboBox(this);
    m_visualization->refreshIntervalSelector->setObjectName(QStringLiteral("resultsLiveUpdateInterval"));
    for (const auto& option : {std::pair<QString, int>{QStringLiteral("0.25 s"), 250},
                               {QStringLiteral("0.5 s"), 500}, {QStringLiteral("1 s"), 1000},
                               {QStringLiteral("2 s"), 2000}, {QStringLiteral("5 s"), 5000}})
        m_visualization->refreshIntervalSelector->addItem(option.first, option.second);
    m_visualization->refreshIntervalSelector->setCurrentIndex(2);
    rangeControls->addWidget(m_visualization->refreshIntervalSelector);
    rangeControls->addWidget(new QLabel(QStringLiteral("Quality:"), this));
    m_visualization->visualizationQualitySelector = new QComboBox(this);
    m_visualization->visualizationQualitySelector->setObjectName(QStringLiteral("resultsVisualizationQuality"));
    m_visualization->visualizationQualitySelector->addItem(QStringLiteral("Performance"), QStringLiteral("performance"));
    m_visualization->visualizationQualitySelector->addItem(QStringLiteral("Balanced"), QStringLiteral("balanced"));
    m_visualization->visualizationQualitySelector->addItem(QStringLiteral("High detail"), QStringLiteral("high"));
    m_visualization->visualizationQualitySelector->setCurrentIndex(1);
    m_visualization->visualizationQualitySelector->setToolTip(QStringLiteral("Controls VTK level-of-detail point density and requested interaction/still frame rates."));
    rangeControls->addWidget(m_visualization->visualizationQualitySelector);
    auto* rangeControlsWidget = new QWidget(this);
    rangeControlsWidget->setLayout(rangeControls);
    m_visualization->rangeControlsWidget = rangeControlsWidget;
    root->addWidget(rangeControlsWidget);

    auto* sceneLayout = new QHBoxLayout();
    auto* patchGroup = new QGroupBox(QStringLiteral("Boundary patches"), this);
    patchGroup->setObjectName(QStringLiteral("resultsBoundaryPatchGroup"));
    auto* patchLayout = new QVBoxLayout(patchGroup);
    m_visualization->patchList = new QListWidget(patchGroup);
    m_visualization->patchList->setObjectName(QStringLiteral("resultsBoundaryPatchList"));
    m_visualization->patchList->setMinimumWidth(155);
    m_visualization->patchList->setMaximumWidth(230);
    m_visualization->patchList->setToolTip(QStringLiteral("Select the patches to show. Choose Boundary patches only in the Display selector to isolate individual boundaries; other display modes retain the internal mesh."));
    patchLayout->addWidget(m_visualization->patchList, 1);
    auto* patchButtons = new QHBoxLayout();
    m_visualization->showAllPatchesButton = new QPushButton(QStringLiteral("All"), patchGroup);
    m_visualization->showAllPatchesButton->setObjectName(QStringLiteral("resultsShowAllPatchesButton"));
    m_visualization->hideAllPatchesButton = new QPushButton(QStringLiteral("None"), patchGroup);
    m_visualization->hideAllPatchesButton->setObjectName(QStringLiteral("resultsHideAllPatchesButton"));
    patchButtons->addWidget(m_visualization->showAllPatchesButton);
    patchButtons->addWidget(m_visualization->hideAllPatchesButton);
    patchLayout->addLayout(patchButtons);
    sceneLayout->addWidget(patchGroup, 0);
    // The patch browser remains available for geometry/mesh inspection; scalar
    // and vector result tabs keep it collapsed to maximise the field viewport.
    patchGroup->setVisible(false);

    auto* renderColumn = new QVBoxLayout();
    m_visualization->renderWidget = new QVTKOpenGLNativeWidget(this);
    m_visualization->renderWidget->setObjectName(QStringLiteral("resultsVtkRenderViewport"));
    m_visualization->renderWidget->setMinimumSize(360, 280);
    m_visualization->renderWindow = vtkSmartPointer<vtkGenericOpenGLRenderWindow>::New();
    m_visualization->renderer = vtkSmartPointer<vtkRenderer>::New();
    m_visualization->renderWindow->AddRenderer(m_visualization->renderer);
    m_visualization->renderWindow->SetMultiSamples(0);
    m_visualization->renderWidget->setRenderWindow(m_visualization->renderWindow);
    m_visualization->picker = vtkSmartPointer<vtkCellPicker>::New();
    m_visualization->picker->SetTolerance(0.005);
    m_visualization->renderWidget->installEventFilter(this);
    renderColumn->addWidget(m_visualization->renderWidget, 1);
    sceneLayout->addLayout(renderColumn, 1);
    root->addLayout(sceneLayout, 1);

    m_visualization->statusLabel = new QLabel(QStringLiteral("No OpenFOAM case loaded. Select Results → Load OpenFOAM Results…"), this);
    m_visualization->statusLabel->setObjectName(QStringLiteral("resultsVisualizationStatus"));
    m_visualization->statusLabel->setProperty("role", "mutedText");
    m_visualization->selectionLabel = new QLabel(QStringLiteral("Click a result cell to inspect its location and cell index."), this);
    m_visualization->selectionLabel->setObjectName(QStringLiteral("resultsSelectionStatus"));
    m_visualization->selectionLabel->setProperty("role", "mutedText");
    root->addWidget(m_visualization->statusLabel);
    root->addWidget(m_visualization->selectionLabel);

    m_visualization->refreshTimer = new QTimer(this);
    m_visualization->refreshTimer->setInterval(m_visualization->refreshIntervalSelector->currentData().toInt());
    m_visualization->patchReloadTimer = new QTimer(this);
    m_visualization->patchReloadTimer->setSingleShot(true);
    m_visualization->patchReloadTimer->setInterval(300);

    connect(m_visualization->refreshTimer, &QTimer::timeout, this,
            [this]() { refreshOpenFoamCase(); });
    connect(m_visualization->patchReloadTimer, &QTimer::timeout, this, [this]() {
        if (m_visualization->hasCase) requestSnapshot(m_visualization->selectedTime, false, false);
    });
    connect(m_visualization->refreshButton, &QPushButton::clicked, this,
            [this]() { refreshOpenFoamCase(); });
    connect(m_visualization->fitButton, &QPushButton::clicked, this,
            [this]() { m_visualization->resetCamera(); });
    connect(m_visualization->fieldSelector, qOverload<int>(&QComboBox::currentIndexChanged), this,
            [this](int) { m_visualization->updateField(); });
    connect(m_visualization->timeSelector, qOverload<int>(&QComboBox::currentIndexChanged), this,
            [this](int) {
                if (m_visualization->hasCase && m_visualization->timeSelector->currentIndex() >= 0) {
                    if (m_visualization->autoRefreshCheck != nullptr
                        && m_visualization->autoRefreshCheck->isChecked()) {
                        const QSignalBlocker liveBlocker(m_visualization->autoRefreshCheck);
                        m_visualization->autoRefreshCheck->setChecked(false);
                        m_visualization->refreshTimer->stop();
                    }
                    requestSnapshot(m_visualization->timeSelector->currentData().toDouble(), false, false);
                }
            });
    connect(m_visualization->representationSelector, qOverload<int>(&QComboBox::currentIndexChanged), this,
            [this](int) {
                const bool wantsPatchesOnly = m_visualization->representationSelector->currentData().toString()
                    == QStringLiteral("patches");
                if (m_visualization->hasCase && wantsPatchesOnly != m_visualization->loadedPatchesOnly) {
                    requestSnapshot(m_visualization->selectedTime, false, false);
                } else {
                    m_visualization->updateField();
                }
            });
    connect(m_visualization->cameraSelector, qOverload<int>(&QComboBox::currentIndexChanged), this,
            [this](int) { m_visualization->applyCameraPreset(m_visualization->cameraSelector->currentData().toString()); });
    connect(m_visualization->vectorsCheck, &QCheckBox::toggled, this,
            [this](bool enabled) {
                if (enabled) requestInternalRepresentation();
                m_visualization->updateRepresentation();
            });
    connect(m_visualization->streamlinesCheck, &QCheckBox::toggled, this,
            [this](bool enabled) {
                if (enabled) requestInternalRepresentation();
                m_visualization->updateRepresentation();
            });
    connect(m_visualization->legendCheck, &QCheckBox::toggled, this,
            [this](bool visible) {
                if (m_visualization->scalarBar != nullptr) m_visualization->scalarBar->SetVisibility(visible);
                if (m_visualization->renderWindow != nullptr) m_visualization->renderWindow->Render();
            });
    connect(m_visualization->autoRefreshCheck, &QCheckBox::toggled, this,
            [this](bool enabled) { setAutoRefresh(enabled); });
    connect(m_visualization->refreshIntervalSelector, qOverload<int>(&QComboBox::currentIndexChanged), this,
            [this](int) {
                const int interval = m_visualization->refreshIntervalSelector->currentData().toInt();
                setAutoRefreshInterval(interval);
            });
    connect(m_visualization->visualizationQualitySelector, qOverload<int>(&QComboBox::currentIndexChanged), this,
            [this](int) { m_visualization->applyVisualizationQuality(); });
    connect(m_visualization->surfaceOnlyCheck, &QCheckBox::toggled, this,
            [this](bool surfaceOnly) {
                if (!surfaceOnly) requestInternalRepresentation();
                if (m_visualization->hasLoadedSnapshot) m_visualization->updateField();
                else m_visualization->updateRepresentation();
            });
    connect(m_visualization->autoRangeCheck, &QCheckBox::toggled, this, [this](bool automatic) {
        if (automatic) m_visualization->manualScalarRange.reset();
        else {
            bool minOk = false, maxOk = false;
            const double minValue = m_visualization->rangeMinimum->text().toDouble(&minOk);
            const double maxValue = m_visualization->rangeMaximum->text().toDouble(&maxOk);
            if (minOk && maxOk && std::isfinite(minValue) && std::isfinite(maxValue) && minValue < maxValue) {
                m_visualization->manualScalarRange = std::make_pair(minValue, maxValue);
            }
        }
        m_visualization->updateField();
    });
    connect(m_visualization->applyRangeButton, &QPushButton::clicked, this, [this]() {
        bool minOk = false, maxOk = false;
        const double minValue = m_visualization->rangeMinimum->text().toDouble(&minOk);
        const double maxValue = m_visualization->rangeMaximum->text().toDouble(&maxOk);
        if (!minOk || !maxOk || !std::isfinite(minValue) || !std::isfinite(maxValue) || minValue >= maxValue) {
            m_visualization->setStatus(QStringLiteral("Invalid colour range: enter finite values with minimum smaller than maximum."));
            return;
        }
        m_visualization->manualScalarRange = std::make_pair(minValue, maxValue);
        const QSignalBlocker blocker(m_visualization->autoRangeCheck);
        m_visualization->autoRangeCheck->setChecked(false);
        m_visualization->updateField();
    });
    connect(m_visualization->colourMapSelector, qOverload<int>(&QComboBox::currentIndexChanged), this,
            [this](int) { m_visualization->updateField(); });
    connect(m_visualization->contourLevels, qOverload<int>(&QSpinBox::valueChanged), this,
            [this](int count) {
                const double* lookupRange = m_visualization->lookupTable != nullptr
                    ? m_visualization->lookupTable->GetRange() : nullptr;
                if (lookupRange != nullptr) {
                    double contourRange[2] = {lookupRange[0], lookupRange[1]};
                    if (m_visualization->contourFilter != nullptr)
                        m_visualization->contourFilter->GenerateValues(count, contourRange);
                    if (m_visualization->bandedContourFilter != nullptr) {
                        m_visualization->bandedContourFilter->SetScalarModeToValue();
                        m_visualization->bandedContourFilter->GenerateValues(std::max(2, count + 1), contourRange);
                        m_visualization->bandedContourFilter->GenerateContourEdgesOff();
                        m_visualization->bandedContourFilter->Update();
                    }
                    if (m_visualization->renderWindow != nullptr) m_visualization->renderWindow->Render();
                }
            });
    connect(m_visualization->vectorSamples, qOverload<int>(&QSpinBox::valueChanged), this, [this](int samples) {
        if (m_visualization->vectorMask != nullptr) {
            m_visualization->vectorMask->SetMaximumNumberOfPoints(samples);
            m_visualization->vectorMask->Update();
            m_visualization->renderWindow->Render();
        }
    });
    connect(m_visualization->vectorScale, qOverload<double>(&QDoubleSpinBox::valueChanged), this,
            [this](double) { m_visualization->updateVectorScale(); });
    const auto streamlineControlChanged = [this]() { m_visualization->updateStreamlineSeeds(); };
    connect(m_visualization->seedXFraction, qOverload<double>(&QDoubleSpinBox::valueChanged), this,
            [streamlineControlChanged](double) { streamlineControlChanged(); });
    connect(m_visualization->seedSpanStart, qOverload<double>(&QDoubleSpinBox::valueChanged), this,
            [streamlineControlChanged](double) { streamlineControlChanged(); });
    connect(m_visualization->seedSpanEnd, qOverload<double>(&QDoubleSpinBox::valueChanged), this,
            [streamlineControlChanged](double) { streamlineControlChanged(); });
    connect(m_visualization->streamlineLength, qOverload<double>(&QDoubleSpinBox::valueChanged), this,
            [streamlineControlChanged](double) { streamlineControlChanged(); });
    connect(m_visualization->streamlineDirection, qOverload<int>(&QComboBox::currentIndexChanged), this,
            [streamlineControlChanged](int) { streamlineControlChanged(); });
    connect(m_visualization->patchList, &QListWidget::itemChanged, this,
            [this](QListWidgetItem*) { m_visualization->patchReloadTimer->start(); });
    connect(m_visualization->showAllPatchesButton, &QPushButton::clicked, this, [this]() {
        for (int index = 0; index < m_visualization->patchList->count(); ++index) {
            m_visualization->patchList->item(index)->setCheckState(Qt::Checked);
        }
    });
    connect(m_visualization->hideAllPatchesButton, &QPushButton::clicked, this, [this]() {
        for (int index = 0; index < m_visualization->patchList->count(); ++index) {
            m_visualization->patchList->item(index)->setCheckState(Qt::Unchecked);
        }
    });

    m_visualization->renderer->SetBackground(0.94, 0.96, 0.98);
}

ResultsViewport::~ResultsViewport() = default;

bool ResultsViewport::loadOpenFoamCase(const QString& caseDirectory, QString* error)
{
    // Manual result loading must not scan a potentially huge time-directory
    // tree on the GUI thread. Validate the selected directory cheaply, create
    // only the conventional VTK marker, then let requestSnapshot discover the
    // latest complete time in its worker.
    const QFileInfo selectedInfo(caseDirectory);
    if (!selectedInfo.exists() || !selectedInfo.isDir()) {
        if (error != nullptr) *error = QStringLiteral("The selected path is not an accessible OpenFOAM case directory.");
        return false;
    }
    const QString canonicalDirectory = selectedInfo.canonicalFilePath().isEmpty()
        ? selectedInfo.absoluteFilePath() : selectedInfo.canonicalFilePath();
    QDir directory(canonicalDirectory);
    const QString markerPath = directory.filePath(directory.dirName() + QStringLiteral(".foam"));
    QFile marker(markerPath);
    if (!marker.exists()) {
        if (!marker.open(QIODevice::WriteOnly)) {
            if (error != nullptr) *error = QStringLiteral("Cannot create the VTK marker file %1: %2")
                .arg(markerPath, marker.errorString());
            return false;
        }
        marker.close();
    } else if (!QFileInfo(markerPath).isFile()) {
        if (error != nullptr) *error = QStringLiteral("The VTK marker path exists but is not a regular file: %1").arg(markerPath);
        return false;
    }

    clearOpenFoamCase();
    m_visualization->caseDirectory = canonicalDirectory;
    m_visualization->markerFile = markerPath;
    m_visualization->hasCase = true;
    if (error != nullptr) error->clear();
    m_visualization->setStatus(QStringLiteral("Inspecting OpenFOAM time directories in the background…"));
    requestSnapshot(0.0, true, true);
    return true;
}

bool ResultsViewport::loadOpenFoamCase(
    const QString& caseDirectory,
    const cfdworkbench::openfoam::VisualizationCaseInfo& inspection,
    QString* error)
{
    const std::string markerUtf8 = inspection.foam_marker.u8string();
    const QString markerPath = QString::fromUtf8(markerUtf8.data(), static_cast<qsizetype>(markerUtf8.size()));
    QFile marker(markerPath);
    if (!marker.exists()) {
        if (!marker.open(QIODevice::WriteOnly)) {
            if (error != nullptr) *error = QStringLiteral("Cannot create the VTK marker file %1: %2")
                .arg(marker.fileName(), marker.errorString());
            return false;
        }
        marker.close();
    } else if (!QFileInfo(marker.fileName()).isFile()) {
        if (error != nullptr) *error = QStringLiteral("The VTK marker path exists but is not a regular file: %1").arg(marker.fileName());
        return false;
    }

    clearOpenFoamCase();
    m_visualization->caseDirectory = caseDirectory;
    m_visualization->markerFile = marker.fileName();
    m_visualization->hasCase = true;
    m_visualization->isTwoDimensional = inspection.is_two_dimensional;
    m_visualization->selectedTime = inspection.latest_time;
    m_visualization->latestTime = inspection.latest_time;
    if (error != nullptr) error->clear();
    m_visualization->setStatus(QStringLiteral("Reading %1 OpenFOAM case at latest completed time %2…")
        .arg(m_visualization->isTwoDimensional ? QStringLiteral("2D") : QStringLiteral("3D"),
             QString::number(inspection.latest_time, 'g', 10)));
    // The caller already inspected this case (possibly on a worker thread), so
    // attach directly to that completed time without a second synchronous scan.
    requestSnapshot(inspection.latest_time, false, true);
    return true;
}

void ResultsViewport::requestSnapshot(double requestedTime, bool requestLatest, bool refreshTimeList)
{
    if (!m_visualization->hasCase) return;
    const bool patchesOnly = m_visualization->representationSelector != nullptr
        && m_visualization->representationSelector->currentData().toString() == QStringLiteral("patches");
    if (patchesOnly) {
        bool hasCheckedPatch = false;
        for (int index = 0; index < m_visualization->patchList->count(); ++index) {
            if (m_visualization->patchList->item(index)->checkState() == Qt::Checked) {
                hasCheckedPatch = true;
                break;
            }
        }
        if (!hasCheckedPatch) {
            m_visualization->setStatus(QStringLiteral("Select at least one boundary patch before using Boundary patches only."));
            return;
        }
    }

    if (m_visualization->loading) {
        // A single pending slot is intentional: repeated timer ticks overwrite
        // it, so a slow read can never accumulate an unbounded frame queue.
        m_visualization->pendingRead = true;
        m_visualization->pendingLatest = requestLatest;
        m_visualization->pendingTime = requestedTime;
        m_visualization->pendingRefreshTimeList = refreshTimeList;
        return;
    }

    m_visualization->loading = true;
    m_visualization->internalPreparationPending = false;
    const quint64 generation = ++m_visualization->requestGeneration;
    const QString markerFile = m_visualization->markerFile;
    const QString caseDirectory = m_visualization->caseDirectory;
    const QByteArray encodedMarker = QFile::encodeName(markerFile);
    const std::string nativeMarker(encodedMarker.constData(), static_cast<std::size_t>(encodedMarker.size()));
    const QByteArray encodedCase = QFile::encodeName(caseDirectory);
    const std::string nativeCase(encodedCase.constData(), static_cast<std::size_t>(encodedCase.size()));
    const double knownLatestTime = m_visualization->latestTime;
    const bool hasLoadedSnapshot = m_visualization->hasLoadedSnapshot;
    const bool knownTwoDimensional = m_visualization->isTwoDimensional;
    QStringList enabledPatches;
    for (int index = 0; index < m_visualization->patchList->count(); ++index) {
        const auto* item = m_visualization->patchList->item(index);
        if (item->checkState() == Qt::Checked) enabledPatches.append(item->text());
    }
    const bool explicitPatchFilter = m_visualization->patchList->count() > 0;
    const QPointer<ResultsViewport> guard(this);
    m_visualization->setStatus(requestLatest
        ? QStringLiteral("Checking for the latest completed OpenFOAM time in the background…")
        : QStringLiteral("Loading OpenFOAM time %1 in the background…").arg(requestedTime, 0, 'g', 10));

    auto* task = QRunnable::create([guard, generation, nativeMarker, nativeCase,
                                    requestedTime, requestLatest, knownLatestTime,
                                    hasLoadedSnapshot, knownTwoDimensional, enabledPatches,
                                    explicitPatchFilter, patchesOnly, refreshTimeList]() mutable {
        VtkReadResult result;
        if (requestLatest) {
            const auto inspection = cfdworkbench::openfoam::inspectVisualizationCase(
                std::filesystem::u8path(nativeCase));
            if (!inspection.valid) {
                result.error = QString::fromUtf8(inspection.error.c_str());
            } else {
                result.latestCompletedTime = inspection.info.latest_time;
                result.isTwoDimensional = inspection.info.is_two_dimensional;
                if (hasLoadedSnapshot && inspection.info.latest_time <= knownLatestTime + 1.0e-12) {
                    result.unchanged = true;
                } else {
                    result = readOpenFoamSnapshot(nativeMarker, inspection.info.latest_time,
                                                  enabledPatches, explicitPatchFilter, patchesOnly,
                                                  inspection.info.is_two_dimensional);
                    result.latestCompletedTime = inspection.info.latest_time;
                    result.isTwoDimensional = inspection.info.is_two_dimensional;
                    if (result.error.isEmpty() && std::abs(result.time - inspection.info.latest_time) > 1.0e-10) {
                        result.stale = true;
                        result.latestCompletedTime = inspection.info.latest_time;
                        result.output = nullptr;
                        result.preparedSurface = nullptr;
                        result.preparedSurfacePointData = nullptr;
                        result.preparedSlicePointData = nullptr;
                    }
                    if (result.error.isEmpty() && !result.stale) {
                        // Recheck after parsing and surface extraction. If a newer
                        // complete time appeared during this expensive read, drop
                        // this frame and immediately follow only the newest time.
                        const auto latestCheck = cfdworkbench::openfoam::inspectVisualizationCase(
                            std::filesystem::u8path(nativeCase));
                        if (latestCheck.valid && latestCheck.info.latest_time > result.latestCompletedTime + 1.0e-12) {
                            result.stale = true;
                            result.latestCompletedTime = latestCheck.info.latest_time;
                            result.output = nullptr;
                            result.preparedSurface = nullptr;
                            result.preparedSurfacePointData = nullptr;
                            result.preparedSlicePointData = nullptr;
                        }
                    }
                }
            }
        } else {
            result = readOpenFoamSnapshot(nativeMarker, requestedTime,
                                          enabledPatches, explicitPatchFilter, patchesOnly,
                                          knownTwoDimensional);
            result.latestCompletedTime = std::max(knownLatestTime, requestedTime);
        }

        QCoreApplication* application = QCoreApplication::instance();
        if (application == nullptr) return;
        QMetaObject::invokeMethod(application,
            [guard, generation, result = std::move(result), refreshTimeList,
             patchesOnly, requestedTime]() mutable {
                if (!guard) return;
                auto* state = guard->m_visualization.get();
                if (generation != state->requestGeneration) return;
                state->loading = false;

                // Drop a frame only when the worker verified that a newer
                // complete time appeared while it was reading. Ordinary polling
                // ticks still coalesce into one pending request and do not cause
                // the current valid frame to be discarded.
                if (result.stale && state->autoRefreshCheck != nullptr
                    && state->autoRefreshCheck->isChecked()) {
                    const bool runPending = state->pendingRead;
                    const bool pendingLatest = state->pendingLatest;
                    const bool pendingRefreshTimeList = state->pendingRefreshTimeList;
                    const double pendingTime = state->pendingTime;
                    state->pendingRead = false;
                    state->pendingLatest = false;
                    state->pendingRefreshTimeList = false;
                    if (runPending && pendingLatest) {
                        guard->requestSnapshot(pendingTime, true, pendingRefreshTimeList);
                    } else {
                        guard->requestSnapshot(result.latestCompletedTime, true, true);
                    }
                    return;
                }

                if (result.unchanged) {
                    state->latestTime = std::max(state->latestTime, result.latestCompletedTime);
                } else if (!result.error.isEmpty()) {
                    if (!result.times.empty() && state->availableTimes != result.times) {
                        state->availableTimes = result.times;
                        const QSignalBlocker timeBlocker(state->timeSelector);
                        state->timeSelector->clear();
                        for (const double value : result.times)
                            state->timeSelector->addItem(QString::number(value, 'g', 10), value);
                        const double targetTime = state->hasLoadedSnapshot ? state->selectedTime : requestedTime;
                        int closestIndex = -1;
                        double closestDistance = std::numeric_limits<double>::max();
                        for (int index = 0; index < state->timeSelector->count(); ++index) {
                            const double candidate = state->timeSelector->itemData(index).toDouble();
                            const double distance = std::abs(candidate - targetTime);
                            if (distance < closestDistance) { closestDistance = distance; closestIndex = index; }
                        }
                        if (closestIndex >= 0) state->timeSelector->setCurrentIndex(closestIndex);
                        state->timeSelector->setEnabled(state->timeSelector->count() > 0);
                    }
                    if (state->hasLoadedSnapshot) {
                        const QSignalBlocker timeBlocker(state->timeSelector);
                        for (int index = 0; index < state->timeSelector->count(); ++index) {
                            if (std::abs(state->timeSelector->itemData(index).toDouble() - state->selectedTime) < 1.0e-12) {
                                state->timeSelector->setCurrentIndex(index);
                                break;
                            }
                        }
                        state->setStatus(QStringLiteral("OpenFOAM visualization refresh rejected: %1 Previous valid frame at time %2 is retained.")
                            .arg(result.error).arg(state->selectedTime, 0, 'g', 10));
                    } else {
                        const QString timelineHint = result.times.empty()
                            ? QStringLiteral("No readable time directories were discovered.")
                            : QStringLiteral("No snapshot has loaded yet. The time selector lists discovered times; select an earlier time and retry.");
                        state->setStatus(QStringLiteral("OpenFOAM visualization read failed at time %1: %2 %3")
                            .arg(requestedTime, 0, 'g', 10).arg(result.error, timelineHint));
                    }
                } else {
                    const bool hadLoadedSnapshot = state->hasLoadedSnapshot;
                    state->caseData = std::move(result.output);
                    state->preparedSurfaceGeometry = std::move(result.preparedSurface);
                    state->preparedSurfacePointData = std::move(result.preparedSurfacePointData);
                    state->preparedSlicePointData = std::move(result.preparedSlicePointData);
                    state->surfaceStatistics = std::move(result.surfaceStatistics);
                    state->sliceStatistics = std::move(result.sliceStatistics);
                    state->internalStatistics = {};
                    state->sliceNormalAxis = result.sliceNormalAxis;
                    state->preparedInternalPointData = nullptr;
                    state->internalPreparationPending = false;
                    state->sliceNormalAxis = result.sliceNormalAxis;
                    state->loadedPatchesOnly = patchesOnly;
                    state->hasLoadedSnapshot = true;
                    state->latestTime = std::max(result.latestCompletedTime, result.time);
                    state->selectedTime = result.time;
                    state->isTwoDimensional = result.isTwoDimensional;
                    state->availableFields = result.fields;
                    state->availablePatches = result.patches;
                    if (refreshTimeList || state->availableTimes != result.times) {
                        state->availableTimes = result.times;
                        const QSignalBlocker timeBlocker(state->timeSelector);
                        state->timeSelector->clear();
                        for (const double value : result.times)
                            state->timeSelector->addItem(QString::number(value, 'g', 10), value);
                        int closestIndex = -1;
                        double closestDistance = std::numeric_limits<double>::max();
                        for (int index = 0; index < state->timeSelector->count(); ++index) {
                            const double candidate = state->timeSelector->itemData(index).toDouble();
                            const double distance = std::abs(candidate - result.time);
                            if (distance < closestDistance) { closestDistance = distance; closestIndex = index; }
                        }
                        if (closestIndex >= 0) state->timeSelector->setCurrentIndex(closestIndex);
                        state->timeSelector->setEnabled(state->timeSelector->count() > 0);
                    } else {
                        const QSignalBlocker timeBlocker(state->timeSelector);
                        for (int index = 0; index < state->timeSelector->count(); ++index) {
                            if (std::abs(state->timeSelector->itemData(index).toDouble() - result.time) < 1.0e-12) {
                                state->timeSelector->setCurrentIndex(index);
                                break;
                            }
                        }
                    }

                    const QSignalBlocker patchBlocker(state->patchList);
                    QStringList previousSelected;
                    for (int index = 0; index < state->patchList->count(); ++index)
                        if (state->patchList->item(index)->checkState() == Qt::Checked)
                            previousSelected.append(state->patchList->item(index)->text());
                    if (state->patchList->count() != result.patches.size()) {
                        state->patchList->clear();
                        for (const QString& patchName : result.patches) {
                            auto* item = new QListWidgetItem(patchName, state->patchList);
                            item->setFlags(item->flags() | Qt::ItemIsUserCheckable);
                            item->setCheckState(previousSelected.isEmpty() || previousSelected.contains(patchName)
                                ? Qt::Checked : Qt::Unchecked);
                        }
                    }

                    state->configureFieldSelectorForMode();
                    state->configureCasePipeline(!hadLoadedSnapshot);
                    if ((state->surfaceOnlyCheck != nullptr && !state->surfaceOnlyCheck->isChecked())
                        || (state->vectorsCheck != nullptr && state->vectorsCheck->isChecked())
                        || (state->streamlinesCheck != nullptr && state->streamlinesCheck->isChecked()))
                        guard->requestInternalRepresentation();
                    const QString dimension = state->isTwoDimensional
                        ? QStringLiteral("2D (empty front/back patches)") : QStringLiteral("3D");
                    QString status = QStringLiteral("%1 results loaded  |  %2  |  time %3  |  %4 points  |  %5 cells  |  %6 boundary patches")
                        .arg(dimension)
                        .arg(patchesOnly ? QStringLiteral("boundary-only view") : QStringLiteral("internal mesh view"))
                        .arg(state->selectedTime, 0, 'g', 10)
                        .arg(static_cast<qlonglong>(result.points))
                        .arg(static_cast<qlonglong>(result.cells))
                        .arg(result.patches.size());
                    if (result.hasVelocity) {
                        status += QStringLiteral("  |  max |U| %1 m/s").arg(result.maximumVelocity, 0, 'g', 5);
                        if (result.maximumVelocity > 1.0e4)
                            status += QStringLiteral("  |  WARNING: extremely large velocity values; verify solver stability");
                    }
                    if (state->preparedSlicePointData != nullptr) {
                        const QString axis = state->sliceNormalAxis == 0 ? QStringLiteral("X")
                            : (state->sliceNormalAxis == 1 ? QStringLiteral("Y") : QStringLiteral("Z"));
                        status += QStringLiteral("  |  mid-plane slice normal to %1 available").arg(axis);
                    }
                    status += QStringLiteral("  |  live poll %1 ms").arg(state->refreshTimer->interval());
                    state->setStatus(status);
                }

                const bool runPending = state->pendingRead;
                const bool pendingLatest = state->pendingLatest;
                const bool pendingRefreshTimeList = state->pendingRefreshTimeList;
                const double pendingTime = state->pendingTime;
                state->pendingRead = false;
                state->pendingLatest = false;
                state->pendingRefreshTimeList = false;
                if (runPending && (!pendingLatest || (state->autoRefreshCheck != nullptr
                                                       && state->autoRefreshCheck->isChecked())))
                    guard->requestSnapshot(pendingTime, pendingLatest, pendingRefreshTimeList);
            }, Qt::QueuedConnection);
    });
    QThreadPool::globalInstance()->start(task, QThread::LowPriority);
}

void ResultsViewport::requestInternalRepresentation()
{
    if (!m_visualization || !m_visualization->hasLoadedSnapshot
        || m_visualization->internalDataSet == nullptr
        || m_visualization->preparedInternalPointData != nullptr
        || m_visualization->internalPreparationPending)
        return;

    auto& state = *m_visualization;
    state.internalPreparationPending = true;
    const quint64 generation = state.requestGeneration;
    vtkSmartPointer<vtkDataSet> source = state.internalDataSet;
    const QPointer<ResultsViewport> guard(this);
    state.setStatus(QStringLiteral("Preparing the full internal-mesh field representation in the background…"));

    auto* task = QRunnable::create([guard, generation, source]() mutable {
        vtkSmartPointer<vtkDataSet> prepared;
        DataSetStatistics preparedStatistics;
        QString error;
        if (source == nullptr || source->GetNumberOfCells() == 0) {
            error = QStringLiteral("The selected OpenFOAM result has no internal volume mesh.");
        } else {
            auto cellToPoint = vtkSmartPointer<vtkCellDataToPointData>::New();
            cellToPoint->SetInputData(source);
            cellToPoint->PassCellDataOn();
            cellToPoint->Update();
            if (cellToPoint->GetOutput() == nullptr || cellToPoint->GetOutput()->GetNumberOfPoints() == 0) {
                error = QStringLiteral("VTK could not prepare the internal volume point fields.");
            } else {
                prepared.TakeReference(vtkDataSet::SafeDownCast(cellToPoint->GetOutput()->NewInstance()));
                if (prepared == nullptr) {
                    error = QStringLiteral("VTK returned an unsupported internal-mesh dataset type.");
                } else {
                    prepared->ShallowCopy(cellToPoint->GetOutput());
                    addVelocityComponentArrays(prepared->GetPointData());
                    if (prepared->GetPointData() != nullptr) prepared->GetPointData()->Modified();
                    preparedStatistics = collectDataSetStatistics(prepared);
                }
            }
        }

        QCoreApplication* application = QCoreApplication::instance();
        if (application == nullptr) return;
        QMetaObject::invokeMethod(application,
            [guard, generation, prepared = std::move(prepared),
             preparedStatistics = std::move(preparedStatistics), error]() mutable {
                if (!guard) return;
                auto& current = *guard->m_visualization;
                if (generation != current.requestGeneration) return;
                current.internalPreparationPending = false;
                if (prepared == nullptr) {
                    current.setStatus(QStringLiteral("Full internal-mesh preparation failed: %1 The surface-only result remains available.").arg(error));
                    return;
                }
                current.preparedInternalPointData = std::move(prepared);
                current.internalStatistics = std::move(preparedStatistics);
                // Rebuild only the VTK actor/filter connections. The current
                // camera is preserved; the expensive conversion ran above.
                current.configureCasePipeline(false);
                current.setStatus(QStringLiteral("Full internal-mesh result representation is ready. Live result polling remains independent of rendering."));
            }, Qt::QueuedConnection);
    });
    QThreadPool::globalInstance()->start(task, QThread::LowPriority);
}

void ResultsViewport::refreshOpenFoamCase()
{
    requestSnapshot(m_visualization->selectedTime, true, true);
}

void ResultsViewport::clearOpenFoamCase()
{
    if (!m_visualization) return;
    ++m_visualization->requestGeneration;
    m_visualization->loading = false;
    m_visualization->pendingRead = false;
    m_visualization->pendingLatest = false;
    m_visualization->pendingRefreshTimeList = false;
    m_visualization->loadedPatchesOnly = false;
    m_visualization->hasCase = false;
    m_visualization->hasLoadedSnapshot = false;
    m_visualization->hasConfiguredCamera = false;
    m_visualization->caseDirectory.clear();
    m_visualization->markerFile.clear();
    m_visualization->availableTimes.clear();
    m_visualization->availablePatches.clear();
    m_visualization->selectedTime = 0.0;
    m_visualization->latestTime = 0.0;
    m_visualization->refreshTimer->stop();
    m_visualization->patchReloadTimer->stop();
    if (m_visualization->autoRefreshCheck != nullptr) {
        const QSignalBlocker blocker(m_visualization->autoRefreshCheck);
        m_visualization->autoRefreshCheck->setChecked(false);
    }
    m_visualization->clearCaseActors();
    m_visualization->patchList->clear();
    m_visualization->fieldSelector->clear();
    m_visualization->timeSelector->clear();
    m_visualization->timeSelector->setEnabled(false);
    m_visualization->setStatus(QStringLiteral("No OpenFOAM case loaded. Select Results → Load OpenFOAM Results…"));
    m_visualization->selectionLabel->setText(QStringLiteral("Click a result cell to inspect its location and cell index."));
    m_visualization->renderWindow->Render();
}

void ResultsViewport::setWorkspaceMode(const QString& mode)
{
    if (!m_visualization) return;
    auto& state = *m_visualization;
    state.workspaceMode = mode;
    const bool vectorMode = mode == QStringLiteral("vectors");
    const bool streamlineMode = mode == QStringLiteral("streamlines");
    if (vectorMode || streamlineMode) {
        // Boundary-patches-only snapshots intentionally omit the volume mesh.
        // Switch back to the normal result representation before asking for
        // interior velocity data, otherwise the async preparation has no
        // volume dataset to work from.
        if (state.representationSelector != nullptr
            && state.representationSelector->currentData().toString() == QStringLiteral("patches")) {
            const int surfaceIndex = state.representationSelector->findData(QStringLiteral("surface"));
            if (surfaceIndex >= 0) state.representationSelector->setCurrentIndex(surfaceIndex);
        }
        requestInternalRepresentation();
    }
    const bool pressureMode = mode == QStringLiteral("pressure");
    const bool velocityMode = mode == QStringLiteral("velocity");
    const bool componentMode = mode == QStringLiteral("velocityComponents");
    const bool phaseFractionMode = mode == QStringLiteral("phaseFraction");
    const bool genericScalarMode = mode == QStringLiteral("scalarField");
    const bool scalarMode = pressureMode || velocityMode || componentMode || phaseFractionMode || genericScalarMode;

    if (phaseFractionMode && !state.phaseFractionPaletteInitialized) {
        const int paletteIndex = state.colourMapSelector != nullptr
            ? state.colourMapSelector->findData(QStringLiteral("paraview-bwr")) : -1;
        if (paletteIndex >= 0) state.colourMapSelector->setCurrentIndex(paletteIndex);
        state.phaseFractionPaletteInitialized = true;
    }
    state.configureFieldSelectorForMode();
    if (state.fieldSelector != nullptr && state.fieldSelector->count() > 0) {
        state.updateField();
    } else if (pressureMode || componentMode || velocityMode || phaseFractionMode || genericScalarMode || vectorMode || streamlineMode) {
        state.scalarFieldValid = false;
        state.setStatus(!state.hasCase
            ? QStringLiteral("Load an OpenFOAM result case to inspect this field.")
            : (pressureMode
                ? QStringLiteral("No pressure field p or p_rgh is available in the selected result time.")
                : (phaseFractionMode
                    ? QStringLiteral("No VOF/Eulerian phase-fraction field alpha.<phase> is available in the selected result time.")
                    : (genericScalarMode
                        ? QStringLiteral("No phase energy, temperature or other scalar field is available in the selected result time.")
                        : QStringLiteral("The velocity field U or U.<phase> is not available in the selected result time.")))));
        if (state.caseMapper != nullptr) state.caseMapper->ScalarVisibilityOff();
        if (state.scalarBar != nullptr) state.scalarBar->SetVisibility(false);
        if (state.contourActor != nullptr) state.contourActor->SetVisibility(false);
        if (state.renderWindow != nullptr) state.renderWindow->Render();
    }
    if (state.vectorControlsWidget != nullptr) state.vectorControlsWidget->setVisible(vectorMode);
    if (state.streamlineControlsWidget != nullptr) state.streamlineControlsWidget->setVisible(streamlineMode);
    if (state.seedControlsWidget != nullptr) state.seedControlsWidget->setVisible(streamlineMode);
    if (state.contourControlsWidget != nullptr) state.contourControlsWidget->setVisible(scalarMode);
    if (state.rangeControlsWidget != nullptr) state.rangeControlsWidget->setVisible(scalarMode);

    if (state.vectorsCheck != nullptr) {
        const QSignalBlocker blocker(state.vectorsCheck);
        state.vectorsCheck->setChecked(vectorMode);
    }
    if (state.streamlinesCheck != nullptr) {
        const QSignalBlocker blocker(state.streamlinesCheck);
        state.streamlinesCheck->setChecked(streamlineMode);
    }
    if (state.representationSelector != nullptr) {
        const QString contourMode = state.preparedSlicePointData != nullptr
            ? QStringLiteral("sliceContours") : QStringLiteral("contours");
        const int preferred = state.representationSelector->findData(contourMode);
        if (scalarMode && preferred >= 0 && state.representationSelector->currentData().toString() == QStringLiteral("patches")) {
            state.representationSelector->setCurrentIndex(preferred);
        }
    }
    state.updateRepresentation();
}

void ResultsViewport::setAutoRefresh(bool enabled)
{
    if (m_visualization->autoRefreshCheck != nullptr
        && m_visualization->autoRefreshCheck->isChecked() != enabled) {
        const QSignalBlocker blocker(m_visualization->autoRefreshCheck);
        m_visualization->autoRefreshCheck->setChecked(enabled);
    }
    if (!enabled && m_visualization->pendingRead && m_visualization->pendingLatest) {
        // Keep an already-running read, but discard any queued live-follow work.
        m_visualization->pendingRead = false;
        m_visualization->pendingLatest = false;
        m_visualization->pendingRefreshTimeList = false;
    }
    if (enabled && m_visualization->hasCase) m_visualization->refreshTimer->start();
    else m_visualization->refreshTimer->stop();
}

void ResultsViewport::setAutoRefreshInterval(int intervalMs)
{
    const int bounded = std::clamp(intervalMs, 250, 5000);
    if (m_visualization->refreshTimer != nullptr) m_visualization->refreshTimer->setInterval(bounded);
    if (m_visualization->refreshIntervalSelector != nullptr) {
        const int index = m_visualization->refreshIntervalSelector->findData(bounded);
        if (index >= 0 && m_visualization->refreshIntervalSelector->currentIndex() != index) {
            const QSignalBlocker blocker(m_visualization->refreshIntervalSelector);
            m_visualization->refreshIntervalSelector->setCurrentIndex(index);
        }
    }
    emit autoRefreshIntervalChanged(bounded);
}

int ResultsViewport::autoRefreshInterval() const noexcept
{
    return m_visualization != nullptr && m_visualization->refreshTimer != nullptr
        ? m_visualization->refreshTimer->interval() : 1000;
}

void ResultsViewport::setDarkTheme(bool enabled)
{
    m_visualization->setDarkTheme(enabled);
}

bool ResultsViewport::hasOpenFoamCase() const noexcept
{
    return m_visualization && m_visualization->hasCase;
}

int ResultsViewport::timeStepCount() const noexcept
{
    return m_visualization != nullptr && m_visualization->timeSelector != nullptr
        ? m_visualization->timeSelector->count() : 0;
}

int ResultsViewport::currentTimeStep() const noexcept
{
    return m_visualization != nullptr && m_visualization->timeSelector != nullptr
        ? m_visualization->timeSelector->currentIndex() : -1;
}

bool ResultsViewport::selectTimeStep(int index)
{
    if (m_visualization == nullptr || !m_visualization->hasCase
        || m_visualization->timeSelector == nullptr
        || index < 0 || index >= m_visualization->timeSelector->count()) return false;
    m_visualization->timeSelector->setCurrentIndex(index);
    return true;
}

QStringList ResultsViewport::availableFields() const
{
    return m_visualization ? m_visualization->availableFields : QStringList{};
}

QString ResultsViewport::selectedField() const
{
    if (!m_visualization || m_visualization->fieldSelector == nullptr) return {};
    return m_visualization->fieldSelector->currentData().toString();
}

bool ResultsViewport::selectField(const QString& field)
{
    if (!m_visualization || m_visualization->fieldSelector == nullptr || field.isEmpty()) return false;
    const int index = m_visualization->fieldSelector->findData(field);
    if (index < 0) return false;
    m_visualization->fieldSelector->setCurrentIndex(index);
    m_visualization->updateField();
    return true;
}

bool ResultsViewport::vtkVisualizationAvailable() noexcept
{
    return true;
}

bool ResultsViewport::eventFilter(QObject* watched, QEvent* event)
{
    if (watched == m_visualization->renderWidget && event->type() == QEvent::MouseButtonRelease) {
        auto* mouse = static_cast<QMouseEvent*>(event);
        if (mouse->button() == Qt::LeftButton && m_visualization->picker != nullptr
            && m_visualization->renderer != nullptr && m_visualization->renderWidget != nullptr) {
            const double x = mouse->position().x();
            const double y = m_visualization->renderWidget->height() - mouse->position().y();
            if (m_visualization->picker->Pick(x, y, 0.0, m_visualization->renderer)) {
                const vtkIdType cellId = m_visualization->picker->GetCellId();
                double picked[3] = {0.0, 0.0, 0.0};
                m_visualization->picker->GetPickPosition(picked);
                if (cellId >= 0) {
                    m_visualization->selectionLabel->setText(
                        QStringLiteral("Selected cell %1  |  X %2  Y %3  Z %4")
                            .arg(static_cast<qlonglong>(cellId))
                            .arg(picked[0], 0, 'g', 7)
                            .arg(picked[1], 0, 'g', 7)
                            .arg(picked[2], 0, 'g', 7));
                }
            }
        }
    }
    return QWidget::eventFilter(watched, event);
}
