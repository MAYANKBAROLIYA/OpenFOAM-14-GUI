#include "ui/openfoam_case_browser_dialog.h"

#include "ui/openfoam_dictionary_dialog.h"

#include <QDialogButtonBox>
#include <QDir>
#include <QFileInfo>
#include <QHBoxLayout>
#include <QInputDialog>
#include <QLabel>
#include <QLineEdit>
#include <QMessageBox>
#include <QPushButton>
#include <QTreeWidget>
#include <QTreeWidgetItem>
#include <QVBoxLayout>

#include <algorithm>
#include <functional>
#include <vector>
#include <system_error>

namespace {

QString pathText(const std::filesystem::path& value)
{
    const auto utf8 = value.generic_u8string();
    return QString::fromUtf8(reinterpret_cast<const char*>(utf8.data()), static_cast<qsizetype>(utf8.size()));
}

bool safeRelative(const QString& input, std::filesystem::path* output)
{
    QString normalized = QDir::fromNativeSeparators(input.trimmed());
    if (normalized.isEmpty() || normalized.startsWith(QLatin1Char('/'))
        || normalized.contains(QLatin1Char(':'))) return false;
    const QStringList parts = normalized.split(QLatin1Char('/'), Qt::SkipEmptyParts);
    if (parts.isEmpty()) return false;
    for (const QString& part : parts) {
        if (part == QStringLiteral(".") || part == QStringLiteral("..")) return false;
    }
    *output = std::filesystem::u8path(normalized.toUtf8().constData());
    return !output->empty() && !output->is_absolute();
}

} // namespace

