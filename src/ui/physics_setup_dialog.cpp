#include "ui/physics_setup_dialog.h"

#include <QAbstractItemView>
#include <QComboBox>
#include <QDialogButtonBox>
#include <QDoubleSpinBox>
#include <QFormLayout>
#include <QGroupBox>
#include <QHBoxLayout>
#include <QHeaderView>
#include <QLabel>
#include <QPushButton>
#include <QPlainTextEdit>
#include <QSpinBox>
#include <QTableWidget>
#include <QTableWidgetItem>
#include <QTabWidget>
#include <QTabBar>
#include <QFile>
#include <QFrame>
#include <QMessageBox>
#include <QRegularExpression>
#include <QScrollArea>
#include <QVBoxLayout>

#include <array>
#include <cmath>
#include <limits>
#include <map>
#include <utility>

namespace {

QDoubleSpinBox* makeDouble(QWidget* parent, double value, double minimum,
                           double maximum, int decimals, double step)
{
    auto* spin = new QDoubleSpinBox(parent);
    spin->setDecimals(decimals);
    spin->setRange(minimum, maximum);
    spin->setSingleStep(step);
    spin->setValue(value);
    spin->setKeyboardTracking(false);
    return spin;
}

QString pathToQString(const std::filesystem::path& path)
{
    const auto utf8 = path.u8string();
    return QString::fromUtf8(utf8.data(), static_cast<qsizetype>(utf8.size()));
}

QString readDictionaryFile(const std::filesystem::path& path)
{
    QFile file(pathToQString(path));
    if (!file.open(QIODevice::ReadOnly | QIODevice::Text)) return {};
    return QString::fromUtf8(file.readAll());
}

// Extract a named OpenFOAM dictionary block while respecting quoted strings
// and comments. This is intentionally a small UI-side reader for pre-populating
// editors; the native dictionary remains the authoritative representation.
QString extractDictionaryBlock(const QString& source, const QString& name)
{
    const QRegularExpression header(QStringLiteral("(?:^|\\n)\\s*%1\\s*\\{")
        .arg(QRegularExpression::escape(name)));
    const auto match = header.match(source);
    if (!match.hasMatch()) return {};
    const qsizetype open = source.indexOf(QLatin1Char('{'), match.capturedStart());
    if (open < 0) return {};
    int depth = 1;
    bool quoted = false, lineComment = false, blockComment = false, escaped = false;
    for (qsizetype i = open + 1; i < source.size(); ++i) {
        const QChar c = source.at(i);
        const QChar next = i + 1 < source.size() ? source.at(i + 1) : QChar();
        if (lineComment) { if (c == QLatin1Char('\n')) lineComment = false; continue; }
        if (blockComment) { if (c == QLatin1Char('*') && next == QLatin1Char('/')) { blockComment = false; ++i; } continue; }
        if (quoted) {
            if (escaped) escaped = false;
            else if (c == QLatin1Char('\\')) escaped = true;
            else if (c == QLatin1Char('"')) quoted = false;
            continue;
        }
        if (c == QLatin1Char('/') && next == QLatin1Char('/')) { lineComment = true; ++i; continue; }
        if (c == QLatin1Char('/') && next == QLatin1Char('*')) { blockComment = true; ++i; continue; }
        if (c == QLatin1Char('"')) { quoted = true; continue; }
        if (c == QLatin1Char('{')) ++depth;
        else if (c == QLatin1Char('}') && --depth == 0) return source.mid(open + 1, i - open - 1);
    }
    return {};
}

QString dictionaryEntry(const QString& source, const QString& key)
{
    const QRegularExpression expression(QStringLiteral("(?:^|\\n)\\s*%1\\s+([^;]+);")
        .arg(QRegularExpression::escape(key)));
    const auto match = expression.match(source);
    return match.hasMatch() ? match.captured(1).trimmed() : QString();
}

QString stripKnownPatchEntries(QString block)
{
    static const QRegularExpression known(QStringLiteral(
        "(?:^|\\n)[ \\t]*(?:type|value|gradient|refValue|refGradient|valueFraction|"
        "inletValue|freestreamValue|uniformValue)[ \\t]+[^;]*;[ \\t]*"));
    block.remove(known);
    return block.trimmed();
}

bool parseUniformVector(const QString& entry, std::array<double, 3>* values)
{
    if (values == nullptr) return false;
    static const QRegularExpression vector(QStringLiteral(
        "(?:uniform\\s+)?\\(?\\s*([+-]?(?:[0-9]+(?:\\.[0-9]*)?|\\.[0-9]+)(?:[eE][+-]?[0-9]+)?)\\s+"
        "([+-]?(?:[0-9]+(?:\\.[0-9]*)?|\\.[0-9]+)(?:[eE][+-]?[0-9]+)?)\\s+"
        "([+-]?(?:[0-9]+(?:\\.[0-9]*)?|\\.[0-9]+)(?:[eE][+-]?[0-9]+)?)\\s*\\)?"));
    const auto match = vector.match(entry);
    if (!match.hasMatch()) return false;
    for (int i = 0; i < 3; ++i) {
        bool ok = false;
        const double value = match.captured(i + 1).toDouble(&ok);
        if (!ok || !std::isfinite(value)) return false;
        (*values)[static_cast<std::size_t>(i)] = value;
    }
    return true;
}

bool parseUniformScalar(const QString& entry, double* value)
{
    if (value == nullptr) return false;
    static const QRegularExpression scalar(QStringLiteral(
        "(?:uniform\\s+)?([+-]?(?:[0-9]+(?:\\.[0-9]*)?|\\.[0-9]+)(?:[eE][+-]?[0-9]+)?)"));
    const auto match = scalar.match(entry);
    if (!match.hasMatch()) return false;
    bool ok = false;
    const double parsed = match.captured(1).toDouble(&ok);
    if (!ok || !std::isfinite(parsed)) return false;
    *value = parsed;
    return true;
}

QString firstAvailableEntry(const QString& block, const QStringList& keys)
{
    for (const QString& key : keys) {
        const QString value = dictionaryEntry(block, key);
        if (!value.isEmpty()) return value;
    }
    return {};
}

} // namespace

