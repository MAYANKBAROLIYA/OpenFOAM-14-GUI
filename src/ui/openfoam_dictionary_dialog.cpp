#include "ui/openfoam_dictionary_dialog.h"

#include <QDateTime>
#include <QDialogButtonBox>
#include <QDir>
#include <QFile>
#include <QFileInfo>
#include <QLabel>
#include <QMessageBox>
#include <QPlainTextEdit>
#include <QPushButton>
#include <QSaveFile>
#include <QStringList>
#include <QVBoxLayout>

#include <vector>

namespace {

QString pathToQString(const std::filesystem::path& path)
{
    const auto utf8 = path.u8string();
    return QString::fromUtf8(reinterpret_cast<const char*>(utf8.data()), static_cast<qsizetype>(utf8.size()));
}

QString readTextFile(const QString& path)
{
    QFile file(path);
    if (!file.open(QIODevice::ReadOnly | QIODevice::Text)) return {};
    return QString::fromUtf8(file.readAll());
}

bool isSafeRelativePath(const std::filesystem::path& path)
{
    if (path.empty() || path.is_absolute() || path.has_root_name() || path.has_root_directory()) return false;
    for (const auto& component : path) {
        if (component == "..") return false;
    }
    return true;
}

bool isWorkbenchManagedDictionary(const std::filesystem::path& path)
{
    const QString relative = pathToQString(path).replace(QLatin1Char('\\'), QLatin1Char('/'));
    static const QStringList managed = {
        QStringLiteral("system/fvSchemes"),
        QStringLiteral("system/fvSolution"),
        QStringLiteral("system/controlDict"),
        QStringLiteral("system/decomposeParDict"),
        QStringLiteral("constant/physicalProperties"),
        QStringLiteral("constant/momentumTransport"),
        QStringLiteral("0/U"), QStringLiteral("0/p"), QStringLiteral("0/k"),
        QStringLiteral("0/epsilon"), QStringLiteral("0/omega"), QStringLiteral("0/nut")
    };
    if (managed.contains(relative)) return true;

    // Multiphase generators also own these fields/dictionaries. Warn before a
    // native edit because a later Generate Case action can recreate them from
    // the saved project-level physics/solution configuration. Phase names are
    // arbitrary, so match the generated prefixes rather than water/air only.
    if (relative == QStringLiteral("0/p_rgh")
        || relative == QStringLiteral("constant/g")
        || relative == QStringLiteral("constant/phaseProperties")
        || relative == QStringLiteral("constant/momentumTransfer")
        || relative == QStringLiteral("constant/heatTransfer")
        || relative == QStringLiteral("system/cfdworkbenchVofDiagnostics")
        || relative == QStringLiteral("system/cfdworkbenchEulerianDiagnostics")) return true;
    return relative.startsWith(QStringLiteral("0/alpha."))
        || relative.startsWith(QStringLiteral("0/U."))
        || relative.startsWith(QStringLiteral("0/e."))
        || relative.startsWith(QStringLiteral("constant/physicalProperties."))
        || relative.startsWith(QStringLiteral("constant/momentumTransport."));
}

} // namespace

