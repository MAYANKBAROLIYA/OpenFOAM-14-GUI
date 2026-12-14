#include "ui/control_dict_dialog.h"

#include <QCheckBox>
#include <QComboBox>
#include <QDateTime>
#include <QDir>
#include <QDialogButtonBox>
#include <QFile>
#include <QFormLayout>
#include <QLabel>
#include <QLineEdit>
#include <QMessageBox>
#include <QPlainTextEdit>
#include <QPushButton>
#include <QRegularExpression>
#include <QDoubleValidator>
#include <QIntValidator>
#include <QSaveFile>
#include <QSignalBlocker>
#include <QStringList>
#include <QTabWidget>
#include <QVBoxLayout>

#include <cmath>

namespace {

QString pathToQString(const std::filesystem::path& path)
{
    const auto utf8 = path.u8string();
    return QString::fromUtf8(reinterpret_cast<const char*>(utf8.data()), static_cast<qsizetype>(utf8.size()));
}

QString topLevelScalar(const QString& source, const QString& key, const QString& fallback = QString())
{
    int depth = 0;
    bool lineComment = false;
    bool blockComment = false;
    bool quoted = false;
    qsizetype lineStart = 0;
    for (qsizetype i = 0; i <= source.size(); ++i) {
        const QChar c = i < source.size() ? source.at(i) : QLatin1Char('\n');
        const QChar next = i + 1 < source.size() ? source.at(i + 1) : QChar();
        if (lineComment) {
            if (c == QLatin1Char('\n')) lineComment = false;
        } else if (blockComment) {
            if (c == QLatin1Char('*') && next == QLatin1Char('/')) { blockComment = false; ++i; }
        } else if (quoted) {
            if (c == QLatin1Char('"') && (i == 0 || source.at(i - 1) != QLatin1Char('\\'))) quoted = false;
        } else if (c == QLatin1Char('/') && next == QLatin1Char('/')) { lineComment = true; ++i; }
        else if (c == QLatin1Char('/') && next == QLatin1Char('*')) { blockComment = true; ++i; }
        else if (c == QLatin1Char('"')) quoted = true;
        else if (c == QLatin1Char('{')) ++depth;
        else if (c == QLatin1Char('}')) --depth;

        if (c == QLatin1Char('\n')) {
            if (depth == 0) {
                const QString line = source.mid(lineStart, i - lineStart);
                const QRegularExpression entry(QStringLiteral("^\\s*%1\\s+([^;]+);").arg(QRegularExpression::escape(key)));
                const auto match = entry.match(line);
                if (match.hasMatch()) return match.captured(1).trimmed();
            }
            lineStart = i + 1;
        }
    }
    return fallback;
}

bool switchEnabled(const QString& value, bool fallback = false)
{
    const QString normalized = value.trimmed().toLower();
    if (normalized == QStringLiteral("yes") || normalized == QStringLiteral("on")
        || normalized == QStringLiteral("true") || normalized == QStringLiteral("1")) return true;
    if (normalized == QStringLiteral("no") || normalized == QStringLiteral("off")
        || normalized == QStringLiteral("false") || normalized == QStringLiteral("0")) return false;
    return fallback;
}

bool validSwitchToken(const QString& value)
{
    const QString normalized = value.trimmed().toLower();
    return normalized == QStringLiteral("yes") || normalized == QStringLiteral("on")
        || normalized == QStringLiteral("true") || normalized == QStringLiteral("1")
        || normalized == QStringLiteral("no") || normalized == QStringLiteral("off")
        || normalized == QStringLiteral("false") || normalized == QStringLiteral("0");
}

bool balancedDictionary(const QString& source, QString* reason)
{
    int braces = 0;
    int parentheses = 0;
    bool lineComment = false;
    bool blockComment = false;
    bool quoted = false;
    for (qsizetype i = 0; i < source.size(); ++i) {
        const QChar c = source.at(i);
        const QChar next = i + 1 < source.size() ? source.at(i + 1) : QChar();
        if (lineComment) { if (c == QLatin1Char('\n')) lineComment = false; continue; }
        if (blockComment) {
            if (c == QLatin1Char('*') && next == QLatin1Char('/')) { blockComment = false; ++i; }
            continue;
        }
        if (quoted) {
            if (c == QLatin1Char('"') && (i == 0 || source.at(i - 1) != QLatin1Char('\\'))) quoted = false;
            continue;
        }
        if (c == QLatin1Char('/') && next == QLatin1Char('/')) { lineComment = true; ++i; continue; }
        if (c == QLatin1Char('/') && next == QLatin1Char('*')) { blockComment = true; ++i; continue; }
        if (c == QLatin1Char('"')) { quoted = true; continue; }
        if (c == QLatin1Char('{')) ++braces;
        else if (c == QLatin1Char('}')) --braces;
        else if (c == QLatin1Char('(')) ++parentheses;
        else if (c == QLatin1Char(')')) --parentheses;
        if (braces < 0 || parentheses < 0) {
            if (reason) *reason = QStringLiteral("A closing brace or parenthesis has no matching opening delimiter.");
            return false;
        }
    }
    if (quoted || blockComment || braces != 0 || parentheses != 0) {
        if (reason) *reason = QStringLiteral("The dictionary has an unterminated quote/comment or unbalanced braces/parentheses.");
        return false;
    }
    return true;
}

bool removeTopLevelScalar(QString& source, const QString& key)
{
    int depth = 0;
    bool lineComment = false;
    bool blockComment = false;
    bool quoted = false;
    qsizetype lineStart = 0;
    for (qsizetype i = 0; i <= source.size(); ++i) {
        const QChar c = i < source.size() ? source.at(i) : QLatin1Char('\n');
        const QChar next = i + 1 < source.size() ? source.at(i + 1) : QChar();
        if (lineComment) {
            if (c == QLatin1Char('\n')) lineComment = false;
        } else if (blockComment) {
            if (c == QLatin1Char('*') && next == QLatin1Char('/')) { blockComment = false; ++i; }
        } else if (quoted) {
            if (c == QLatin1Char('"') && (i == 0 || source.at(i - 1) != QLatin1Char('\\'))) quoted = false;
        } else if (c == QLatin1Char('/') && next == QLatin1Char('/')) { lineComment = true; ++i; }
        else if (c == QLatin1Char('/') && next == QLatin1Char('*')) { blockComment = true; ++i; }
        else if (c == QLatin1Char('"')) quoted = true;
        else if (c == QLatin1Char('{')) ++depth;
        else if (c == QLatin1Char('}')) --depth;

        if (c == QLatin1Char('\n')) {
            if (depth == 0) {
                const QString line = source.mid(lineStart, i - lineStart);
                const QRegularExpression entry(QStringLiteral("^\\s*%1\\s+[^;]*;").arg(QRegularExpression::escape(key)));
                if (entry.match(line).hasMatch()) {
                    source.remove(lineStart, i - lineStart + 1);
                    return true;
                }
            }
            lineStart = i + 1;
        }
    }
    return true;
}

bool setTopLevelScalar(QString& source, const QString& key, const QString& value)
{
    int depth = 0;
    bool lineComment = false;
    bool blockComment = false;
    bool quoted = false;
    qsizetype lineStart = 0;
    for (qsizetype i = 0; i <= source.size(); ++i) {
        const QChar c = i < source.size() ? source.at(i) : QLatin1Char('\n');
        const QChar next = i + 1 < source.size() ? source.at(i + 1) : QChar();
        if (lineComment) {
            if (c == QLatin1Char('\n')) lineComment = false;
        } else if (blockComment) {
            if (c == QLatin1Char('*') && next == QLatin1Char('/')) { blockComment = false; ++i; }
        } else if (quoted) {
            if (c == QLatin1Char('"') && (i == 0 || source.at(i - 1) != QLatin1Char('\\'))) quoted = false;
        } else if (c == QLatin1Char('/') && next == QLatin1Char('/')) { lineComment = true; ++i; }
        else if (c == QLatin1Char('/') && next == QLatin1Char('*')) { blockComment = true; ++i; }
        else if (c == QLatin1Char('"')) quoted = true;
        else if (c == QLatin1Char('{')) ++depth;
        else if (c == QLatin1Char('}')) --depth;

        if (c == QLatin1Char('\n')) {
            if (depth == 0) {
                const qsizetype length = i - lineStart;
                const QString line = source.mid(lineStart, length);
                const QRegularExpression entry(QStringLiteral("^(\\s*)%1\\s+[^;]*;")
                    .arg(QRegularExpression::escape(key)));
                const auto match = entry.match(line);
                if (match.hasMatch()) {
                    source.replace(lineStart, length, match.captured(1) + key + QLatin1Char(' ') + value + QLatin1Char(';'));
                    return true;
                }
            }
            lineStart = i + 1;
        }
    }
    source += (source.endsWith(QLatin1Char('\n')) ? QString() : QStringLiteral("\n"))
        + key + QLatin1Char(' ') + value + QStringLiteral(";\n");
    return true;
}

QComboBox* combo(QWidget* parent, const QStringList& values, const QString& current)
{
    auto* result = new QComboBox(parent);
    for (const QString& value : values) result->addItem(value, value);
    const int index = result->findData(current);
    if (index >= 0) result->setCurrentIndex(index);
    else if (!current.isEmpty()) result->addItem(current, current), result->setCurrentIndex(result->count() - 1);
    return result;
}

QLineEdit* line(QWidget* parent, const QString& value)
{
    auto* result = new QLineEdit(value, parent);
    result->setClearButtonEnabled(true);
    return result;
}

} // namespace