PhysicsSetupDialog::PhysicsSetupDialog(
    const std::filesystem::path& caseDirectory,
    std::vector<cfdworkbench::openfoam::CasePatchDefinition> patches,
    QWidget* parent,
    const QString& initialPage)
    : QDialog(parent), m_caseDirectory(caseDirectory)
{
    using namespace cfdworkbench::openfoam;
    setObjectName(QStringLiteral("physicsSetupDialog"));
    const bool reducedPressureCase = std::filesystem::is_regular_file(caseDirectory / ".cfdworkbench-vof-generated")
        || std::filesystem::is_regular_file(caseDirectory / "system" / "cfdw-vof.properties");
    const QString pressureFieldName = reducedPressureCase ? QStringLiteral("p_rgh") : QStringLiteral("p");
    const QString pressureUnit = reducedPressureCase ? QStringLiteral("Pa") : QStringLiteral("m²/s²");
    QString taskName = QStringLiteral("0/U and 0/%1").arg(pressureFieldName);
    if (initialPage == QStringLiteral("materials")) taskName = QStringLiteral("physicalProperties");
    else if (initialPage == QStringLiteral("models")) taskName = QStringLiteral("momentumTransport");
    else if (initialPage == QStringLiteral("schemes") || initialPage == QStringLiteral("numericalSchemes")) taskName = QStringLiteral("fvSchemes");
    else if (initialPage == QStringLiteral("boundaries") || initialPage == QStringLiteral("boundaryConditions")) taskName = QStringLiteral("0/U and 0/%1 boundaryField").arg(pressureFieldName);
    else if (initialPage == QStringLiteral("initialization")) taskName = QStringLiteral("0/U and 0/%1 internalField").arg(pressureFieldName);
    setWindowTitle(QStringLiteral("%1 — OpenFOAM Foundation 14").arg(taskName));
    setWindowFlag(Qt::WindowMaximizeButtonHint, true);
    setSizeGripEnabled(true);
    setMinimumSize(620, 420);
    resize(1050, 740);

    auto* root = new QVBoxLayout(this);
    root->setContentsMargins(12, 12, 12, 12);
    root->setSpacing(9);

    auto* introduction = new QLabel(
        reducedPressureCase
            ? QStringLiteral("Configure incompressibleVoF flow with independent OpenFOAM U and p_rgh patch conditions. Pressure values are dynamic pressure in Pa. Mesh constraint patches (empty, symmetry, wedge, cyclic) retain matching field constraints. This writes Foundation 14 dictionaries and initial fields; it does not start the solver.")
            : QStringLiteral("Configure incompressible flow with independent OpenFOAM U and p patch conditions. The mesh constraint patches (empty, symmetry, wedge, cyclic) must retain matching field constraints. This writes Foundation 14 dictionaries and initial fields; it does not start the solver."), this);
    introduction->setWordWrap(true);
    root->addWidget(introduction);

    auto* caseLabel = new QLabel(QStringLiteral("Case: %1").arg(pathToQString(caseDirectory)), this);
    caseLabel->setObjectName(QStringLiteral("physicsCasePathLabel"));
    caseLabel->setTextInteractionFlags(Qt::TextSelectableByMouse);
    caseLabel->setWordWrap(true);
    root->addWidget(caseLabel);

    auto* fluidGroup = new QGroupBox(QStringLiteral("physicalProperties — incompressible Newtonian"), this);
    auto* fluidForm = new QFormLayout(fluidGroup);
    m_density = makeDouble(fluidGroup, 1000.0, 1.0e-9, 1.0e9, 8, 10.0);
    m_density->setObjectName(QStringLiteral("fluidDensitySpin"));
    m_dynamicViscosity = makeDouble(fluidGroup, 1.0e-6, 1.0e-15, 1.0e6, 14, 1.0e-6);
    m_dynamicViscosity->setObjectName(QStringLiteral("nuSpin"));
    {
        QFile properties(pathToQString(caseDirectory / "constant" / "physicalProperties"));
        if (properties.open(QIODevice::ReadOnly | QIODevice::Text)) {
            const QString contents = QString::fromUtf8(properties.readAll());
            const QString scalarPattern = QStringLiteral("([+-]?(?:[0-9]+(?:\\.[0-9]*)?|\\.[0-9]+)(?:[eE][+-]?[0-9]+)?)");
            const auto readScalar = [&contents, &scalarPattern](const QString& entry) {
                const QRegularExpression expression(QStringLiteral("\\b%1\\s+%2\\s*;").arg(entry, scalarPattern));
                const auto match = expression.match(contents);
                if (!match.hasMatch()) return std::numeric_limits<double>::quiet_NaN();
                bool ok = false;
                const double value = match.captured(1).toDouble(&ok);
                return ok ? value : std::numeric_limits<double>::quiet_NaN();
            };
            const double existingDensity = readScalar(QStringLiteral("rho"));
            const double existingNu = readScalar(QStringLiteral("nu"));
            if (std::isfinite(existingDensity) && existingDensity > 0.0
                && std::isfinite(existingNu) && existingNu > 0.0) {
                m_density->setValue(existingDensity);
                m_dynamicViscosity->setValue(existingNu);
            }
        }
    }
    fluidForm->addRow(QStringLiteral("rho [kg/m³]"), m_density);
    fluidForm->addRow(QStringLiteral("nu [m²/s]"), m_dynamicViscosity);
    auto* conversionNote = new QLabel(
        QStringLiteral("The solver uses kinematic viscosity nu = mu/rho [m²/s]. The Foundation 14 physicalProperties dictionary writes nu and rho; dynamic viscosity mu is converted to nu and is not a separate dictionary entry."), fluidGroup);
    conversionNote->setWordWrap(true);
    fluidForm->addRow(conversionNote);

    auto* modelGroup = new QGroupBox(QStringLiteral("Momentum transport model"), this);
    auto* modelForm = new QFormLayout(modelGroup);
    m_turbulenceModel = new QComboBox(modelGroup);
    m_turbulenceModel->setObjectName(QStringLiteral("turbulenceModelCombo"));
    m_turbulenceModel->addItem(QStringLiteral("Laminar"), static_cast<int>(TurbulenceModel::Laminar));
    m_turbulenceModel->addItem(QStringLiteral("RAS — kEpsilon"), static_cast<int>(TurbulenceModel::KEpsilon));
    m_turbulenceModel->addItem(QStringLiteral("RAS — RNGkEpsilon"), static_cast<int>(TurbulenceModel::RNGkEpsilon));
    m_turbulenceModel->addItem(QStringLiteral("RAS — realizableKE"), static_cast<int>(TurbulenceModel::RealizableKE));
    m_turbulenceModel->addItem(QStringLiteral("RAS — kOmega"), static_cast<int>(TurbulenceModel::KOmega));
    m_turbulenceModel->addItem(QStringLiteral("RAS — kOmega2006"), static_cast<int>(TurbulenceModel::KOmega2006));
    m_turbulenceModel->addItem(QStringLiteral("RAS — kOmegaSST"), static_cast<int>(TurbulenceModel::KOmegaSST));
    m_turbulenceModel->addItem(QStringLiteral("RAS — kOmegaSSTSAS"), static_cast<int>(TurbulenceModel::KOmegaSSTSAS));
    m_turbulenceModel->addItem(QStringLiteral("RAS — SpalartAllmaras"), static_cast<int>(TurbulenceModel::SpalartAllmaras));
    m_turbulenceModel->addItem(QStringLiteral("LES — Smagorinsky"), static_cast<int>(TurbulenceModel::LESSmagorinsky));
    m_turbulenceModel->addItem(QStringLiteral("LES — WALE"), static_cast<int>(TurbulenceModel::LESWALE));
    m_turbulenceModel->addItem(QStringLiteral("LES — kEqn"), static_cast<int>(TurbulenceModel::LESkEqn));
    m_turbulenceModel->addItem(QStringLiteral("LES — dynamicKEqn"), static_cast<int>(TurbulenceModel::LESdynamicKEqn));
    modelForm->addRow(QStringLiteral("Simulation model:"), m_turbulenceModel);
    m_turbulenceWallTreatment = new QComboBox(modelGroup);
    m_turbulenceWallTreatment->setObjectName(QStringLiteral("turbulenceWallTreatmentCombo"));
    m_turbulenceWallTreatment->addItem(QStringLiteral("Standard wall functions"),
        static_cast<int>(TurbulenceWallTreatment::StandardWallFunctions));
    m_turbulenceWallTreatment->addItem(QStringLiteral("Continuous Spalding wall function (nut)"),
        static_cast<int>(TurbulenceWallTreatment::ContinuousSpalding));
    const QString existingNut = readDictionaryFile(caseDirectory / "0" / "nut");
    m_turbulenceWallTreatment->setCurrentIndex(existingNut.contains(QStringLiteral("nutUSpaldingWallFunction")) ? 1 : 0);
    modelForm->addRow(QStringLiteral("RANS nut wall treatment"), m_turbulenceWallTreatment);
    m_shipCfdProfile = new QComboBox(modelGroup);
    m_shipCfdProfile->setObjectName(QStringLiteral("shipCfdTurbulenceProfileCombo"));
    m_shipCfdProfile->addItem(QStringLiteral("Custom — configure model and schemes separately"), QStringLiteral("custom"));
    m_shipCfdProfile->addItem(QStringLiteral("Ship resistance — k-ω SST + standard wall functions"), QStringLiteral("shipSstStandard"));
    m_shipCfdProfile->addItem(QStringLiteral("Ship resistance — k-ω SST + continuous Spalding"), QStringLiteral("shipSstSpalding"));
    m_shipCfdProfile->addItem(QStringLiteral("Ship resistance — k-ε + standard wall functions"), QStringLiteral("shipKEpsilonStandard"));
    m_shipCfdProfile->addItem(QStringLiteral("Ship resistance — k-ε + continuous Spalding"), QStringLiteral("shipKEpsilonSpalding"));
    m_shipCfdProfile->setToolTip(QStringLiteral(
        "A ship profile selects the RANS model, nut wall treatment and matching bounded second-order ship-CFD fvSchemes entries. "
        "It is available from the Models task and is written to the active case when you Apply."));
    modelForm->addRow(QStringLiteral("Ship-CFD turbulence preset"), m_shipCfdProfile);
    auto* wallTreatmentNote = new QLabel(QStringLiteral(
        "Standard wall functions are intended for wall-function meshes (typically y+ around 30–100). Continuous Spalding is a blended wall treatment, not a wall-resolved low-Re model. "
        "For wall-resolved SST, target y+≤1 and verify wall distance after the first run."), modelGroup);
    wallTreatmentNote->setWordWrap(true);
    modelForm->addRow(wallTreatmentNote);
    const QString existingTransport = readDictionaryFile(caseDirectory / "constant" / "momentumTransport");
    const QString simulationType = dictionaryEntry(existingTransport, QStringLiteral("simulationType"));
    if (simulationType == QStringLiteral("laminar")) {
        m_turbulenceModel->setCurrentIndex(m_turbulenceModel->findData(static_cast<int>(TurbulenceModel::Laminar)));
    } else if (simulationType == QStringLiteral("LES")) {
        const QString lesBlock = extractDictionaryBlock(existingTransport, QStringLiteral("LES"));
        const QString model = dictionaryEntry(lesBlock, QStringLiteral("model"));
        const std::map<QString, TurbulenceModel> lesModels = {
            {QStringLiteral("Smagorinsky"), TurbulenceModel::LESSmagorinsky},
            {QStringLiteral("WALE"), TurbulenceModel::LESWALE},
            {QStringLiteral("kEqn"), TurbulenceModel::LESkEqn},
            {QStringLiteral("dynamicKEqn"), TurbulenceModel::LESdynamicKEqn}
        };
        const auto found = lesModels.find(model);
        if (found != lesModels.end())
            m_turbulenceModel->setCurrentIndex(m_turbulenceModel->findData(static_cast<int>(found->second)));
        else if (!model.isEmpty()) m_unsupportedTransportModel = QStringLiteral("LES/%1").arg(model);
        else m_unsupportedTransportModel = QStringLiteral("LES (model entry missing)");
    } else if (simulationType == QStringLiteral("RAS")) {
        const QString rasBlock = extractDictionaryBlock(existingTransport, QStringLiteral("RAS"));
        const QString model = dictionaryEntry(rasBlock, QStringLiteral("model"));
        const std::map<QString, TurbulenceModel> rasModels = {
            {QStringLiteral("kEpsilon"), TurbulenceModel::KEpsilon},
            {QStringLiteral("RNGkEpsilon"), TurbulenceModel::RNGkEpsilon},
            {QStringLiteral("realizableKE"), TurbulenceModel::RealizableKE},
            {QStringLiteral("kOmega"), TurbulenceModel::KOmega},
            {QStringLiteral("kOmega2006"), TurbulenceModel::KOmega2006},
            {QStringLiteral("kOmegaSST"), TurbulenceModel::KOmegaSST},
            {QStringLiteral("kOmegaSSTSAS"), TurbulenceModel::KOmegaSSTSAS},
            {QStringLiteral("SpalartAllmaras"), TurbulenceModel::SpalartAllmaras}
        };
        const auto found = rasModels.find(model);
        if (found != rasModels.end())
            m_turbulenceModel->setCurrentIndex(m_turbulenceModel->findData(static_cast<int>(found->second)));
        else if (!model.isEmpty()) m_unsupportedTransportModel = QStringLiteral("RAS/%1").arg(model);
        else m_unsupportedTransportModel = QStringLiteral("RAS (model entry missing)");
    } else if (!simulationType.isEmpty()) {
        m_unsupportedTransportModel = simulationType;
    } else if (!existingTransport.trimmed().isEmpty()) {
        // Do not silently reinterpret an existing/partially specified dictionary
        // as laminar: leave it untouched until the user inspects native syntax.
        m_unsupportedTransportModel = QStringLiteral("momentumTransport (simulationType missing)");
    }
    if (!m_unsupportedTransportModel.isEmpty()) {
        m_turbulenceModel->setEnabled(false);
        auto* unsupportedNote = new QLabel(
            QStringLiteral("Existing Foundation 14 transport model '%1' is not represented by this structured editor. It will be preserved. Use Native OpenFOAM Dictionaries to edit it, or select a supported model only after explicitly converting the case.").arg(m_unsupportedTransportModel), modelGroup);
        unsupportedNote->setWordWrap(true);
        unsupportedNote->setObjectName(QStringLiteral("unsupportedTransportModelNotice"));
        modelForm->addRow(unsupportedNote);
    }

    auto* schemeGroup = new QGroupBox(QStringLiteral("Finite-volume discretisation — OpenFOAM Foundation 14"), this);
    auto* schemeForm = new QFormLayout(schemeGroup);
    auto makeSchemeCombo = [schemeGroup](const QString& name, const QStringList& options) {
        auto* combo = new QComboBox(schemeGroup);
        combo->setObjectName(name);
        combo->setEditable(true);
        combo->addItem(QStringLiteral("Use case default"), QString());
        for (const auto& option : options) combo->addItem(option, option);
        combo->setToolTip(QStringLiteral("Select a Foundation 14 scheme. Use case default leaves the existing fvSchemes entry unchanged."));
        return combo;
    };
    m_schemeProfile = new QComboBox(schemeGroup);
    m_schemeProfile->setObjectName(QStringLiteral("incompressibleSchemeProfileCombo"));
    m_schemeProfile->addItem(QStringLiteral("Custom / per-term"), QStringLiteral("custom"));
    m_schemeProfile->addItem(QStringLiteral("Robust — bounded first order"), QStringLiteral("robust"));
    m_schemeProfile->addItem(QStringLiteral("Balanced — second order"), QStringLiteral("balanced"));
    m_schemeProfile->addItem(QStringLiteral("High resolution — limited higher order"), QStringLiteral("highResolution"));
    m_schemeProfile->addItem(QStringLiteral("Ship RANS — k-ω SST (balanced second order)"), QStringLiteral("shipSst"));
    m_schemeProfile->addItem(QStringLiteral("Ship RANS comparison — k-ε (balanced second order)"), QStringLiteral("shipKEpsilon"));
    m_schemeProfile->setToolTip(QStringLiteral("Applies a recommended incompressible-flow scheme profile to the fields below. All entries remain individually editable; time integration is selected separately."));
    schemeForm->addRow(QStringLiteral("Incompressible scheme profile"), m_schemeProfile);
    m_ddtScheme = makeSchemeCombo(QStringLiteral("ddtSchemeCombo"), {
        QStringLiteral("steadyState"), QStringLiteral("Euler"), QStringLiteral("backward"),
        QStringLiteral("CrankNicolson 0.5"), QStringLiteral("CrankNicolson 0.9"), QStringLiteral("CrankNicolson 1"), QStringLiteral("localEuler")});
    m_d2dt2Scheme = new QComboBox(schemeGroup);
    m_d2dt2Scheme->setObjectName(QStringLiteral("d2dt2SchemeCombo"));
    m_d2dt2Scheme->addItem(QStringLiteral("Euler"), QStringLiteral("Euler"));
    m_d2dt2Scheme->setToolTip(QStringLiteral("OpenFOAM Foundation 14 provides Euler as the supported d2dt2Schemes/default scheme."));
    m_gradientScheme = makeSchemeCombo(QStringLiteral("gradientSchemeCombo"), {
        QStringLiteral("Gauss linear"), QStringLiteral("cellLimited Gauss linear 1"),
        QStringLiteral("cellLimited Gauss linear 0.5"), QStringLiteral("leastSquares"), QStringLiteral("Gauss cubic")});
    m_convectionScheme = makeSchemeCombo(QStringLiteral("convectionSchemeCombo"), {
        QStringLiteral("Gauss upwind"), QStringLiteral("bounded Gauss upwind"),
        QStringLiteral("Gauss linear"), QStringLiteral("Gauss linearUpwind grad(U)"),
        QStringLiteral("Gauss linearUpwindV grad(U)"), QStringLiteral("bounded Gauss linearUpwindV grad(U)"),
        QStringLiteral("Gauss LUST grad(U)"), QStringLiteral("bounded Gauss LUST grad(U)"),
        QStringLiteral("Gauss limitedLinearV 1"), QStringLiteral("bounded Gauss limitedLinearV 1"),
        QStringLiteral("Gauss limitedLinear 1"), QStringLiteral("bounded Gauss limitedLinear 1")});
    m_laplacianScheme = makeSchemeCombo(QStringLiteral("laplacianSchemeCombo"), {
        QStringLiteral("Gauss linear corrected"), QStringLiteral("Gauss linear limited corrected 0.33"),
        QStringLiteral("Gauss linear limited corrected 0.5"), QStringLiteral("Gauss linear uncorrected"),
        QStringLiteral("Gauss linear orthogonal")});
    m_interpolationScheme = makeSchemeCombo(QStringLiteral("interpolationSchemeCombo"), {
        QStringLiteral("linear"), QStringLiteral("cubic"), QStringLiteral("harmonic"),
        QStringLiteral("midPoint"), QStringLiteral("skewCorrected"), QStringLiteral("upwind"), QStringLiteral("downwind")});
    m_surfaceNormalGradientScheme = makeSchemeCombo(QStringLiteral("surfaceNormalGradientSchemeCombo"), {
        QStringLiteral("corrected"), QStringLiteral("limited corrected 0.33"),
        QStringLiteral("limited corrected 0.5"), QStringLiteral("orthogonal"), QStringLiteral("uncorrected")});
    schemeForm->addRow(QStringLiteral("First time derivative ddtSchemes/default"), m_ddtScheme);
    schemeForm->addRow(QStringLiteral("Second time derivative d2dt2Schemes/default"), m_d2dt2Scheme);
    schemeForm->addRow(QStringLiteral("Gradient gradSchemes/default"), m_gradientScheme);
    schemeForm->addRow(QStringLiteral("Momentum convection div(phi,U) — vector"), m_convectionScheme);
    schemeForm->addRow(QStringLiteral("RAS scalar convection div(phi,k/epsilon/omega)"), m_turbulenceConvectionScheme);
    schemeForm->addRow(QStringLiteral("Laplacian laplacianSchemes/default"), m_laplacianScheme);
    schemeForm->addRow(QStringLiteral("Interpolation interpolationSchemes/default"), m_interpolationScheme);
    schemeForm->addRow(QStringLiteral("Surface-normal gradient snGradSchemes/default"), m_surfaceNormalGradientScheme);
    m_wallDistanceMethod = makeSchemeCombo(QStringLiteral("wallDistanceMethodCombo"), {
        QStringLiteral("meshWave"), QStringLiteral("Poisson"), QStringLiteral("advectionDiffusion")});
    schemeForm->addRow(QStringLiteral("Wall distance wallDist/method (RAS)"), m_wallDistanceMethod);
    // Pre-populate every structured scheme control from the active case. Merely
    // opening this editor must not replace a user's existing discretisation.
    const QString existingSchemes = readDictionaryFile(caseDirectory / "system" / "fvSchemes");
    const QString ddtBlock = extractDictionaryBlock(existingSchemes, QStringLiteral("ddtSchemes"));
    const QString d2dt2Block = extractDictionaryBlock(existingSchemes, QStringLiteral("d2dt2Schemes"));
    const QString gradBlock = extractDictionaryBlock(existingSchemes, QStringLiteral("gradSchemes"));
    const QString divBlock = extractDictionaryBlock(existingSchemes, QStringLiteral("divSchemes"));
    const QString laplacianBlock = extractDictionaryBlock(existingSchemes, QStringLiteral("laplacianSchemes"));
    const QString interpolationBlock = extractDictionaryBlock(existingSchemes, QStringLiteral("interpolationSchemes"));
    const QString snGradBlock = extractDictionaryBlock(existingSchemes, QStringLiteral("snGradSchemes"));
    const QString wallDistBlock = extractDictionaryBlock(existingSchemes, QStringLiteral("wallDist"));
    const auto restoreScheme = [](QComboBox* control, const QString& value) {
        if (control != nullptr && !value.trimmed().isEmpty()) control->setCurrentText(value.trimmed());
    };
    restoreScheme(m_ddtScheme, dictionaryEntry(ddtBlock, QStringLiteral("default")));
    restoreScheme(m_d2dt2Scheme, dictionaryEntry(d2dt2Block, QStringLiteral("default")));
    restoreScheme(m_gradientScheme, dictionaryEntry(gradBlock, QStringLiteral("default")));
    restoreScheme(m_convectionScheme, dictionaryEntry(divBlock, QStringLiteral("div(phi,U)")));
    QString turbulenceDiv = dictionaryEntry(divBlock, QStringLiteral("div(phi,k)"));
    if (turbulenceDiv.isEmpty()) turbulenceDiv = dictionaryEntry(divBlock, QStringLiteral("div(phi,epsilon)"));
    if (turbulenceDiv.isEmpty()) turbulenceDiv = dictionaryEntry(divBlock, QStringLiteral("div(phi,omega)"));
    restoreScheme(m_turbulenceConvectionScheme, turbulenceDiv);
    restoreScheme(m_laplacianScheme, dictionaryEntry(laplacianBlock, QStringLiteral("default")));
    restoreScheme(m_interpolationScheme, dictionaryEntry(interpolationBlock, QStringLiteral("default")));
    restoreScheme(m_surfaceNormalGradientScheme, dictionaryEntry(snGradBlock, QStringLiteral("default")));
    restoreScheme(m_wallDistanceMethod, dictionaryEntry(wallDistBlock, QStringLiteral("method")));

    auto* patchGroup = new QGroupBox(QStringLiteral("Field-specific boundary conditions"), this);
    auto* patchLayout = new QVBoxLayout(patchGroup);
    auto* patchNote = new QLabel(
        QStringLiteral("Set U and p independently for every patch. The condition name is written to the matching field boundaryField. "
                       "Common Foundation 14 conditions are listed; the condition combo is editable for other types available in local foamToC -vectorBCs / -scalarBCs. "
                       "Values are per-patch. Add any condition-specific dictionary entries (including nested dictionaries for coded/custom types) in the Extra columns. "
                       "Mesh constraints are enforced for empty, symmetry, wedge and cyclic patches."), patchGroup);
    patchNote->setWordWrap(true);
    patchLayout->addWidget(patchNote);

    m_patchTable = new QTableWidget(static_cast<int>(patches.size()), 10, patchGroup);
    m_patchTable->setObjectName(QStringLiteral("physicsBoundaryPatchTable"));
    m_patchTable->setHorizontalHeaderLabels({QStringLiteral("Patch"), QStringLiteral("Mesh type"),
        QStringLiteral("U condition"), QStringLiteral("p condition"), QStringLiteral("Ux"),
        QStringLiteral("Uy"), QStringLiteral("Uz"), QStringLiteral("p value"),
        QStringLiteral("Extra U entries"), QStringLiteral("Extra p entries")});
    m_patchTable->horizontalHeader()->setSectionResizeMode(0, QHeaderView::Stretch);
    for (int column = 1; column < 10; ++column)
        m_patchTable->horizontalHeader()->setSectionResizeMode(column, QHeaderView::ResizeToContents);
    m_patchTable->verticalHeader()->setVisible(false);
    m_patchTable->setAlternatingRowColors(true);
    m_patchTable->setSelectionBehavior(QAbstractItemView::SelectRows);
    m_patchTable->setMinimumHeight(230);

    const QStringList uConditions{
        QStringLiteral("fixedValue"), QStringLiteral("fixedGradient"), QStringLiteral("zeroGradient"),
        QStringLiteral("calculated"), QStringLiteral("mixed"), QStringLiteral("directionMixed"),
        QStringLiteral("noSlip"), QStringLiteral("slip"), QStringLiteral("symmetry"),
        QStringLiteral("empty"), QStringLiteral("wedge"), QStringLiteral("cyclic"),
        QStringLiteral("inletOutlet"), QStringLiteral("pressureInletOutletVelocity"),
        QStringLiteral("movingWallVelocity"),
        QStringLiteral("freestream"), QStringLiteral("freestreamVelocity"), QStringLiteral("flowRateInletVelocity"),
        QStringLiteral("flowRateOutletVelocity"), QStringLiteral("pressureDirectedInletVelocity"),
        QStringLiteral("pressureDirectedInletOutletVelocity"), QStringLiteral("pressureInletUniformVelocity"),
        QStringLiteral("fixedNormalInletOutletVelocity"), QStringLiteral("fixedNormalSlip"),
        QStringLiteral("uniformFixedValue"), QStringLiteral("uniformFixedGradient"),
        QStringLiteral("fixedProfile"), QStringLiteral("functionalFixedValue"),
        QStringLiteral("codedFixedValue"), QStringLiteral("codedMixed"),
        QStringLiteral("advective"), QStringLiteral("translatingWallVelocity"),
        QStringLiteral("rotatingWallVelocity"), QStringLiteral("partialSlip")};
    QStringList pConditions{
        QStringLiteral("fixedValue"), QStringLiteral("fixedGradient"), QStringLiteral("zeroGradient"),
        QStringLiteral("calculated"), QStringLiteral("mixed"),
        QStringLiteral("fixedFluxPressure"), QStringLiteral("totalPressure"),
        QStringLiteral("inletOutlet"), QStringLiteral("symmetry"), QStringLiteral("empty"),
        QStringLiteral("wedge"), QStringLiteral("cyclic"), QStringLiteral("freestreamPressure"),
        QStringLiteral("outletInlet"), QStringLiteral("fixedMean"), QStringLiteral("uniformFixedValue"),
        QStringLiteral("uniformFixedGradient"), QStringLiteral("functionalFixedValue"),
        QStringLiteral("codedFixedValue"), QStringLiteral("codedMixed"), QStringLiteral("advective")};
    if (reducedPressureCase) {
        pConditions << QStringLiteral("prghPressure") << QStringLiteral("prghTotalPressure");
    }
    const auto roleU = [](BoundaryRole role) -> QString {
        switch (role) {
        case BoundaryRole::Inlet: return QStringLiteral("fixedValue");
        case BoundaryRole::Outlet: return QStringLiteral("pressureInletOutletVelocity");
        case BoundaryRole::Wall: return QStringLiteral("noSlip");
        case BoundaryRole::MovingWall: return QStringLiteral("fixedValue");
        case BoundaryRole::Symmetry: return QStringLiteral("symmetry");
        case BoundaryRole::Empty: return QStringLiteral("empty");
        case BoundaryRole::Open: return QStringLiteral("zeroGradient");
        case BoundaryRole::Unassigned: return QStringLiteral("zeroGradient");
        }
        return QStringLiteral("zeroGradient");
    };
    const auto roleP = [reducedPressureCase](BoundaryRole role) -> QString {
        switch (role) {
        case BoundaryRole::Outlet: return QStringLiteral("fixedValue");
        case BoundaryRole::Symmetry: return QStringLiteral("symmetry");
        case BoundaryRole::Empty: return QStringLiteral("empty");
        case BoundaryRole::Wall: return reducedPressureCase ? QStringLiteral("fixedFluxPressure") : QStringLiteral("zeroGradient");
        default: return QStringLiteral("zeroGradient");
        }
    };
    const QString existingU = readDictionaryFile(caseDirectory / "0" / "U");
    const QString existingP = readDictionaryFile(caseDirectory / "0" / pressureFieldName.toStdString());
    const QString existingUBoundary = extractDictionaryBlock(existingU, QStringLiteral("boundaryField"));
    const QString existingPBoundary = extractDictionaryBlock(existingP, QStringLiteral("boundaryField"));
    std::array<double, 3> existingInletVelocity{{1.0, 0.0, 0.0}};
    std::array<double, 3> existingMovingWallVelocity{{1.0, 0.0, 0.0}};
    bool foundExistingInletVelocity = false;
    bool foundExistingMovingWallVelocity = false;

    for (qsizetype row = 0; row < static_cast<qsizetype>(patches.size()); ++row) {
        const auto& patch = patches.at(static_cast<std::size_t>(row));
        const int r = static_cast<int>(row);
        auto* nameItem = new QTableWidgetItem(QString::fromStdString(patch.name));
        nameItem->setFlags(nameItem->flags() & ~Qt::ItemIsEditable);
        m_patchTable->setItem(r, 0, nameItem);
        auto* typeItem = new QTableWidgetItem(QString::fromStdString(patch.meshType));
        typeItem->setFlags(typeItem->flags() & ~Qt::ItemIsEditable);
        m_patchTable->setItem(r, 1, typeItem);

        auto* uCombo = new QComboBox(m_patchTable);
        uCombo->setEditable(true);
        uCombo->addItems(uConditions);
        uCombo->setObjectName(QStringLiteral("velocityCondition_%1").arg(QString::fromStdString(patch.name)));
        uCombo->setCurrentText(roleU(patch.suggestedRole));
        auto* pCombo = new QComboBox(m_patchTable);
        pCombo->setEditable(true);
        pCombo->addItems(pConditions);
        pCombo->setObjectName(QStringLiteral("pressureCondition_%1").arg(QString::fromStdString(patch.name)));
        pCombo->setCurrentText(roleP(patch.suggestedRole));
        const auto meshType = QString::fromStdString(patch.meshType).toLower();
        if (meshType == QStringLiteral("empty") || meshType == QStringLiteral("wedge")
            || meshType == QStringLiteral("cyclic") || meshType == QStringLiteral("cyclicami")
            || meshType == QStringLiteral("symmetry") || meshType == QStringLiteral("symmetryplane")) {
            const QString constraint = meshType == QStringLiteral("symmetryplane") ? QStringLiteral("symmetry")
                : meshType == QStringLiteral("cyclicami") ? QStringLiteral("cyclic") : meshType;
            uCombo->setCurrentText(constraint);
            pCombo->setCurrentText(constraint);
            uCombo->setEnabled(false);
            pCombo->setEnabled(false);
        }
        m_patchTable->setCellWidget(r, 2, uCombo);
        m_patchTable->setCellWidget(r, 3, pCombo);
        const double defaultSpeed = (patch.suggestedRole == BoundaryRole::Inlet
            || patch.suggestedRole == BoundaryRole::MovingWall) ? 1.0 : 0.0;
        for (int axis = 0; axis < 3; ++axis) {
            auto* spin = makeDouble(m_patchTable, axis == 0 ? defaultSpeed : 0.0,
                                    -1.0e9, 1.0e9, 8, 0.1);
            spin->setObjectName(QStringLiteral("patchU%1_%2").arg(axis).arg(QString::fromStdString(patch.name)));
            m_patchTable->setCellWidget(r, 4 + axis, spin);
        }
        auto* pSpin = makeDouble(m_patchTable, 0.0, -1.0e12, 1.0e12, 10, 0.1);
        pSpin->setObjectName(QStringLiteral("patchP_%1").arg(QString::fromStdString(patch.name)));
        m_patchTable->setCellWidget(r, 7, pSpin);
        auto* uExtra = new QPlainTextEdit(m_patchTable);
        uExtra->setMaximumHeight(64);
        uExtra->setPlaceholderText(QStringLiteral("key value;\ncustomDictionary { ... }"));
        uExtra->setToolTip(QStringLiteral("Additional multiline OpenFOAM U patch dictionary entries, including nested dictionaries for parameterised/custom boundary conditions."));
        m_patchTable->setCellWidget(r, 8, uExtra);
        auto* pExtra = new QPlainTextEdit(m_patchTable);
        pExtra->setMaximumHeight(64);
        pExtra->setPlaceholderText(QStringLiteral("key value;\ncustomDictionary { ... }"));
        pExtra->setToolTip(QStringLiteral("Additional multiline OpenFOAM p patch dictionary entries, including nested dictionaries for parameterised/custom boundary conditions."));
        m_patchTable->setCellWidget(r, 9, pExtra);

        // Restore the actual existing per-patch U/p setup rather than silently
        // replacing a previously configured case with role-based defaults.
        const QString patchName = QString::fromStdString(patch.name);
        const QString uBlock = extractDictionaryBlock(existingUBoundary, patchName);
        const QString pBlock = extractDictionaryBlock(existingPBoundary, patchName);
        const QString existingUType = dictionaryEntry(uBlock, QStringLiteral("type"));
        const QString existingPType = dictionaryEntry(pBlock, QStringLiteral("type"));
        if (!existingUType.isEmpty()) uCombo->setCurrentText(existingUType);
        if (!existingPType.isEmpty()) pCombo->setCurrentText(existingPType);
        const QString uValue = firstAvailableEntry(uBlock, {QStringLiteral("value"), QStringLiteral("refValue"),
            QStringLiteral("inletValue"), QStringLiteral("freestreamValue"), QStringLiteral("gradient")});
        const QString pValue = firstAvailableEntry(pBlock, {QStringLiteral("value"), QStringLiteral("refValue"),
            QStringLiteral("inletValue"), QStringLiteral("gradient"), QStringLiteral("p0")});
        std::array<double, 3> existingVelocity{};
        if (parseUniformVector(uValue, &existingVelocity)) {
            for (int axis = 0; axis < 3; ++axis) {
                if (auto* spin = qobject_cast<QDoubleSpinBox*>(m_patchTable->cellWidget(r, 4 + axis)))
                    spin->setValue(existingVelocity[static_cast<std::size_t>(axis)]);
            }
            if (patch.suggestedRole == BoundaryRole::Inlet && !foundExistingInletVelocity) {
                existingInletVelocity = existingVelocity;
                foundExistingInletVelocity = true;
            }
            if (patch.suggestedRole == BoundaryRole::MovingWall && !foundExistingMovingWallVelocity) {
                existingMovingWallVelocity = existingVelocity;
                foundExistingMovingWallVelocity = true;
            }
        }
        double existingPressure = 0.0;
        if (parseUniformScalar(pValue, &existingPressure)) {
            if (auto* spin = qobject_cast<QDoubleSpinBox*>(m_patchTable->cellWidget(r, 7)))
                spin->setValue(existingPressure);
        }
        const QString uExtraText = stripKnownPatchEntries(uBlock);
        const QString pExtraText = stripKnownPatchEntries(pBlock);
        if (auto* edit = qobject_cast<QPlainTextEdit*>(m_patchTable->cellWidget(r, 8))) edit->setPlainText(uExtraText);
        if (auto* edit = qobject_cast<QPlainTextEdit*>(m_patchTable->cellWidget(r, 9))) edit->setPlainText(pExtraText);
    }
    patchLayout->addWidget(m_patchTable);

    auto* conditionGroup = new QGroupBox(QStringLiteral("Boundary values and initialisation"), this);
    auto* conditionForm = new QFormLayout(conditionGroup);
    auto makeVectorRow = [conditionGroup, this](const QString& prefix,
                                                 QDoubleSpinBox** controls,
                                                 const std::array<double, 3>& defaults) {
        auto* row = new QWidget(conditionGroup);
        auto* layout = new QHBoxLayout(row);
        layout->setContentsMargins(0, 0, 0, 0);
        const std::array<QString, 3> axes{{QStringLiteral("X"), QStringLiteral("Y"), QStringLiteral("Z")}};
        for (int axis = 0; axis < 3; ++axis) {
            auto* label = new QLabel(axes.at(static_cast<std::size_t>(axis)), row);
            controls[axis] = makeDouble(row, defaults.at(static_cast<std::size_t>(axis)), -1.0e9, 1.0e9, 9, 0.1);
            controls[axis]->setObjectName(prefix + axes.at(static_cast<std::size_t>(axis)) + QStringLiteral("Spin"));
            layout->addWidget(label);
            layout->addWidget(controls[axis], 1);
        }
        return row;
    };
    const std::array<double, 3> inletDefaults{{1.0, 0.0, 0.0}};
    const std::array<double, 3> movingWallDefaults{{1.0, 0.0, 0.0}};
    const std::array<double, 3> initialDefaults{{0.0, 0.0, 0.0}};
    conditionForm->addRow(QStringLiteral("Inlet velocity [m/s]"), makeVectorRow(QStringLiteral("inletVelocity"), m_inletVelocity, inletDefaults));
    conditionForm->addRow(QStringLiteral("Moving-wall velocity [m/s]"), makeVectorRow(QStringLiteral("movingWallVelocity"), m_movingWallVelocity, movingWallDefaults));
    conditionForm->addRow(QStringLiteral("Initial internal U [m/s]"), makeVectorRow(QStringLiteral("initialVelocity"), m_initialVelocity, initialDefaults));
    if (foundExistingInletVelocity) {
        for (int axis = 0; axis < 3; ++axis) m_inletVelocity[axis]->setValue(existingInletVelocity[static_cast<std::size_t>(axis)]);
    }
    if (foundExistingMovingWallVelocity) {
        for (int axis = 0; axis < 3; ++axis) m_movingWallVelocity[axis]->setValue(existingMovingWallVelocity[static_cast<std::size_t>(axis)]);
    }
    m_outletPressure = makeDouble(conditionGroup, 0.0, -1.0e12, 1.0e12, 10, 0.1);
    m_outletPressure->setObjectName(QStringLiteral("outletPressureSpin"));
    m_initialPressure = makeDouble(conditionGroup, 0.0, -1.0e12, 1.0e12, 10, 0.1);
    m_initialPressure->setObjectName(QStringLiteral("initialPressureSpin"));
    m_referenceCell = new QSpinBox(conditionGroup);
    m_referenceCell->setObjectName(QStringLiteral("pressureReferenceCellSpin"));
    m_referenceCell->setRange(0, 2000000000);
    m_referenceCell->setValue(0);
    m_referencePressure = makeDouble(conditionGroup, 0.0, -1.0e12, 1.0e12, 10, 0.1);
    m_referencePressure->setObjectName(QStringLiteral("pressureReferenceValueSpin"));
    std::array<double, 3> existingInitialVelocity{};
    if (parseUniformVector(dictionaryEntry(existingU, QStringLiteral("internalField")), &existingInitialVelocity)) {
        for (int axis = 0; axis < 3; ++axis) m_initialVelocity[axis]->setValue(existingInitialVelocity[static_cast<std::size_t>(axis)]);
    }
    double existingInitialPressure = 0.0;
    if (parseUniformScalar(dictionaryEntry(existingP, QStringLiteral("internalField")), &existingInitialPressure))
        m_initialPressure->setValue(existingInitialPressure);
    // Pressure reference belongs to the active SIMPLE/PISO/PIMPLE block. Read
    // it from the case so opening another task cannot silently reset it.
    const QString existingSolution = readDictionaryFile(caseDirectory / "system" / "fvSolution");
    QString activeAlgorithm = extractDictionaryBlock(existingSolution, QStringLiteral("PIMPLE"));
    if (activeAlgorithm.isEmpty()) activeAlgorithm = extractDictionaryBlock(existingSolution, QStringLiteral("PISO"));
    if (activeAlgorithm.isEmpty()) activeAlgorithm = extractDictionaryBlock(existingSolution, QStringLiteral("SIMPLE"));
    bool refCellOk = false;
    const int existingRefCell = dictionaryEntry(activeAlgorithm, QStringLiteral("pRefCell")).toInt(&refCellOk);
    if (refCellOk && existingRefCell >= 0) m_referenceCell->setValue(existingRefCell);
    double existingRefValue = 0.0;
    if (parseUniformScalar(dictionaryEntry(activeAlgorithm, QStringLiteral("pRefValue")), &existingRefValue))
        m_referencePressure->setValue(existingRefValue);
    conditionForm->addRow(QStringLiteral("Outlet %1 [%2]").arg(pressureFieldName, pressureUnit), m_outletPressure);
    conditionForm->addRow(QStringLiteral("Initial internal %1 [%2]").arg(pressureFieldName, pressureUnit), m_initialPressure);
    conditionForm->addRow(QStringLiteral("Pressure reference cell"), m_referenceCell);
    conditionForm->addRow(QStringLiteral("Pressure reference value [%1]").arg(pressureUnit), m_referencePressure);

    auto* turbulenceGroup = new QGroupBox(QStringLiteral("Turbulence initialisation (RAS only)"), this);
    auto* turbulenceForm = new QFormLayout(turbulenceGroup);
    m_turbulenceIntensity = makeDouble(turbulenceGroup, 0.05, 0.0001, 0.9999, 4, 0.01);
    m_turbulenceIntensity->setObjectName(QStringLiteral("turbulenceIntensitySpin"));
    m_turbulenceLengthScale = makeDouble(turbulenceGroup, 0.01, 1.0e-9, 1.0e6, 8, 0.001);
    m_turbulenceLengthScale->setObjectName(QStringLiteral("turbulenceLengthScaleSpin"));
    turbulenceForm->addRow(QStringLiteral("Turbulence intensity I [fraction]"), m_turbulenceIntensity);
    turbulenceForm->addRow(QStringLiteral("Turbulence length scale [m]"), m_turbulenceLengthScale);
    const auto readFieldInternalScalar = [&caseDirectory](const QString& field) {
        const QString contents = readDictionaryFile(caseDirectory / "0" / field.toStdString());
        double value = std::numeric_limits<double>::quiet_NaN();
        parseUniformScalar(dictionaryEntry(contents, QStringLiteral("internalField")), &value);
        return value;
    };
    const double existingK = readFieldInternalScalar(QStringLiteral("k"));
    const double existingEpsilon = readFieldInternalScalar(QStringLiteral("epsilon"));
    const double existingOmega = readFieldInternalScalar(QStringLiteral("omega"));
    const std::array<double, 3> characteristic = foundExistingInletVelocity
        ? existingInletVelocity : existingMovingWallVelocity;
    const double speed = std::sqrt(characteristic[0]*characteristic[0] + characteristic[1]*characteristic[1] + characteristic[2]*characteristic[2]);
    constexpr double cMu = 0.09;
    if (std::isfinite(existingK) && existingK > 0.0 && std::isfinite(speed) && speed > 0.0) {
        const double inferredIntensity = std::sqrt(existingK / (1.5 * speed * speed));
        if (std::isfinite(inferredIntensity) && inferredIntensity > 0.0 && inferredIntensity < 1.0)
            m_turbulenceIntensity->setValue(inferredIntensity);
        double inferredLength = std::numeric_limits<double>::quiet_NaN();
        if (std::isfinite(existingEpsilon) && existingEpsilon > 0.0)
            inferredLength = std::pow(cMu, 0.75) * std::pow(existingK, 1.5) / existingEpsilon;
        else if (std::isfinite(existingOmega) && existingOmega > 0.0)
            inferredLength = std::sqrt(existingK) / (std::pow(cMu, 0.25) * existingOmega);
        if (std::isfinite(inferredLength) && inferredLength > 0.0) m_turbulenceLengthScale->setValue(inferredLength);
    }
    auto* derivedNote = new QLabel(
        QStringLiteral("k = 1.5(UI)²; ε = Cμ^(3/4) k^(3/2)/L; ω = √k/(Cμ^(1/4)L), with Cμ = 0.09. "
                       "The selected model determines which turbulence fields are written."), turbulenceGroup);
    derivedNote->setWordWrap(true);
    turbulenceForm->addRow(derivedNote);

    auto* tabs = new QTabWidget(this);
    tabs->setObjectName(QStringLiteral("physicsTaskTabs"));
    auto addTabPage = [tabs](const QString& title, const QString& objectName,
                             const std::vector<QWidget*>& widgets) {
        auto* page = new QWidget;
        page->setObjectName(objectName);
        auto* layout = new QVBoxLayout(page);
        layout->setContentsMargins(8, 8, 8, 8);
        for (auto* widget : widgets) layout->addWidget(widget);
        layout->addStretch(1);
        auto* scroll = new QScrollArea(tabs);
        scroll->setWidgetResizable(true);
        scroll->setFrameShape(QFrame::NoFrame);
        scroll->setWidget(page);
        tabs->addTab(scroll, title);
    };
    addTabPage(QStringLiteral("physicalProperties"), QStringLiteral("physicsMaterialsPage"), {fluidGroup});
    addTabPage(QStringLiteral("momentumTransport"), QStringLiteral("physicsModelsPage"), {modelGroup, turbulenceGroup});
    addTabPage(QStringLiteral("fvSchemes"), QStringLiteral("physicsSchemesPage"), {schemeGroup});
    addTabPage(QStringLiteral("Boundary Conditions"), QStringLiteral("physicsBoundariesPage"), {patchGroup});
    addTabPage(QStringLiteral("Initialization"), QStringLiteral("physicsInitializationPage"), {conditionGroup});
    int selectedTab = 0;
    if (initialPage == QStringLiteral("models")) selectedTab = 1;
    else if (initialPage == QStringLiteral("schemes") || initialPage == QStringLiteral("numericalSchemes")) selectedTab = 2;
    else if (initialPage == QStringLiteral("boundaries") || initialPage == QStringLiteral("boundaryConditions")) selectedTab = 3;
    else if (initialPage == QStringLiteral("initialization")) selectedTab = 4;
    tabs->setCurrentIndex(selectedTab);
    // Every Simulation Tree leaf opens one focused task. Never expose the legacy
    // all-in-one Engineering Physics tab strip from normal Workbench routing.
    tabs->tabBar()->setVisible(false);
    root->addWidget(tabs, 1);

    connect(m_schemeProfile, qOverload<int>(&QComboBox::currentIndexChanged), this, [this](int index) {
        const QString profile = m_schemeProfile->itemData(index).toString();
        if (profile == QStringLiteral("custom")) return;
        if (profile == QStringLiteral("robust")) {
            m_gradientScheme->setCurrentText(QStringLiteral("Gauss linear"));
            m_convectionScheme->setCurrentText(QStringLiteral("bounded Gauss upwind"));
            m_turbulenceConvectionScheme->setCurrentText(QStringLiteral("bounded Gauss upwind"));
            m_laplacianScheme->setCurrentText(QStringLiteral("Gauss linear limited corrected 0.5"));
            m_interpolationScheme->setCurrentText(QStringLiteral("linear"));
            m_surfaceNormalGradientScheme->setCurrentText(QStringLiteral("limited corrected 0.5"));
        } else if (profile == QStringLiteral("balanced")) {
            m_gradientScheme->setCurrentText(QStringLiteral("leastSquares"));
            m_convectionScheme->setCurrentText(QStringLiteral("bounded Gauss linearUpwindV grad(U)"));
            m_turbulenceConvectionScheme->setCurrentText(QStringLiteral("bounded Gauss limitedLinear 1"));
            m_laplacianScheme->setCurrentText(QStringLiteral("Gauss linear limited corrected 0.33"));
            m_interpolationScheme->setCurrentText(QStringLiteral("linear"));
            m_surfaceNormalGradientScheme->setCurrentText(QStringLiteral("limited corrected 0.33"));
        } else if (profile == QStringLiteral("highResolution")) {
            m_gradientScheme->setCurrentText(QStringLiteral("leastSquares"));
            m_convectionScheme->setCurrentText(QStringLiteral("Gauss LUST grad(U)"));
            m_turbulenceConvectionScheme->setCurrentText(QStringLiteral("Gauss vanLeer"));
            m_laplacianScheme->setCurrentText(QStringLiteral("Gauss linear corrected"));
            m_interpolationScheme->setCurrentText(QStringLiteral("linear"));
            m_surfaceNormalGradientScheme->setCurrentText(QStringLiteral("corrected"));
        } else if (profile == QStringLiteral("shipSst") || profile == QStringLiteral("shipKEpsilon")) {
            m_turbulenceModel->setCurrentIndex(m_turbulenceModel->findData(static_cast<int>(
                profile == QStringLiteral("shipSst") ? TurbulenceModel::KOmegaSST : TurbulenceModel::KEpsilon)));
            m_gradientScheme->setCurrentText(QStringLiteral("leastSquares"));
            m_convectionScheme->setCurrentText(QStringLiteral("bounded Gauss linearUpwindV grad(U)"));
            m_turbulenceConvectionScheme->setCurrentText(QStringLiteral("bounded Gauss limitedLinear 1"));
            m_laplacianScheme->setCurrentText(QStringLiteral("Gauss linear limited corrected 0.33"));
            m_interpolationScheme->setCurrentText(QStringLiteral("linear"));
            m_surfaceNormalGradientScheme->setCurrentText(QStringLiteral("limited corrected 0.33"));
        }
    });
    connect(m_shipCfdProfile, qOverload<int>(&QComboBox::currentIndexChanged), this, [this](int index) {
        const QString profile = m_shipCfdProfile->itemData(index).toString();
        if (profile == QStringLiteral("custom")) return;

        const bool sst = profile.startsWith(QStringLiteral("shipSst"));
        const bool spalding = profile.endsWith(QStringLiteral("Spalding"));
        const auto model = sst ? TurbulenceModel::KOmegaSST : TurbulenceModel::KEpsilon;
        const int modelIndex = m_turbulenceModel->findData(static_cast<int>(model));
        if (modelIndex >= 0) m_turbulenceModel->setCurrentIndex(modelIndex);
        m_turbulenceWallTreatment->setCurrentIndex(spalding ? 1 : 0);

        // The scheme editor is a separate task page and is intentionally hidden
        // while the Models task is open. Updating its selected ship profile here
        // keeps the one-click Models workflow and the numerical task synchronized.
        const int schemeIndex = m_schemeProfile->findData(sst ? QStringLiteral("shipSst")
                                                               : QStringLiteral("shipKEpsilon"));
        if (schemeIndex >= 0) m_schemeProfile->setCurrentIndex(schemeIndex);
        updateTurbulenceControls();
    });
    connect(m_turbulenceModel, qOverload<int>(&QComboBox::currentIndexChanged),
            this, [this](int) { updateTurbulenceControls(); });
    updateTurbulenceControls();

    auto* buttons = new QDialogButtonBox(QDialogButtonBox::Cancel, this);
    buttons->setObjectName(QStringLiteral("physicsSetupButtons"));
    auto* saveButton = buttons->addButton(QStringLiteral("Save & Close"), QDialogButtonBox::AcceptRole);
    saveButton->setObjectName(QStringLiteral("savePhysicsButton"));
    auto* applyButton = buttons->addButton(QStringLiteral("Apply"), QDialogButtonBox::ApplyRole);
    applyButton->setObjectName(QStringLiteral("applyPhysicsButton"));
    connect(applyButton, &QPushButton::clicked, this, [this]() {
        if (!m_applyHandler) {
            QMessageBox::information(this, QStringLiteral("Apply Physics Settings"),
                QStringLiteral("Apply is unavailable until the Workbench has connected the active case writer."));
            return;
        }
        (void)m_applyHandler(configuration());
    });
    connect(saveButton, &QPushButton::clicked, this, &QDialog::accept);
    connect(buttons, &QDialogButtonBox::rejected, this, &QDialog::reject);
    root->addWidget(buttons);
}