OpenFoamCaseBrowserDialog::OpenFoamCaseBrowserDialog(
    const std::filesystem::path& caseDirectory, QWidget* parent,
    const QString& initialRelativeDirectory)
    : QDialog(parent), m_caseDirectory(caseDirectory),
      m_initialRelativeDirectory(QDir::fromNativeSeparators(initialRelativeDirectory))
{
    setObjectName(QStringLiteral("openFoamCaseBrowserDialog"));
    setWindowTitle(QStringLiteral("Native OpenFOAM Case Files"));
    setWindowFlag(Qt::WindowMaximizeButtonHint, true);
    setSizeGripEnabled(true);
    resize(1000, 740);
    setMinimumSize(680, 500);

    auto* layout = new QVBoxLayout(this);
    QString descriptionText = QStringLiteral(
        "Browse the complete active OpenFOAM case. Every real file under this case root is discovered dynamically, including phase-indexed and custom dictionaries. Select a file and choose Edit, or double-click it. Edits are saved into this case only; existing files are backed up before an atomic save.");
    if (m_initialRelativeDirectory == QStringLiteral("0")) {
        setWindowTitle(QStringLiteral("Initial Fields and Boundary Conditions — 0/"));
        descriptionText += QStringLiteral(
            "\n\nMultiphase fields: edit 0/p_rgh (common pressure), 0/U, 0/alpha.<phase>, and for Eulerian cases each 0/U.<phase> and 0/e.<phase>. The exact phase names are read from the case and are not restricted to water/air. Internal-field values and every patch boundary condition are editable in the native dictionary editor.");
    } else if (m_initialRelativeDirectory == QStringLiteral("constant")) {
        setWindowTitle(QStringLiteral("Physical Properties and Phase Models — constant/"));
        descriptionText += QStringLiteral(
            "\n\nMultiphase dictionaries include phaseProperties, per-phase physicalProperties.<phase> and momentumTransport.<phase>, gravity g, plus Eulerian interaction dictionaries such as momentumTransfer and heatTransfer. All existing files and phase names are discovered dynamically.");
    } else if (m_initialRelativeDirectory == QStringLiteral("system")) {
        setWindowTitle(QStringLiteral("Numerics and Solver Controls — system/"));
        descriptionText += QStringLiteral(
            "\n\nEdit controlDict time-step/write controls, fvSchemes discretisation, fvSolution linear/PIMPLE/MULES controls, fvModels/fvConstraints, and included function-object dictionaries. The browser also exposes custom OpenFOAM dictionaries.");
    }
    auto* description = new QLabel(descriptionText, this);
    description->setWordWrap(true);
    layout->addWidget(description);

    auto* pathLabel = new QLabel(pathText(m_caseDirectory), this);
    pathLabel->setTextInteractionFlags(Qt::TextSelectableByMouse);
    layout->addWidget(pathLabel);

    m_tree = new QTreeWidget(this);
    m_tree->setObjectName(QStringLiteral("openFoamCaseFileTree"));
    m_tree->setHeaderLabels({QStringLiteral("Case directory"), QStringLiteral("Type"), QStringLiteral("Size")});
    m_tree->setColumnWidth(0, 640);
    m_tree->setAlternatingRowColors(true);
    m_tree->setUniformRowHeights(true);

    auto* filterRow = new QHBoxLayout;
    filterRow->addWidget(new QLabel(QStringLiteral("Find file / parameter dictionary:"), this));
    m_filter = new QLineEdit(this);
    m_filter->setObjectName(QStringLiteral("openFoamCaseFileFilter"));
    m_filter->setClearButtonEnabled(true);
    m_filter->setPlaceholderText(QStringLiteral("Search names or paths (e.g. p_rgh, heatTransfer, U.water, fvSolution)…"));
    filterRow->addWidget(m_filter, 1);
    layout->addLayout(filterRow);
    layout->addWidget(m_tree, 1);
    connect(m_filter, &QLineEdit::textChanged, this, [this](const QString& value) {
        if (m_tree->topLevelItemCount() > 0) applyFilter(m_tree->topLevelItem(0), value.trimmed());
    });
    connect(m_tree, &QTreeWidget::itemDoubleClicked, this,
            [this](QTreeWidgetItem* item, int) {
                if (item != nullptr && item->data(0, Qt::UserRole + 1).toBool()) editSelected();
                else if (item != nullptr) item->setExpanded(!item->isExpanded());
            });

    auto* commandRow = new QHBoxLayout;
    auto* edit = new QPushButton(QStringLiteral("Edit Selected File…"), this);
    auto* newFile = new QPushButton(QStringLiteral("New Dictionary / File…"), this);
    auto* newDirectory = new QPushButton(QStringLiteral("New Directory…"), this);
    auto* refreshButton = new QPushButton(QStringLiteral("Refresh"), this);
    commandRow->addWidget(edit);
    commandRow->addWidget(newFile);
    commandRow->addWidget(newDirectory);
    commandRow->addStretch(1);
    commandRow->addWidget(refreshButton);
    layout->addLayout(commandRow);
    connect(edit, &QPushButton::clicked, this, [this]() { editSelected(); });
    connect(newFile, &QPushButton::clicked, this, [this]() { createFile(); });
    connect(newDirectory, &QPushButton::clicked, this, [this]() { createDirectory(); });
    connect(refreshButton, &QPushButton::clicked, this, [this]() { refresh(); });

    auto* buttons = new QDialogButtonBox(QDialogButtonBox::Close, this);
    connect(buttons, &QDialogButtonBox::rejected, this, &QDialog::reject);
    layout->addWidget(buttons);
    refresh();
}