OpenFoamDictionaryDialog::OpenFoamDictionaryDialog(
    const std::filesystem::path& caseDirectory,
    const std::filesystem::path& relativeDictionaryPath,
    QWidget* parent)
    : QDialog(parent),
      m_caseDirectory(caseDirectory),
      m_relativePath(relativeDictionaryPath),
      m_dictionaryPath(caseDirectory / relativeDictionaryPath)
{
    setObjectName(QStringLiteral("openFoamNativeDictionaryDialog"));
    setWindowTitle(QStringLiteral("OpenFOAM Native Dictionary — %1").arg(pathToQString(relativeDictionaryPath)));
    setWindowFlag(Qt::WindowMaximizeButtonHint, true);
    setSizeGripEnabled(true);
    setMinimumSize(620, 420);
    resize(980, 760);

    auto* layout = new QVBoxLayout(this);
    auto* pathLabel = new QLabel(QStringLiteral("Case dictionary: %1").arg(pathToQString(m_dictionaryPath)), this);
    pathLabel->setTextInteractionFlags(Qt::TextSelectableByMouse);
    layout->addWidget(pathLabel);

    const bool exists = QFileInfo::exists(pathToQString(m_dictionaryPath));
    m_originalContents = exists ? readTextFile(pathToQString(m_dictionaryPath)) : QString();
    auto* note = new QLabel(exists
        ? QStringLiteral("Edit this file using native OpenFOAM Foundation 14 syntax. Only this dictionary is saved. Existing comments, unknown entries and nested dictionaries are retained as text.")
        : QStringLiteral("This dictionary does not exist yet. Enter a valid OpenFOAM dictionary below to create it. No file is created until Save is selected."), this);
    note->setWordWrap(true);
    layout->addWidget(note);

    m_editor = new QPlainTextEdit(m_originalContents, this);
    m_editor->setObjectName(QStringLiteral("openFoamNativeDictionaryText"));
    m_editor->setLineWrapMode(QPlainTextEdit::NoWrap);
    layout->addWidget(m_editor, 1);

    auto* buttons = new QDialogButtonBox(QDialogButtonBox::Save | QDialogButtonBox::Cancel, this);
    auto* applyButton = buttons->addButton(QStringLiteral("Apply"), QDialogButtonBox::ApplyRole);
    connect(buttons->button(QDialogButtonBox::Save), &QPushButton::clicked, this,
            [this]() { if (saveChanges()) accept(); });
    connect(applyButton, &QPushButton::clicked, this, [this]() { (void)saveChanges(); });
    connect(buttons, &QDialogButtonBox::rejected, this, &QDialog::reject);
    layout->addWidget(buttons);
}

bool OpenFoamDictionaryDialog::validateDictionary(const QString& text, QString* error) const
{
    enum class State { Normal, Quoted, LineComment, BlockComment };
    State state = State::Normal;
    bool escaped = false;
    std::vector<QChar> stack;
    for (qsizetype i = 0; i < text.size(); ++i) {
        const QChar c = text.at(i);
        const QChar next = i + 1 < text.size() ? text.at(i + 1) : QChar();
        if (state == State::LineComment) {
            if (c == QLatin1Char('\n')) state = State::Normal;
            continue;
        }
        if (state == State::BlockComment) {
            if (c == QLatin1Char('*') && next == QLatin1Char('/')) { state = State::Normal; ++i; }
            continue;
        }
        if (state == State::Quoted) {
            if (escaped) escaped = false;
            else if (c == QLatin1Char('\\')) escaped = true;
            else if (c == QLatin1Char('"')) state = State::Normal;
            continue;
        }
        if (c == QLatin1Char('/') && next == QLatin1Char('/')) { state = State::LineComment; ++i; continue; }
        if (c == QLatin1Char('/') && next == QLatin1Char('*')) { state = State::BlockComment; ++i; continue; }
        if (c == QLatin1Char('"')) { state = State::Quoted; continue; }
        if (c == QLatin1Char('{') || c == QLatin1Char('(') || c == QLatin1Char('[')) {
            stack.push_back(c);
            continue;
        }
        if (c == QLatin1Char('}') || c == QLatin1Char(')') || c == QLatin1Char(']')) {
            if (stack.empty()) {
                if (error) *error = QStringLiteral("Unexpected closing delimiter '%1' at character %2.").arg(c).arg(i + 1);
                return false;
            }
            const QChar open = stack.back();
            stack.pop_back();
            const bool matches = (open == QLatin1Char('{') && c == QLatin1Char('}'))
                || (open == QLatin1Char('(') && c == QLatin1Char(')'))
                || (open == QLatin1Char('[') && c == QLatin1Char(']'));
            if (!matches) {
                if (error) *error = QStringLiteral("Mismatched delimiters '%1' and '%2' near character %3.").arg(open, c).arg(i + 1);
                return false;
            }
        }
    }
    if (state == State::Quoted) {
        if (error) *error = QStringLiteral("Unterminated quoted string.");
        return false;
    }
    if (state == State::BlockComment) {
        if (error) *error = QStringLiteral("Unterminated block comment.");
        return false;
    }
    if (!stack.empty()) {
        if (error) *error = QStringLiteral("Unclosed delimiter '%1'.").arg(stack.back());
        return false;
    }
    if (text.trimmed().isEmpty()) {
        if (error) *error = QStringLiteral("The dictionary is empty. Enter the required OpenFOAM entries before saving.");
        return false;
    }
    return true;
}