cfdworkbench::openfoam::PhysicsConfiguration PhysicsSetupDialog::configuration() const
{
    using namespace cfdworkbench::openfoam;
    PhysicsConfiguration result;
    result.caseDirectory = m_caseDirectory;
    result.density = m_density->value();
    result.dynamicViscosity = result.density * m_dynamicViscosity->value();
    result.turbulenceModel = static_cast<TurbulenceModel>(m_turbulenceModel->currentData().toInt());
    result.turbulenceWallTreatment = isTwoEquationRasModel(result.turbulenceModel)
        ? static_cast<TurbulenceWallTreatment>(m_turbulenceWallTreatment->currentData().toInt())
        : TurbulenceWallTreatment::StandardWallFunctions;
    const auto schemeText = [](const QComboBox* combo) {
        return combo->currentIndex() == 0 && combo->currentData().toString().isEmpty()
            ? std::string{} : combo->currentText().trimmed().toStdString();
    };
    result.ddtScheme = schemeText(m_ddtScheme);
    result.d2dt2Scheme = m_d2dt2Scheme->currentData().toString().toStdString();
    result.gradientScheme = schemeText(m_gradientScheme);
    result.convectionScheme = schemeText(m_convectionScheme);
    result.turbulenceConvectionScheme = schemeText(m_turbulenceConvectionScheme);
    result.laplacianScheme = schemeText(m_laplacianScheme);
    result.interpolationScheme = schemeText(m_interpolationScheme);
    result.surfaceNormalGradientScheme = schemeText(m_surfaceNormalGradientScheme);
    result.wallDistanceMethod = schemeText(m_wallDistanceMethod);
    for (int axis = 0; axis < 3; ++axis) {
        result.inletVelocity[static_cast<std::size_t>(axis)] = m_inletVelocity[axis]->value();
        result.movingWallVelocity[static_cast<std::size_t>(axis)] = m_movingWallVelocity[axis]->value();
        result.initialVelocity[static_cast<std::size_t>(axis)] = m_initialVelocity[axis]->value();
    }
    result.outletKinematicPressure = m_outletPressure->value();
    result.initialKinematicPressure = m_initialPressure->value();
    result.pressureReferenceCell = m_referenceCell->value();
    result.pressureReferenceValue = m_referencePressure->value();
    result.turbulenceIntensity = m_turbulenceIntensity->value();
    result.turbulenceLengthScale = m_turbulenceLengthScale->value();

    for (int row = 0; row < m_patchTable->rowCount(); ++row) {
        const auto* nameItem = m_patchTable->item(row, 0);
        const auto* typeItem = m_patchTable->item(row, 1);
        const auto* uCombo = qobject_cast<QComboBox*>(m_patchTable->cellWidget(row, 2));
        const auto* pCombo = qobject_cast<QComboBox*>(m_patchTable->cellWidget(row, 3));
        if (nameItem == nullptr || typeItem == nullptr || uCombo == nullptr || pCombo == nullptr) continue;
        PatchBoundaryConfiguration patch;
        patch.name = nameItem->text().toStdString();
        patch.meshType = typeItem->text().toStdString();
        patch.velocityCondition = uCombo->currentText().trimmed().toStdString();
        patch.pressureCondition = pCombo->currentText().trimmed().toStdString();
        for (int axis = 0; axis < 3; ++axis) {
            const auto* spin = qobject_cast<QDoubleSpinBox*>(m_patchTable->cellWidget(row, 4 + axis));
            if (spin != nullptr) patch.velocityValue[static_cast<std::size_t>(axis)] = spin->value();
        }
        const auto* pSpin = qobject_cast<QDoubleSpinBox*>(m_patchTable->cellWidget(row, 7));
        if (pSpin != nullptr) patch.pressureValue = pSpin->value();
        const auto* uExtra = qobject_cast<QPlainTextEdit*>(m_patchTable->cellWidget(row, 8));
        const auto* pExtra = qobject_cast<QPlainTextEdit*>(m_patchTable->cellWidget(row, 9));
        if (uExtra != nullptr) patch.velocityAdditionalEntries = uExtra->toPlainText().toStdString();
        if (pExtra != nullptr) patch.pressureAdditionalEntries = pExtra->toPlainText().toStdString();
        const auto meshType = QString::fromStdString(patch.meshType).toLower();
        if (meshType == QStringLiteral("empty")) patch.role = BoundaryRole::Empty;
        else if (meshType == QStringLiteral("symmetry") || meshType == QStringLiteral("symmetryplane")) patch.role = BoundaryRole::Symmetry;
        else if (meshType == QStringLiteral("wall")) {
            patch.role = patch.velocityCondition == "noSlip" || patch.velocityCondition == "slip"
                ? BoundaryRole::Wall : BoundaryRole::MovingWall;
        } else if (patch.name.find("inlet") != std::string::npos) patch.role = BoundaryRole::Inlet;
        else if (patch.name.find("outlet") != std::string::npos || patch.pressureCondition == "fixedValue") patch.role = BoundaryRole::Outlet;
        else patch.role = BoundaryRole::Open;
        result.patches.push_back(std::move(patch));
    }
    return result;
}

void PhysicsSetupDialog::updateTurbulenceControls()
{
    const auto model = static_cast<cfdworkbench::openfoam::TurbulenceModel>(m_turbulenceModel->currentData().toInt());
    const bool enabled = cfdworkbench::openfoam::requiresTurbulenceIntensityInitialization(model);
    m_turbulenceIntensity->setEnabled(enabled);
    m_turbulenceLengthScale->setEnabled(enabled);
    m_turbulenceWallTreatment->setEnabled(cfdworkbench::openfoam::isTwoEquationRasModel(model));
}