void OpenFoamCaseBrowserDialog::refresh()
{
    m_tree->clear();
    if (!std::filesystem::is_directory(m_caseDirectory)) {
        QMessageBox::warning(this, QStringLiteral("Case directory unavailable"),
            QStringLiteral("The selected OpenFOAM case directory does not exist."));
        return;
    }

    auto* root = new QTreeWidgetItem(m_tree, {pathText(m_caseDirectory.filename()), QStringLiteral("Case root"), QString()});
    root->setData(0, Qt::UserRole, QString());
    std::function<void(QTreeWidgetItem*, const std::filesystem::path&, unsigned)> addEntries;
    addEntries = [&](QTreeWidgetItem* parent, const std::filesystem::path& directory, unsigned depth) {
        // OpenFOAM cases may contain nested include/function directories. Symlinks
        // are excluded above, so allow a generous native hierarchy depth instead
        // of silently truncating ordinary user dictionaries at depth 12.
        if (depth > 64U) return;
        std::error_code error;
        std::vector<std::filesystem::directory_entry> entries;
        for (std::filesystem::directory_iterator it(directory,
                 std::filesystem::directory_options::skip_permission_denied, error), end;
             !error && it != end; it.increment(error)) {
            const auto name = it->path().filename().u8string();
            if (name.empty()) continue;
            // Native OpenFOAM cases can legitimately contain dot-prefixed files
            // and include fragments. Show every real entry, including hidden
            // native files; only symlinks are excluded to keep traversal inside
            // the selected case root.
            if (it->is_symlink(error)) continue;
            entries.push_back(*it);
        }
        std::sort(entries.begin(), entries.end(), [](const auto& a, const auto& b) {
            const bool ad = a.is_directory();
            const bool bd = b.is_directory();
            if (ad != bd) return ad > bd;
            return a.path().filename().generic_string() < b.path().filename().generic_string();
        });
        for (const auto& entry : entries) {
            const auto relative = std::filesystem::relative(entry.path(), m_caseDirectory, error);
            if (error) { error.clear(); continue; }
            const QString relativeText = pathText(relative);
            if (entry.is_directory(error)) {
                auto* item = new QTreeWidgetItem(parent, {pathText(entry.path().filename()), QStringLiteral("Directory"), QString()});
                item->setData(0, Qt::UserRole, relativeText);
                if (relativeText.startsWith(QStringLiteral(".cfdworkbench/"))
                    || relativeText == QStringLiteral(".cfdworkbench")) {
                    item->setToolTip(0, QStringLiteral("CFD Workbench internal backups/metadata. These are shown for transparency but should not be modified as OpenFOAM dictionaries."));
                }
                addEntries(item, entry.path(), depth + 1U);
            } else if (entry.is_regular_file(error)) {
                const auto bytes = entry.file_size(error);
                // Extremely large field/mesh data files are listed, but are not
                // opened into a text editor where doing so could exhaust memory.
                const bool editable = !error && bytes <= 16U * 1024U * 1024U;
                auto* item = new QTreeWidgetItem(parent, {
                    pathText(entry.path().filename()),
                    editable ? QStringLiteral("File") : QStringLiteral("Large file (not text-editable)"),
                    error ? QString() : QString::number(static_cast<qulonglong>(bytes))});
                item->setData(0, Qt::UserRole, relativeText);
                const bool workbenchInternal = relativeText == QStringLiteral(".cfdworkbench-generated")
                    || relativeText.startsWith(QStringLiteral(".cfdworkbench/"));
                item->setData(0, Qt::UserRole + 1, editable && !workbenchInternal);
                if (workbenchInternal) item->setToolTip(0, QStringLiteral("CFD Workbench internal metadata/backup file; protected from accidental native editing."));
                else if (!editable) item->setToolTip(0, QStringLiteral("Files larger than 16 MiB are listed but not opened in the native text editor."));
            }
        }
    };
    addEntries(root, m_caseDirectory, 0U);
    root->setExpanded(true);

    // When launched from the Simulation Tree, expand and select the requested
    // native directory (0/, constant/, system/, postProcessing/). Unknown or
    // absent optional directories leave the browser at the case root.
    if (!m_initialRelativeDirectory.isEmpty()) {
        std::function<QTreeWidgetItem*(QTreeWidgetItem*)> findRelative;
        findRelative = [&](QTreeWidgetItem* parent) -> QTreeWidgetItem* {
            if (parent->data(0, Qt::UserRole).toString() == m_initialRelativeDirectory)
                return parent;
            for (int i = 0; i < parent->childCount(); ++i) {
                if (auto* found = findRelative(parent->child(i))) return found;
            }
            return nullptr;
        };
        if (auto* selected = findRelative(root)) {
            QTreeWidgetItem* current = selected;
            while (current != nullptr) { current->setExpanded(true); current = current->parent(); }
            m_tree->setCurrentItem(selected);
            m_tree->scrollToItem(selected);
        }
    }
    applyFilter(root, m_filter ? m_filter->text().trimmed() : QString());
}