ControlDictDialog::ControlDictDialog(const std::filesystem::path& caseDirectory, QWidget* parent)
    : QDialog(parent), m_caseDirectory(caseDirectory), m_controlDictPath(caseDirectory / "system" / "controlDict")
{
    setObjectName(QStringLiteral("controlDictDialog"));
    setWindowTitle(QStringLiteral("controlDict — OpenFOAM Foundation 14"));
    setWindowFlag(Qt::WindowMaximizeButtonHint, true);
    setSizeGripEnabled(true);
    setMinimumSize(620, 420);
    resize(980, 760);

    QFile file(pathToQString(m_controlDictPath));
    if (!file.open(QIODevice::ReadOnly | QIODevice::Text)) {
        auto* layout = new QVBoxLayout(this);
        auto* message = new QLabel(QStringLiteral("Cannot open system/controlDict: %1").arg(file.errorString()), this);
        message->setWordWrap(true);
        layout->addWidget(message);
        auto* close = new QDialogButtonBox(QDialogButtonBox::Close, this);
        connect(close, &QDialogButtonBox::rejected, this, &QDialog::reject);
        layout->addWidget(close);
        return;
    }
    m_originalContents = QString::fromUtf8(file.readAll());

    const QString solver = topLevelScalar(m_originalContents, QStringLiteral("solver"), QStringLiteral("incompressibleFluid"));
    const QString startFrom = topLevelScalar(m_originalContents, QStringLiteral("startFrom"), QStringLiteral("startTime"));
    const QString stopAt = topLevelScalar(m_originalContents, QStringLiteral("stopAt"), QStringLiteral("endTime"));
    const QString writeControl = topLevelScalar(m_originalContents, QStringLiteral("writeControl"), QStringLiteral("runTime"));

    auto* root = new QVBoxLayout(this);
    auto* intro = new QLabel(QStringLiteral("Configure the Foundation 14 run-time controls for this case. The native dictionary tab retains advanced entries such as functions, libraries and additional solver-specific controls."), this);
    intro->setWordWrap(true);
    root->addWidget(intro);

    auto* tabs = new QTabWidget(this);
    m_tabs = tabs;
    auto* formPage = new QWidget(tabs);
    auto* form = new QFormLayout(formPage);
    form->setFieldGrowthPolicy(QFormLayout::AllNonFixedFieldsGrow);

    m_solver = combo(formPage, {QStringLiteral("incompressibleFluid")}, solver);
    m_solver->setEditable(true);
    m_solver->setObjectName(QStringLiteral("controlDict_solver"));
    form->addRow(QStringLiteral("solver"), m_solver);
    m_startFrom = combo(formPage, {QStringLiteral("startTime"), QStringLiteral("firstTime"), QStringLiteral("latestTime")}, startFrom);
    form->addRow(QStringLiteral("startFrom"), m_startFrom);
    m_startTime = line(formPage, topLevelScalar(m_originalContents, QStringLiteral("startTime"), QStringLiteral("0")));
    m_startTime->setValidator(new QDoubleValidator(m_startTime));
    form->addRow(QStringLiteral("startTime"), m_startTime);
    m_beginTime = line(formPage, topLevelScalar(m_originalContents, QStringLiteral("beginTime")));
    m_beginTime->setValidator(new QDoubleValidator(m_beginTime));
    m_beginTime->setPlaceholderText(QStringLiteral("optional — align scheduled write times"));
    form->addRow(QStringLiteral("beginTime (optional)"), m_beginTime);
    m_stopAt = combo(formPage, {QStringLiteral("endTime"), QStringLiteral("writeNow"), QStringLiteral("noWriteNow"), QStringLiteral("nextWrite")}, stopAt);
    form->addRow(QStringLiteral("stopAt"), m_stopAt);
    m_endTime = line(formPage, topLevelScalar(m_originalContents, QStringLiteral("endTime"), QStringLiteral("1")));
    m_endTime->setValidator(new QDoubleValidator(m_endTime));
    form->addRow(QStringLiteral("endTime"), m_endTime);
    m_deltaT = line(formPage, topLevelScalar(m_originalContents, QStringLiteral("deltaT"), QStringLiteral("0.001")));
    m_deltaT->setValidator(new QDoubleValidator(m_deltaT));
    form->addRow(QStringLiteral("deltaT"), m_deltaT);

    m_adjustTimeStep = new QCheckBox(QStringLiteral("adjustTimeStep"), formPage);
    m_adjustTimeStep->setChecked(switchEnabled(topLevelScalar(m_originalContents, QStringLiteral("adjustTimeStep"), QStringLiteral("no"))));
    form->addRow(m_adjustTimeStep);
    m_maxCo = line(formPage, topLevelScalar(m_originalContents, QStringLiteral("maxCo"), QStringLiteral("0.8")));
    m_maxCo->setValidator(new QDoubleValidator(m_maxCo));
    form->addRow(QStringLiteral("maxCo"), m_maxCo);
    m_maxDeltaT = line(formPage, topLevelScalar(m_originalContents, QStringLiteral("maxDeltaT")));
    m_maxDeltaT->setValidator(new QDoubleValidator(m_maxDeltaT));
    form->addRow(QStringLiteral("maxDeltaT"), m_maxDeltaT);
    connect(m_adjustTimeStep, &QCheckBox::toggled, this, [this]() { updateAdaptiveControls(); });

    m_writeControl = combo(formPage, {QStringLiteral("timeStep"), QStringLiteral("runTime"), QStringLiteral("adjustableRunTime"), QStringLiteral("cpuTime"), QStringLiteral("clockTime")}, writeControl);
    form->addRow(QStringLiteral("writeControl"), m_writeControl);
    m_writeInterval = line(formPage, topLevelScalar(m_originalContents, QStringLiteral("writeInterval"), QStringLiteral("0.01")));
    m_writeInterval->setValidator(new QDoubleValidator(m_writeInterval));
    form->addRow(QStringLiteral("writeInterval"), m_writeInterval);
    m_purgeWrite = line(formPage, topLevelScalar(m_originalContents, QStringLiteral("purgeWrite"), QStringLiteral("0")));
    m_purgeWrite->setValidator(new QIntValidator(0, 1000000, m_purgeWrite));
    form->addRow(QStringLiteral("purgeWrite"), m_purgeWrite);
    m_writeFormat = combo(formPage, {QStringLiteral("ascii"), QStringLiteral("binary"), QStringLiteral("vtk"), QStringLiteral("ensight")}, topLevelScalar(m_originalContents, QStringLiteral("writeFormat"), QStringLiteral("ascii")));
    form->addRow(QStringLiteral("writeFormat"), m_writeFormat);
    m_writePrecision = line(formPage, topLevelScalar(m_originalContents, QStringLiteral("writePrecision"), QStringLiteral("6")));
    m_writePrecision->setValidator(new QIntValidator(1, 17, m_writePrecision));
    form->addRow(QStringLiteral("writePrecision"), m_writePrecision);
    m_writeCompression = new QCheckBox(QStringLiteral("writeCompression"), formPage);
    m_writeCompression->setChecked(switchEnabled(topLevelScalar(m_originalContents, QStringLiteral("writeCompression"), QStringLiteral("off"))));
    form->addRow(m_writeCompression);
    m_timeFormat = combo(formPage, {QStringLiteral("general"), QStringLiteral("fixed"), QStringLiteral("scientific")}, topLevelScalar(m_originalContents, QStringLiteral("timeFormat"), QStringLiteral("general")));
    form->addRow(QStringLiteral("timeFormat"), m_timeFormat);
    m_timePrecision = line(formPage, topLevelScalar(m_originalContents, QStringLiteral("timePrecision"), QStringLiteral("6")));
    m_timePrecision->setValidator(new QIntValidator(1, 17, m_timePrecision));
    form->addRow(QStringLiteral("timePrecision"), m_timePrecision);
    m_runTimeModifiable = new QCheckBox(QStringLiteral("runTimeModifiable"), formPage);
    m_runTimeModifiable->setChecked(switchEnabled(topLevelScalar(m_originalContents, QStringLiteral("runTimeModifiable"), QStringLiteral("no"))));
    form->addRow(m_runTimeModifiable);
    form->addRow(new QLabel(QStringLiteral("Other valid Foundation 14 keys, including libs and functions, remain available in Native Dictionary."), formPage));
    tabs->addTab(formPage, QStringLiteral("Graphical controls"));

    auto* nativePage = new QWidget(tabs);
    auto* nativeLayout = new QVBoxLayout(nativePage);
    auto* nativeWarning = new QLabel(QStringLiteral("Advanced mode edits the complete system/controlDict. If this text is changed, it becomes authoritative when saved; all existing comments and unsupported entries can be retained."), nativePage);
    nativeWarning->setWordWrap(true);
    nativeLayout->addWidget(nativeWarning);
    m_nativeEditor = new QPlainTextEdit(m_originalContents, nativePage);
    m_nativeEditor->setObjectName(QStringLiteral("controlDictNativeEditor"));
    m_nativeEditor->setLineWrapMode(QPlainTextEdit::NoWrap);
    nativeLayout->addWidget(m_nativeEditor, 1);
    tabs->addTab(nativePage, QStringLiteral("Native Dictionary"));
    connect(m_nativeEditor, &QPlainTextEdit::textChanged, this, [this]() {
        if (!m_syncingDictionary) m_nativeEditPending = true;
    });
    connect(tabs, &QTabWidget::currentChanged, this, [this](int index) {
        if (index == 1) {
            syncGraphicalToDictionary();
        } else if (m_nativeEditPending) {
            syncDictionaryToGraphical();
        }
    });
    const auto sync = [this]() {
        if (!m_syncingDictionary && !m_nativeEditPending && m_tabs != nullptr && m_tabs->currentIndex() == 0)
            syncGraphicalToDictionary();
    };
    connect(m_solver, &QComboBox::currentTextChanged, this, [sync](const QString&) { sync(); });
    connect(m_startFrom, &QComboBox::currentIndexChanged, this, [sync](int) { sync(); });
    connect(m_startTime, &QLineEdit::textChanged, this, [sync](const QString&) { sync(); });
    connect(m_beginTime, &QLineEdit::textChanged, this, [sync](const QString&) { sync(); });
    connect(m_stopAt, &QComboBox::currentIndexChanged, this, [sync](int) { sync(); });
    connect(m_endTime, &QLineEdit::textChanged, this, [sync](const QString&) { sync(); });
    connect(m_deltaT, &QLineEdit::textChanged, this, [sync](const QString&) { sync(); });
    connect(m_adjustTimeStep, &QCheckBox::toggled, this, [sync](bool) { sync(); });
    connect(m_maxCo, &QLineEdit::textChanged, this, [sync](const QString&) { sync(); });
    connect(m_maxDeltaT, &QLineEdit::textChanged, this, [sync](const QString&) { sync(); });
    connect(m_writeControl, &QComboBox::currentIndexChanged, this, [sync](int) { sync(); });
    connect(m_writeInterval, &QLineEdit::textChanged, this, [sync](const QString&) { sync(); });
    connect(m_purgeWrite, &QLineEdit::textChanged, this, [sync](const QString&) { sync(); });
    connect(m_writeFormat, &QComboBox::currentIndexChanged, this, [sync](int) { sync(); });
    connect(m_writePrecision, &QLineEdit::textChanged, this, [sync](const QString&) { sync(); });
    connect(m_writeCompression, &QCheckBox::toggled, this, [sync](bool) { sync(); });
    connect(m_timeFormat, &QComboBox::currentIndexChanged, this, [sync](int) { sync(); });
    connect(m_timePrecision, &QLineEdit::textChanged, this, [sync](const QString&) { sync(); });
    connect(m_runTimeModifiable, &QCheckBox::toggled, this, [sync](bool) { sync(); });
    root->addWidget(tabs, 1);

    auto* note = new QLabel(QStringLiteral("A timestamped backup is created before writing. Solver/module compatibility is validated by the selected Foundation 14 installation; do not use controls unsupported by the active solver."), this);
    note->setWordWrap(true);
    root->addWidget(note);
    auto* buttons = new QDialogButtonBox(QDialogButtonBox::Save | QDialogButtonBox::Cancel, this);
    auto* applyButton = buttons->addButton(QStringLiteral("Apply"), QDialogButtonBox::ApplyRole);
    connect(buttons->button(QDialogButtonBox::Save), &QPushButton::clicked, this,
            [this]() { if (saveChanges()) accept(); });
    connect(applyButton, &QPushButton::clicked, this, [this]() { (void)saveChanges(); });
    connect(buttons, &QDialogButtonBox::rejected, this, &QDialog::reject);
    root->addWidget(buttons);
    updateAdaptiveControls();
}