bool OpenFoamDictionaryDialog::saveChanges()
{
    if (!isSafeRelativePath(m_relativePath)) {
        QMessageBox::critical(this, QStringLiteral("Unsafe dictionary path"),
            QStringLiteral("The selected dictionary path must remain inside the active OpenFOAM case."));
        return false;
    }
    const QString contents = m_editor->toPlainText();
    if (isWorkbenchManagedDictionary(m_relativePath)) {
        const QString path = pathToQString(m_relativePath);
        const auto answer = QMessageBox::warning(this,
            QStringLiteral("Workbench-managed dictionary"),
            QStringLiteral("%1 is also produced from the CFD Workbench project configuration. "
                           "This native edit gives you direct control of the current case, but regenerating the case may replace it with the saved graphical settings. "
                           "Keep a copy of important native edits before regenerating.\n\nContinue with this native edit?").arg(path),
            QMessageBox::Save | QMessageBox::Cancel, QMessageBox::Cancel);
        if (answer != QMessageBox::Save) return false;
    }
    QString validationError;
    if (!validateDictionary(contents, &validationError)) {
        QMessageBox::critical(this, QStringLiteral("Invalid OpenFOAM dictionary structure"), validationError);
        return false;
    }

    const QString targetPath = pathToQString(m_dictionaryPath);
    const bool existsNow = QFileInfo::exists(targetPath);
    const QString diskContents = existsNow ? readTextFile(targetPath) : QString();
    if (diskContents != m_originalContents) {
        QMessageBox::warning(this, QStringLiteral("Dictionary changed outside CFD Workbench"),
            QStringLiteral("The file has changed since this editor was opened. No changes were written. Close and reopen the editor to load the latest contents."));
        return false;
    }

    const QString parentDirectory = pathToQString(m_dictionaryPath.parent_path());
    if (!QDir().mkpath(parentDirectory)) {
        QMessageBox::critical(this, QStringLiteral("Directory creation failed"),
            QStringLiteral("Could not create the dictionary directory: %1").arg(parentDirectory));
        return false;
    }

    if (existsNow) {
        const QString backupDirectory = pathToQString(m_caseDirectory / ".cfdworkbench" / "backups");
        if (!QDir().mkpath(backupDirectory)) {
            QMessageBox::critical(this, QStringLiteral("Backup failed"), QStringLiteral("Could not create the backup directory."));
            return false;
        }
        const QString relativeName = pathToQString(m_relativePath).replace(QLatin1Char('/'), QLatin1Char('_'));
        const QString stamp = QDateTime::currentDateTimeUtc().toString(QStringLiteral("yyyyMMdd'T'HHmmsszzz'Z'"));
        const QString backupPath = QDir(backupDirectory).filePath(QStringLiteral("%1-%2.bak").arg(relativeName, stamp));
        if (!QFile::copy(targetPath, backupPath)) {
            QMessageBox::critical(this, QStringLiteral("Backup failed"),
                QStringLiteral("Could not back up %1. No changes were written.").arg(targetPath));
            return false;
        }
    }

    QSaveFile output(targetPath);
    if (!output.open(QIODevice::WriteOnly | QIODevice::Text)
        || output.write(contents.toUtf8()) < 0 || !output.commit()) {
        QMessageBox::critical(this, QStringLiteral("Dictionary save failed"), output.errorString());
        return false;
    }
    m_originalContents = contents;
    return true;
}