void OpenFoamCaseBrowserDialog::applyFilter(QTreeWidgetItem* item, const QString& filter) const
{
    if (item == nullptr) return;
    const bool matchesSelf = filter.isEmpty()
        || item->text(0).contains(filter, Qt::CaseInsensitive)
        || item->data(0, Qt::UserRole).toString().contains(filter, Qt::CaseInsensitive);
    bool matchesChild = false;
    for (int i = 0; i < item->childCount(); ++i) {
        auto* child = item->child(i);
        applyFilter(child, filter);
        matchesChild = matchesChild || !child->isHidden();
    }
    item->setHidden(!matchesSelf && !matchesChild);
    if (!filter.isEmpty() && matchesChild) item->setExpanded(true);
}

void OpenFoamCaseBrowserDialog::editSelected()
{
    const auto* item = m_tree->currentItem();
    if (item == nullptr || !item->data(0, Qt::UserRole + 1).toBool()) {
        QMessageBox::information(this, QStringLiteral("Select a text file"),
            QStringLiteral("Select a text file to edit. Select a directory to use it as the location for a new file or directory."));
        return;
    }
    std::filesystem::path relative;
    if (!safeRelative(item->data(0, Qt::UserRole).toString(), &relative)) return;
    openFile(relative);
}

void OpenFoamCaseBrowserDialog::openFile(const std::filesystem::path& relativePath)
{
    OpenFoamDictionaryDialog editor(m_caseDirectory, relativePath, this);
    if (editor.exec() == QDialog::Accepted) refresh();
}

void OpenFoamCaseBrowserDialog::createFile()
{
    const auto* selected = m_tree->currentItem();
    QString base = selected ? selected->data(0, Qt::UserRole).toString() : QString();
    if (selected && selected->data(0, Qt::UserRole + 1).toBool()) {
        const int slash = base.lastIndexOf(QLatin1Char('/'));
        base = slash >= 0 ? base.left(slash) : QString();
    }
    const QString entered = QInputDialog::getText(this, QStringLiteral("Create native OpenFOAM file"),
        QStringLiteral("File path relative to the case root (for example system/myCustomDict):"),
        QLineEdit::Normal, base.isEmpty() ? QString() : base + QLatin1Char('/'));
    if (entered.isEmpty()) return;
    std::filesystem::path relative;
    if (!safeRelative(entered, &relative)) {
        QMessageBox::warning(this, QStringLiteral("Invalid path"), QStringLiteral("Use a relative path inside the case. Absolute paths and '..' are not allowed."));
        return;
    }
    const auto target = m_caseDirectory / relative;
    std::error_code error;
    if (std::filesystem::exists(target, error)) {
        QMessageBox::warning(this, QStringLiteral("File already exists"), QStringLiteral("The selected path already exists. Select it in the tree to edit it."));
        return;
    }
    openFile(relative);
}

void OpenFoamCaseBrowserDialog::createDirectory()
{
    const auto* selected = m_tree->currentItem();
    QString base = selected ? selected->data(0, Qt::UserRole).toString() : QString();
    if (selected && selected->data(0, Qt::UserRole + 1).toBool()) {
        const int slash = base.lastIndexOf(QLatin1Char('/'));
        base = slash >= 0 ? base.left(slash) : QString();
    }
    const QString entered = QInputDialog::getText(this, QStringLiteral("Create native OpenFOAM directory"),
        QStringLiteral("Directory path relative to the case root:"), QLineEdit::Normal,
        base.isEmpty() ? QString() : base + QLatin1Char('/'));
    if (entered.isEmpty()) return;
    std::filesystem::path relative;
    if (!safeRelative(entered, &relative)) {
        QMessageBox::warning(this, QStringLiteral("Invalid path"), QStringLiteral("Use a relative path inside the case. Absolute paths and '..' are not allowed."));
        return;
    }
    const QString target = QDir(pathText(m_caseDirectory)).filePath(pathText(relative));
    if (!QDir().mkpath(target)) {
        QMessageBox::critical(this, QStringLiteral("Directory creation failed"), QStringLiteral("Could not create %1").arg(target));
        return;
    }
    refresh();
}