void ControlDictDialog::updateAdaptiveControls()
{
    const bool enabled = m_adjustTimeStep != nullptr && m_adjustTimeStep->isChecked();
    if (m_maxCo) m_maxCo->setEnabled(enabled);
    if (m_maxDeltaT) m_maxDeltaT->setEnabled(enabled);
}

void ControlDictDialog::syncGraphicalToDictionary()
{
    if (m_nativeEditor == nullptr || m_syncingDictionary) return;
    QString contents = m_nativeEditor->toPlainText();
    const auto set = [&contents](const QString& key, const QString& value) {
        return setTopLevelScalar(contents, key, value);
    };
    if (!set(QStringLiteral("solver"), m_solver->currentText().trimmed())
        || !set(QStringLiteral("startFrom"), m_startFrom->currentData().toString())
        || !set(QStringLiteral("startTime"), m_startTime->text().trimmed())
        || !set(QStringLiteral("stopAt"), m_stopAt->currentData().toString())
        || !set(QStringLiteral("endTime"), m_endTime->text().trimmed())
        || !set(QStringLiteral("deltaT"), m_deltaT->text().trimmed())
        || !set(QStringLiteral("adjustTimeStep"), m_adjustTimeStep->isChecked() ? QStringLiteral("yes") : QStringLiteral("no"))
        || !set(QStringLiteral("writeControl"), m_writeControl->currentData().toString())
        || !set(QStringLiteral("writeInterval"), m_writeInterval->text().trimmed())
        || !set(QStringLiteral("purgeWrite"), m_purgeWrite->text().trimmed())
        || !set(QStringLiteral("writeFormat"), m_writeFormat->currentData().toString())
        || !set(QStringLiteral("writePrecision"), m_writePrecision->text().trimmed())
        || !set(QStringLiteral("writeCompression"), m_writeCompression->isChecked() ? QStringLiteral("on") : QStringLiteral("off"))
        || !set(QStringLiteral("timeFormat"), m_timeFormat->currentData().toString())
        || !set(QStringLiteral("timePrecision"), m_timePrecision->text().trimmed())
        || !set(QStringLiteral("runTimeModifiable"), m_runTimeModifiable->isChecked() ? QStringLiteral("yes") : QStringLiteral("no"))) return;
    if (m_beginTime->text().trimmed().isEmpty()) removeTopLevelScalar(contents, QStringLiteral("beginTime"));
    else if (!set(QStringLiteral("beginTime"), m_beginTime->text().trimmed())) return;
    if (m_adjustTimeStep->isChecked()) {
        if (!set(QStringLiteral("maxCo"), m_maxCo->text().trimmed())) return;
        if (m_maxDeltaT->text().trimmed().isEmpty()) removeTopLevelScalar(contents, QStringLiteral("maxDeltaT"));
        else if (!set(QStringLiteral("maxDeltaT"), m_maxDeltaT->text().trimmed())) return;
    }
    m_syncingDictionary = true;
    const QSignalBlocker blocker(m_nativeEditor);
    m_nativeEditor->setPlainText(contents);
    m_nativeEditPending = false;
    m_syncingDictionary = false;
}

void ControlDictDialog::syncDictionaryToGraphical()
{
    if (m_nativeEditor == nullptr) return;
    const QString contents = m_nativeEditor->toPlainText();
    m_syncingDictionary = true;
    const auto setCombo = [&contents](QComboBox* control, const QString& key) {
        const QString value = topLevelScalar(contents, key, control->currentData().toString());
        int index = control->findData(value);
        if (index < 0 && control->isEditable()) {
            control->setEditText(value);
        } else if (index < 0) {
            control->addItem(value, value);
            control->setCurrentIndex(control->count() - 1);
        } else {
            control->setCurrentIndex(index);
        }
    };
    const auto setText = [&contents](QLineEdit* control, const QString& key) {
        control->setText(topLevelScalar(contents, key, control->text()));
    };
    setCombo(m_solver, QStringLiteral("solver"));
    setCombo(m_startFrom, QStringLiteral("startFrom"));
    setText(m_startTime, QStringLiteral("startTime"));
    setText(m_beginTime, QStringLiteral("beginTime"));
    setCombo(m_stopAt, QStringLiteral("stopAt"));
    setText(m_endTime, QStringLiteral("endTime"));
    setText(m_deltaT, QStringLiteral("deltaT"));
    m_adjustTimeStep->setChecked(switchEnabled(topLevelScalar(contents, QStringLiteral("adjustTimeStep"), QStringLiteral("no"))));
    setText(m_maxCo, QStringLiteral("maxCo"));
    setText(m_maxDeltaT, QStringLiteral("maxDeltaT"));
    setCombo(m_writeControl, QStringLiteral("writeControl"));
    setText(m_writeInterval, QStringLiteral("writeInterval"));
    setText(m_purgeWrite, QStringLiteral("purgeWrite"));
    setCombo(m_writeFormat, QStringLiteral("writeFormat"));
    setText(m_writePrecision, QStringLiteral("writePrecision"));
    m_writeCompression->setChecked(switchEnabled(topLevelScalar(contents, QStringLiteral("writeCompression"), QStringLiteral("off"))));
    setCombo(m_timeFormat, QStringLiteral("timeFormat"));
    setText(m_timePrecision, QStringLiteral("timePrecision"));
    m_runTimeModifiable->setChecked(switchEnabled(topLevelScalar(contents, QStringLiteral("runTimeModifiable"), QStringLiteral("no"))));
    updateAdaptiveControls();
    m_nativeEditPending = false;
    m_syncingDictionary = false;
}

bool ControlDictDialog::saveChanges()
{
    QString contents;
    if (m_nativeEditPending) {
        contents = m_nativeEditor->toPlainText();
    } else {
        syncGraphicalToDictionary();
        contents = m_nativeEditor->toPlainText();
    }
    const auto requireFinite = [](const QString& text, double* value) {
        bool ok = false;
        const double parsed = text.trimmed().toDouble(&ok);
        if (!ok || !std::isfinite(parsed)) return false;
        if (value) *value = parsed;
        return true;
    };
    const QString solver = topLevelScalar(contents, QStringLiteral("solver"));
    const QString startFrom = topLevelScalar(contents, QStringLiteral("startFrom"));
    const QString stopAt = topLevelScalar(contents, QStringLiteral("stopAt"));
    const QString startText = topLevelScalar(contents, QStringLiteral("startTime"));
    const QString endText = topLevelScalar(contents, QStringLiteral("endTime"));
    const QString deltaText = topLevelScalar(contents, QStringLiteral("deltaT"));
    const QString writeControl = topLevelScalar(contents, QStringLiteral("writeControl"));
    const QString writeIntervalText = topLevelScalar(contents, QStringLiteral("writeInterval"));
    if (solver.isEmpty() || startFrom.isEmpty() || stopAt.isEmpty() || startText.isEmpty()
        || endText.isEmpty() || deltaText.isEmpty() || writeControl.isEmpty() || writeIntervalText.isEmpty()) {
        QMessageBox::critical(this, QStringLiteral("Missing required controlDict entries"),
            QStringLiteral("Foundation 14 controlDict must define solver, startFrom, startTime, stopAt, endTime, deltaT, writeControl and writeInterval at the top level."));
        return false;
    }
    if (!QStringList{QStringLiteral("startTime"), QStringLiteral("firstTime"), QStringLiteral("latestTime")}.contains(startFrom)
        || !QStringList{QStringLiteral("endTime"), QStringLiteral("writeNow"), QStringLiteral("noWriteNow"), QStringLiteral("nextWrite")}.contains(stopAt)
        || !QStringList{QStringLiteral("timeStep"), QStringLiteral("runTime"), QStringLiteral("adjustableRunTime"), QStringLiteral("cpuTime"), QStringLiteral("clockTime")}.contains(writeControl)) {
        QMessageBox::critical(this, QStringLiteral("Invalid controlDict selection"),
            QStringLiteral("startFrom, stopAt or writeControl contains a value not supported by this Foundation 14 editor. Use Native Dictionary only with a verified Foundation 14 value."));
        return false;
    }
    double startTime = 0.0, endTime = 0.0, deltaT = 0.0, writeInterval = 0.0;
    if (!requireFinite(startText, &startTime) || !requireFinite(endText, &endTime)
        || !requireFinite(deltaText, &deltaT) || deltaT <= 0.0
        || !requireFinite(writeIntervalText, &writeInterval) || writeInterval <= 0.0
        || (stopAt == QStringLiteral("endTime") && endTime <= startTime)) {
        QMessageBox::critical(this, QStringLiteral("Invalid controlDict values"),
            QStringLiteral("Time values must be finite; deltaT and writeInterval must be positive; endTime must exceed startTime when stopAt is endTime."));
        return false;
    }
    const QString beginTimeText = topLevelScalar(contents, QStringLiteral("beginTime"));
    if (!beginTimeText.isEmpty()) {
        double beginTime = 0.0;
        if (!requireFinite(beginTimeText, &beginTime)) {
            QMessageBox::critical(this, QStringLiteral("Invalid beginTime"),
                QStringLiteral("When specified, beginTime must be a finite numeric value."));
            return false;
        }
    }
    if (writeControl == QStringLiteral("timeStep")) {
        bool intervalOk = false;
        const int interval = writeIntervalText.toInt(&intervalOk);
        if (!intervalOk || interval < 1) {
            QMessageBox::critical(this, QStringLiteral("Invalid writeInterval"),
                QStringLiteral("When writeControl is timeStep, writeInterval must be a positive integer."));
            return false;
        }
    }
    for (const QString& switchKey : {QStringLiteral("adjustTimeStep"), QStringLiteral("writeCompression"), QStringLiteral("runTimeModifiable")}) {
        const QString switchValue = topLevelScalar(contents, switchKey);
        if (!switchValue.isEmpty() && !validSwitchToken(switchValue)) {
            QMessageBox::critical(this, QStringLiteral("Invalid OpenFOAM Switch"),
                QStringLiteral("%1 must use yes/no, on/off, true/false or 1/0.").arg(switchKey));
            return false;
        }
    }
    const QString adjust = topLevelScalar(contents, QStringLiteral("adjustTimeStep"), QStringLiteral("no"));
    if (!validSwitchToken(adjust)) {
        QMessageBox::critical(this, QStringLiteral("Invalid adjustTimeStep"), QStringLiteral("adjustTimeStep must be a valid OpenFOAM Switch value: yes/no, on/off, true/false or 1/0."));
        return false;
    }
    if (switchEnabled(adjust)) {
        double maxCo = 0.0;
        if (!requireFinite(topLevelScalar(contents, QStringLiteral("maxCo")), &maxCo) || maxCo <= 0.0) {
            QMessageBox::critical(this, QStringLiteral("Invalid adaptive time controls"),
                QStringLiteral("adjustTimeStep yes requires a positive maxCo for the incompressibleFluid workflow."));
            return false;
        }
        const QString maxDeltaTText = topLevelScalar(contents, QStringLiteral("maxDeltaT"));
        if (!maxDeltaTText.isEmpty()) {
            double maxDeltaT = 0.0;
            if (!requireFinite(maxDeltaTText, &maxDeltaT) || maxDeltaT <= 0.0) {
                QMessageBox::critical(this, QStringLiteral("Invalid maxDeltaT"),
                    QStringLiteral("When specified, maxDeltaT must be a finite positive value."));
                return false;
            }
        }
    }
    const auto validateOptionalInteger = [&contents](const QString& key, int minimum, int maximum) {
        const QString value = topLevelScalar(contents, key);
        if (value.isEmpty()) return true;
        bool ok = false;
        const int parsed = value.toInt(&ok);
        return ok && parsed >= minimum && parsed <= maximum;
    };
    if (!validateOptionalInteger(QStringLiteral("purgeWrite"), 0, 1000000000)
        || !validateOptionalInteger(QStringLiteral("writePrecision"), 1, 17)
        || !validateOptionalInteger(QStringLiteral("timePrecision"), 1, 17)) {
        QMessageBox::critical(this, QStringLiteral("Invalid optional controlDict value"),
            QStringLiteral("purgeWrite must be non-negative; writePrecision and timePrecision must be integers from 1 to 17."));
        return false;
    }

    QString reason;
    if (contents.trimmed().isEmpty() || !balancedDictionary(contents, &reason)) {
        QMessageBox::critical(this, QStringLiteral("Invalid OpenFOAM dictionary"), reason.isEmpty() ? QStringLiteral("The dictionary cannot be empty.") : reason);
        return false;
    }
    const QString backupDirectory = pathToQString(m_caseDirectory / ".cfdworkbench" / "backups");
    if (!QDir().mkpath(backupDirectory)) {
        QMessageBox::critical(this, QStringLiteral("Backup Failed"), QStringLiteral("Could not create the controlDict backup directory."));
        return false;
    }
    const QString stamp = QDateTime::currentDateTimeUtc().toString(QStringLiteral("yyyyMMdd'T'HHmmsszzz'Z'"));
    const QString backupPath = backupDirectory + QStringLiteral("/controlDict-%1.bak").arg(stamp);
    if (!QFile::copy(pathToQString(m_controlDictPath), backupPath)) {
        QMessageBox::critical(this, QStringLiteral("Backup Failed"), QStringLiteral("Could not create a backup of system/controlDict. No changes were written."));
        return false;
    }
    QSaveFile output(pathToQString(m_controlDictPath));
    if (!output.open(QIODevice::WriteOnly | QIODevice::Text)
        || output.write(contents.toUtf8()) < 0 || !output.commit()) {
        QFile::remove(backupPath);
        QMessageBox::critical(this, QStringLiteral("Save Failed"), output.errorString());
        return false;
    }
    m_originalContents = contents;
    if (m_nativeEditor != nullptr) {
        const QSignalBlocker blocker(m_nativeEditor);
        m_nativeEditor->setPlainText(contents);
    }
    m_nativeEditPending = false;
    return true;
}
