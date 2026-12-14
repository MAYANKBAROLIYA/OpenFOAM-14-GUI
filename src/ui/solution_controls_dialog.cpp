#include "ui/solution_controls_dialog.h"

#include <QCheckBox>
#include <QDateTime>
#include <QDialogButtonBox>
#include <QDoubleSpinBox>
#include <QDir>
#include <QFile>
#include <QFileInfo>
#include <QFormLayout>
#include <QGroupBox>
#include <QLabel>
#include <QLineEdit>
#include <QDoubleValidator>
#include <QMessageBox>
#include <QPlainTextEdit>
#include <QTabWidget>
#include <QSaveFile>
#include <QRegularExpression>
#include <QSpinBox>
#include <QVBoxLayout>
#include <QTableWidget>
#include <QTableWidgetItem>
#include <QHeaderView>
#include <QScrollArea>
#include <QGuiApplication>
#include <QScreen>
#include <QFrame>
#include <QHBoxLayout>
#include <QInputDialog>
#include <QPushButton>
#include <QSignalBlocker>

#include <algorithm>
#include <cmath>

namespace {

QString pathToQString(const std::filesystem::path& path)
{
    const auto utf8 = path.u8string();
    return QString::fromUtf8(reinterpret_cast<const char*>(utf8.data()), static_cast<qsizetype>(utf8.size()));
}

QString readFile(const QString& path)
{
    QFile file(path);
    if (!file.open(QIODevice::ReadOnly | QIODevice::Text)) return {};
    return QString::fromUtf8(file.readAll());
}

QString extractBlock(const QString& source, const QString& name)
{
    const int nameIndex = source.indexOf(QRegularExpression(QStringLiteral("(?:^|\\n)\\s*%1\\s*\\{").arg(QRegularExpression::escape(name))));
    if (nameIndex < 0) return {};
    const int open = source.indexOf(QLatin1Char('{'), nameIndex);
    if (open < 0) return {};
    int depth = 0;
    bool inLineComment = false;
    bool inBlockComment = false;
    bool quoted = false;
    for (int i = open; i < source.size(); ++i) {
        const QChar c = source.at(i);
        const QChar next = i + 1 < source.size() ? source.at(i + 1) : QChar();
        if (inLineComment) { if (c == QLatin1Char('\n')) inLineComment = false; continue; }
        if (inBlockComment) { if (c == QLatin1Char('*') && next == QLatin1Char('/')) { inBlockComment = false; ++i; } continue; }
        if (quoted) { if (c == QLatin1Char('"') && (i == 0 || source.at(i - 1) != QLatin1Char('\\'))) quoted = false; continue; }
        if (c == QLatin1Char('/') && next == QLatin1Char('/')) { inLineComment = true; ++i; continue; }
        if (c == QLatin1Char('/') && next == QLatin1Char('*')) { inBlockComment = true; ++i; continue; }
        if (c == QLatin1Char('"')) { quoted = true; continue; }
        if (c == QLatin1Char('{')) ++depth;
        else if (c == QLatin1Char('}')) {
            --depth;
            if (depth == 0) return source.mid(open + 1, i - open - 1);
        }
    }
    return {};
}

QString readScalar(const QString& block, const QString& key, const QString& fallback)
{
    const QRegularExpression expression(QStringLiteral("(?:^|\\n)\\s*%1\\s+([^;]+);").arg(QRegularExpression::escape(key)));
    const auto match = expression.match(block);
    return match.hasMatch() ? match.captured(1).trimmed() : fallback;
}

bool locateNamedBlock(const QString& source, const QString& name, int* nameStart, int* openBrace, int* closeBrace)
{
    const QRegularExpression header(QStringLiteral("(?:^|\\n)[ \\t]*%1\\s*\\{").arg(QRegularExpression::escape(name)));
    const auto match = header.match(source);
    if (!match.hasMatch()) return false;
    const int open = source.indexOf(QLatin1Char('{'), match.capturedStart());
    if (open < 0) return false;
    int depth = 0;
    bool lineComment = false, blockComment = false, quoted = false, escaped = false;
    for (int i = open; i < source.size(); ++i) {
        const QChar c = source.at(i);
        const QChar next = i + 1 < source.size() ? source.at(i + 1) : QChar();
        if (lineComment) { if (c == QLatin1Char('\n')) lineComment = false; continue; }
        if (blockComment) { if (c == QLatin1Char('*') && next == QLatin1Char('/')) { blockComment = false; ++i; } continue; }
        if (quoted) { if (escaped) escaped = false; else if (c == QLatin1Char('\\')) escaped = true; else if (c == QLatin1Char('"')) quoted = false; continue; }
        if (c == QLatin1Char('/') && next == QLatin1Char('/')) { lineComment = true; ++i; continue; }
        if (c == QLatin1Char('/') && next == QLatin1Char('*')) { blockComment = true; ++i; continue; }
        if (c == QLatin1Char('"')) { quoted = true; continue; }
        if (c == QLatin1Char('{')) ++depth;
        else if (c == QLatin1Char('}') && --depth == 0) {
            if (nameStart) *nameStart = match.capturedStart();
            if (openBrace) *openBrace = open;
            if (closeBrace) *closeBrace = i;
            return true;
        }
    }
    return false;
}

bool insertNamedBlockAtPath(QString& source, const QStringList& parents, qsizetype level,
                            const QString& entryName, const QString& entryBody)
{
    if (level >= parents.size()) {
        int nameStart = -1, open = -1, close = -1;
        if (locateNamedBlock(source, entryName, &nameStart, &open, &close)) return false;
        source += QStringLiteral("\n    %1\n    {\n%2\n    }\n").arg(entryName, entryBody);
        return true;
    }
    int nameStart = -1, open = -1, close = -1;
    if (!locateNamedBlock(source, parents.at(level), &nameStart, &open, &close)) return false;
    QString body = source.mid(open + 1, close - open - 1);
    if (!insertNamedBlockAtPath(body, parents, level + 1, entryName, entryBody)) return false;
    source.replace(open + 1, close - open - 1, body);
    return true;
}

QString nestedBlock(const QString& source, const QStringList& parents, qsizetype level, const QString& entryName)
{
    if (level >= parents.size()) return extractBlock(source, entryName);
    const QString parent = extractBlock(source, parents.at(level));
    if (parent.isEmpty()) return {};
    return nestedBlock(parent, parents, level + 1, entryName);
}

bool replaceNamedBlockAtPath(QString& source, const QStringList& parents, qsizetype level,
                             const QString& entryName, const QString& entryBody)
{
    if (level >= parents.size()) {
        int nameStart = -1, open = -1, close = -1;
        if (!locateNamedBlock(source, entryName, &nameStart, &open, &close)) {
            source += QStringLiteral("\n    %1\n    {\n%2\n    }\n").arg(entryName, entryBody);
            return true;
        }
        source.replace(open + 1, close - open - 1, QStringLiteral("\n%1\n    ").arg(entryBody));
        return true;
    }
    int nameStart = -1, open = -1, close = -1;
    if (!locateNamedBlock(source, parents.at(level), &nameStart, &open, &close)) return false;
    QString body = source.mid(open + 1, close - open - 1);
    if (!replaceNamedBlockAtPath(body, parents, level + 1, entryName, entryBody)) return false;
    source.replace(open + 1, close - open - 1, body);
    return true;
}

bool setScalar(QString& source, const QString& blockName, const QString& key, const QString& value)
{
    const QRegularExpression blockExpression(QStringLiteral("(?:^|\\n)([ \\t]*)%1\\s*\\{").arg(QRegularExpression::escape(blockName)));
    const auto blockMatch = blockExpression.match(source);
    if (!blockMatch.hasMatch()) return false;
    const int open = source.indexOf(QLatin1Char('{'), blockMatch.capturedEnd() - 1);
    if (open < 0) return false;
    int depth = 0;
    int close = -1;
    bool inLineComment = false;
    bool inBlockComment = false;
    bool quoted = false;
    for (int i = open; i < source.size(); ++i) {
        const QChar c = source.at(i);
        const QChar next = i + 1 < source.size() ? source.at(i + 1) : QChar();
        if (inLineComment) { if (c == QLatin1Char('\n')) inLineComment = false; continue; }
        if (inBlockComment) {
            if (c == QLatin1Char('*') && next == QLatin1Char('/')) { inBlockComment = false; ++i; }
            continue;
        }
        if (quoted) {
            if (c == QLatin1Char('"') && (i == 0 || source.at(i - 1) != QLatin1Char('\\'))) quoted = false;
            continue;
        }
        if (c == QLatin1Char('/') && next == QLatin1Char('/')) { inLineComment = true; ++i; continue; }
        if (c == QLatin1Char('/') && next == QLatin1Char('*')) { inBlockComment = true; ++i; continue; }
        if (c == QLatin1Char('"')) { quoted = true; continue; }
        if (c == QLatin1Char('{')) ++depth;
        else if (c == QLatin1Char('}')) {
            --depth;
            if (depth == 0) { close = i; break; }
        }
    }
    if (close < 0) return false;
    QString body = source.mid(open + 1, close - open - 1);
    const QRegularExpression entry(QStringLiteral("(^|\\n)([ \\t]*)%1\\s+[^;]*;").arg(QRegularExpression::escape(key)));
    if (entry.match(body).hasMatch()) {
        body.replace(entry, QStringLiteral("\\1\\2%1 %2;").arg(key, value));
    } else {
        body += QStringLiteral("\\n    %1 %2;\\n").arg(key, value);
    }
    source.replace(open + 1, close - open - 1, body);
    return true;
}

// Update a scalar in an explicitly nested dictionary path. Operating on each
// extracted parent body prevents similarly named dictionaries elsewhere in
// fvSolution (for example residualControl and solvers) from being modified.
bool setScalarAtPath(QString& source, const QStringList& path, qsizetype level,
                     const QString& key, const QString& value)
{
    if (path.isEmpty() || level >= path.size()) return false;
    int nameStart = -1, open = -1, close = -1;
    if (!locateNamedBlock(source, path.at(level), &nameStart, &open, &close)) return false;
    QString body = source.mid(open + 1, close - open - 1);
    if (level + 1 < path.size()) {
        if (!setScalarAtPath(body, path, level + 1, key, value)) return false;
    } else {
        const QString wrapperName = QStringLiteral("__cfdwScopedDictionary__");
        QString wrapper = QStringLiteral("%1\n{\n%2\n}\n").arg(wrapperName, body);
        if (!setScalar(wrapper, wrapperName, key, value)) return false;
        body = extractBlock(wrapper, wrapperName);
    }
    source.replace(open + 1, close - open - 1, body);
    return true;
}

bool hasBalancedDictionaryBraces(const QString& source)
{
    int depth = 0;
    bool lineComment = false, blockComment = false, quoted = false, escaped = false;
    for (qsizetype i = 0; i < source.size(); ++i) {
        const QChar c = source.at(i);
        const QChar next = i + 1 < source.size() ? source.at(i + 1) : QChar();
        if (lineComment) { if (c == QLatin1Char('\n')) lineComment = false; continue; }
        if (blockComment) { if (c == QLatin1Char('*') && next == QLatin1Char('/')) { blockComment = false; ++i; } continue; }
        if (quoted) { if (escaped) escaped = false; else if (c == QLatin1Char('\\')) escaped = true; else if (c == QLatin1Char('"')) quoted = false; continue; }
        if (c == QLatin1Char('/') && next == QLatin1Char('/')) { lineComment = true; ++i; continue; }
        if (c == QLatin1Char('/') && next == QLatin1Char('*')) { blockComment = true; ++i; continue; }
        if (c == QLatin1Char('"')) quoted = true;
        else if (c == QLatin1Char('{')) ++depth;
        else if (c == QLatin1Char('}') && --depth < 0) return false;
    }
    return depth == 0 && !quoted && !blockComment;
}

QSpinBox* makeInt(QWidget* parent, int value, int min, int max)
{
    auto* spin = new QSpinBox(parent);
    spin->setRange(min, max);
    spin->setValue(value);
    return spin;
}

} // namespace

SolutionControlsDialog::SolutionControlsDialog(const std::filesystem::path& caseDirectory, QWidget* parent)
    : QDialog(parent), m_caseDirectory(caseDirectory), m_fvSolutionPath(caseDirectory / "system" / "fvSolution")
{
    setObjectName(QStringLiteral("solutionControlsDialog"));
    setWindowTitle(QStringLiteral("fvSolution — OpenFOAM Foundation 14"));
    setWindowFlag(Qt::WindowMaximizeButtonHint, true);
    setSizeGripEnabled(true);
    QScreen* targetScreen = parentWidget() != nullptr ? parentWidget()->screen() : nullptr;
    if (targetScreen == nullptr) targetScreen = screen();
    if (targetScreen == nullptr) targetScreen = QGuiApplication::primaryScreen();
    const QRect available = targetScreen != nullptr
        ? targetScreen->availableGeometry() : QRect(0, 0, 1280, 800);
    const int maximumWidth = std::max(480, available.width() - 32);
    const int maximumHeight = std::max(320, available.height() - 48);
    const int minimumWidth = std::min(620, maximumWidth);
    const int minimumHeight = std::min(420, maximumHeight);
    setMinimumSize(minimumWidth, minimumHeight);
    setMaximumSize(maximumWidth, maximumHeight);
    const int initialWidth = std::min(980, maximumWidth);
    const int initialHeight = std::min(760, maximumHeight);
    resize(initialWidth, initialHeight);
    move(available.x() + (available.width() - initialWidth) / 2,
         available.y() + (available.height() - initialHeight) / 2);
    const QString path = pathToQString(m_fvSolutionPath);
    const QString solution = readFile(path);
    m_originalContents = solution;
    const QString schemes = readFile(pathToQString(caseDirectory / "system" / "fvSchemes"));
    if (solution.isEmpty() || schemes.isEmpty()) {
        QVBoxLayout* layout = new QVBoxLayout(this);
        auto* message = new QLabel(QStringLiteral("The selected case must contain system/fvSolution and system/fvSchemes."), this);
        message->setWordWrap(true);
        layout->addWidget(message);
        auto* buttons = new QDialogButtonBox(QDialogButtonBox::Close, this);
        layout->addWidget(buttons);
        connect(buttons, &QDialogButtonBox::rejected, this, &QDialog::reject);
        connect(buttons, &QDialogButtonBox::accepted, this, &QDialog::reject);
        return;
    }
    const QString pimpleBlock = extractBlock(solution, QStringLiteral("PIMPLE"));
    const QString pisoBlock = extractBlock(solution, QStringLiteral("PISO"));
    m_transient = !pimpleBlock.isEmpty() || !pisoBlock.isEmpty();
    m_algorithmName = !pimpleBlock.isEmpty() ? QStringLiteral("PIMPLE")
        : (!pisoBlock.isEmpty() ? QStringLiteral("PISO") : QStringLiteral("SIMPLE"));
    const QString ddtDefault = readScalar(extractBlock(schemes, QStringLiteral("ddtSchemes")),
                                          QStringLiteral("default"), QStringLiteral("unspecified"));
    const bool ddtMatches = m_transient
        ? (ddtDefault.startsWith(QStringLiteral("Euler"))
           || ddtDefault.startsWith(QStringLiteral("backward"))
           || ddtDefault.startsWith(QStringLiteral("CrankNicolson")))
        : (ddtDefault == QStringLiteral("steadyState") || ddtDefault == QStringLiteral("localEuler"));
    const QString algorithm = m_algorithmName;
    const QString algorithmBlock = extractBlock(solution, algorithm);
    m_hasPressureReference = QRegularExpression(QStringLiteral("(?:^|\\n)\\s*pRefCell\\s+[^;]+;")).match(algorithmBlock).hasMatch()
        || QRegularExpression(QStringLiteral("(?:^|\\n)\\s*pRefValue\\s+[^;]+;")).match(algorithmBlock).hasMatch();
    const QString allLinearSolvers = extractBlock(solution, QStringLiteral("solvers"));
    const QString relaxationBlock = extractBlock(solution, QStringLiteral("relaxationFactors"));
    const QString fieldRelaxationBlock = extractBlock(relaxationBlock, QStringLiteral("fields"));
    const QString equationRelaxationBlock = extractBlock(relaxationBlock, QStringLiteral("equations"));

    auto* root = new QVBoxLayout(this);
    auto* tabs = new QTabWidget(this);
    auto* graphicalScroll = new QScrollArea(tabs);
    graphicalScroll->setObjectName(QStringLiteral("fvSolutionGraphicalScrollArea"));
    graphicalScroll->setWidgetResizable(true);
    graphicalScroll->setFrameShape(QFrame::NoFrame);
    graphicalScroll->setHorizontalScrollBarPolicy(Qt::ScrollBarAsNeeded);
    graphicalScroll->setVerticalScrollBarPolicy(Qt::ScrollBarAsNeeded);
    auto* graphicalPage = new QWidget(graphicalScroll);
    auto* graphicalLayout = new QVBoxLayout(graphicalPage);
    auto* intro = new QLabel(QStringLiteral("Edit the active %1 algorithm controls in system/fvSolution. The other algorithm and unrelated solver dictionaries are preserved. The configured ddtSchemes default is: %2.")
        .arg(algorithm, ddtDefault), graphicalPage);
    intro->setWordWrap(true);
    graphicalLayout->addWidget(intro);
    if (!ddtMatches) {
        auto* warning = new QLabel(QStringLiteral("Warning: fvSchemes time discretisation does not match the active %1 algorithm. This editor will not change the time scheme. Correct the mismatch in fvSchemes before running.").arg(algorithm), graphicalPage);
        warning->setWordWrap(true);
        warning->setProperty("role", QStringLiteral("warningText"));
        graphicalLayout->addWidget(warning);
    }
    auto* group = new QGroupBox(algorithm + QStringLiteral(" controls"), graphicalPage);
    auto* form = new QFormLayout(group);
    if (m_algorithmName == QStringLiteral("PIMPLE")) {
        m_outerCorrectors = makeInt(group, readScalar(algorithmBlock, QStringLiteral("nOuterCorrectors"), QStringLiteral("2")).toInt(), 1, 100);
        form->addRow(QStringLiteral("nOuterCorrectors"), m_outerCorrectors);
    }
    if (m_transient) {
        m_correctors = makeInt(group, readScalar(algorithmBlock, QStringLiteral("nCorrectors"), QStringLiteral("2")).toInt(), 1, 100);
        form->addRow(QStringLiteral("nCorrectors"), m_correctors);
        m_momentumPredictor = new QCheckBox(QStringLiteral("momentumPredictor"), group);
        m_momentumPredictor->setChecked(readScalar(algorithmBlock, QStringLiteral("momentumPredictor"), QStringLiteral("yes")) != QStringLiteral("no"));
        form->addRow(m_momentumPredictor);
    }
    m_nonOrthogonalCorrectors = makeInt(group, readScalar(algorithmBlock, QStringLiteral("nNonOrthogonalCorrectors"), QStringLiteral("0")).toInt(), 0, 50);
    form->addRow(QStringLiteral("nNonOrthogonalCorrectors"), m_nonOrthogonalCorrectors);
    if (m_hasPressureReference) {
        m_pressureReferenceCell = makeInt(group, readScalar(algorithmBlock, QStringLiteral("pRefCell"), QStringLiteral("0")).toInt(), 0, 2000000000);
        form->addRow(QStringLiteral("pRefCell"), m_pressureReferenceCell);
        m_pressureReferenceValue = new QDoubleSpinBox(group);
        m_pressureReferenceValue->setRange(-1.0e12, 1.0e12);
        m_pressureReferenceValue->setDecimals(10);
        m_pressureReferenceValue->setValue(readScalar(algorithmBlock, QStringLiteral("pRefValue"), QStringLiteral("0")).toDouble());
        form->addRow(QStringLiteral("pRefValue"), m_pressureReferenceValue);
    } else {
        auto* referenceNote = new QLabel(QStringLiteral("No pRefCell / pRefValue is currently present. Pressure reference is controlled by the case boundary conditions. Use Native Dictionary only when a reference cell is required by this case."), group);
        referenceNote->setWordWrap(true);
        form->addRow(referenceNote);
    }
    graphicalLayout->addWidget(group);

    auto* residualGroup = new QGroupBox(QStringLiteral("residualControl — convergence criteria"), graphicalPage);
    auto* residualLayout = new QVBoxLayout(residualGroup);
    auto* residualNote = new QLabel(QStringLiteral("Edit residualControl entries for this %1 algorithm. Each field can have its own tolerance and relTol. The native nested entries are preserved when this text is unchanged.").arg(algorithm), residualGroup);
    residualNote->setWordWrap(true);
    residualLayout->addWidget(residualNote);
    m_residualControlEditor = new QPlainTextEdit(extractBlock(algorithmBlock, QStringLiteral("residualControl")), residualGroup);
    m_residualControlEditor->setObjectName(QStringLiteral("fvSolutionResidualControlEditor"));
    m_residualControlEditor->setMaximumHeight(145);
    m_residualControlEditor->setPlaceholderText(QStringLiteral("p { tolerance 1e-4; relTol 0; }\nU { tolerance 1e-5; relTol 0; }"));
    residualLayout->addWidget(m_residualControlEditor);
    graphicalLayout->addWidget(residualGroup);

    auto* linearGroup = new QGroupBox(QStringLiteral("solvers — per-field linear equation solver controls"), graphicalPage);
    auto* linearLayout = new QVBoxLayout(linearGroup);
    auto* solverHelp = new QLabel(QStringLiteral("Every entry under solvers is listed independently, including pFinal, field groups and regular-expression keys. Edit the fields applicable to the selected linear solver. Advanced or uncommon keywords remain available in Native Dictionary mode."), linearGroup);
    solverHelp->setWordWrap(true);
    linearLayout->addWidget(solverHelp);
    m_fieldSolverTable = new QTableWidget(linearGroup);
    m_fieldSolverTable->setObjectName(QStringLiteral("fvSolutionPerFieldSolverTable"));
    const QStringList solverColumns = {
        QStringLiteral("Field / regex"), QStringLiteral("solver"), QStringLiteral("tolerance"),
        QStringLiteral("relTol"), QStringLiteral("maxIter"), QStringLiteral("preconditioner"),
        QStringLiteral("smoother"), QStringLiteral("nSweeps"), QStringLiteral("agglomerator"),
        QStringLiteral("cacheAgglomeration"), QStringLiteral("nCellsInCoarsestLevel"),
        QStringLiteral("mergeLevels"), QStringLiteral("nPreSweeps"), QStringLiteral("nPostSweeps"),
        QStringLiteral("nFinestSweeps"), QStringLiteral("maxPreSweeps"), QStringLiteral("maxPostSweeps"),
        QStringLiteral("directSolveCoarsest"), QStringLiteral("preSweepsLevelMultiplier"),
        QStringLiteral("postSweepsLevelMultiplier"), QStringLiteral("interpolateCorrection"),
        QStringLiteral("scaleCorrection")
    };
    m_fieldSolverTable->setColumnCount(solverColumns.size());
    m_fieldSolverTable->setHorizontalHeaderLabels(solverColumns);
    m_fieldSolverTable->horizontalHeader()->setSectionResizeMode(QHeaderView::ResizeToContents);
    m_fieldSolverTable->horizontalHeader()->setStretchLastSection(false);
    m_fieldSolverTable->setHorizontalScrollMode(QAbstractItemView::ScrollPerPixel);
    m_fieldSolverTable->setVerticalScrollMode(QAbstractItemView::ScrollPerPixel);
    m_fieldSolverTable->setHorizontalScrollBarPolicy(Qt::ScrollBarAsNeeded);
    m_fieldSolverTable->setAlternatingRowColors(true);
    m_fieldSolverTable->setMaximumHeight(285);
    m_fieldSolverTable->setMinimumHeight(150);
    const QRegularExpression solverEntry(QStringLiteral("(?:^|\\n)\\s*(\"[^\"\\n]+\"|[A-Za-z0-9_.*|()$-]+)\\s*\\{([^{}]*)\\}"));
    const QStringList solverKeys = solverColumns.mid(1);
    QRegularExpressionMatchIterator solverMatches = solverEntry.globalMatch(allLinearSolvers);
    while (solverMatches.hasNext()) {
        const auto match = solverMatches.next();
        const QString fieldName = match.captured(1).trimmed();
        const QString fieldBody = match.captured(2);
        const int row = m_fieldSolverTable->rowCount();
        m_fieldSolverTable->insertRow(row);
        auto* nameItem = new QTableWidgetItem(fieldName);
        nameItem->setFlags(nameItem->flags() & ~Qt::ItemIsEditable);
        m_fieldSolverTable->setItem(row, 0, nameItem);
        for (int column = 1; column < solverColumns.size(); ++column) {
            const QString value = readScalar(fieldBody, solverKeys.at(column - 1), QString());
            m_fieldSolverTable->setItem(row, column, new QTableWidgetItem(value));
        }
    }
    if (m_fieldSolverTable->rowCount() == 0) {
        auto* empty = new QLabel(QStringLiteral("No field solver dictionaries were found under solvers. Add valid entries in Native Dictionary mode."), linearGroup);
        empty->setWordWrap(true);
        linearLayout->addWidget(empty);
    }
    linearLayout->addWidget(m_fieldSolverTable, 1);
    auto* solverActions = new QHBoxLayout();
    auto* addSolverEntry = new QPushButton(QStringLiteral("Add field solver entry"), linearGroup);
    addSolverEntry->setObjectName(QStringLiteral("addFieldSolverEntryButton"));
    solverActions->addWidget(addSolverEntry);
    solverActions->addStretch(1);
    linearLayout->addLayout(solverActions);
    connect(addSolverEntry, &QPushButton::clicked, this, [this]() {
        bool accepted = false;
        const QString fieldName = QInputDialog::getText(this, QStringLiteral("Add fvSolution solver entry"),
            QStringLiteral("Field name or regular-expression key (e.g. pFinal, U, \"(k|epsilon)Final\")"),
            QLineEdit::Normal, QString(), &accepted).trimmed();
        if (!accepted || fieldName.isEmpty()) return;
        for (int row = 0; row < m_fieldSolverTable->rowCount(); ++row) {
            if (m_fieldSolverTable->item(row, 0) && m_fieldSolverTable->item(row, 0)->text().trimmed() == fieldName) {
                QMessageBox::information(this, QStringLiteral("Entry already exists"), QStringLiteral("A solver entry for '%1' is already listed.").arg(fieldName));
                return;
            }
        }
        const int row = m_fieldSolverTable->rowCount();
        m_fieldSolverTable->insertRow(row);
        m_fieldSolverTable->setItem(row, 0, new QTableWidgetItem(fieldName));
        for (int column = 1; column < m_fieldSolverTable->columnCount(); ++column)
            m_fieldSolverTable->setItem(row, column, new QTableWidgetItem());
        m_fieldSolverTable->setCurrentCell(row, 1);
    });
    graphicalLayout->addWidget(linearGroup);

    auto* relaxationGroup = new QGroupBox(QStringLiteral("relaxationFactors — all field/equation entries"), graphicalPage);
    auto* relaxationLayout = new QVBoxLayout(relaxationGroup);
    auto* relaxationNote = new QLabel(QStringLiteral("All entries under relaxationFactors / fields and relaxationFactors / equations are shown, including regular-expression groups."), relaxationGroup);
    relaxationNote->setWordWrap(true);
    relaxationLayout->addWidget(relaxationNote);
    m_relaxationTable = new QTableWidget(relaxationGroup);
    m_relaxationTable->setObjectName(QStringLiteral("fvSolutionRelaxationFactorsTable"));
    m_relaxationTable->setColumnCount(3);
    m_relaxationTable->setHorizontalHeaderLabels({QStringLiteral("Sub-dictionary"), QStringLiteral("Field / regex"), QStringLiteral("factor")});
    m_relaxationTable->horizontalHeader()->setSectionResizeMode(QHeaderView::ResizeToContents);
    m_relaxationTable->setMaximumHeight(190);
    m_relaxationTable->setMinimumHeight(90);
    const QRegularExpression relaxationEntry(QStringLiteral("(?:^|\\n)\\s*(\"[^\"\\n]+\"|[A-Za-z0-9_.*|()$-]+)\\s+([^;{}]+);"));
    const auto appendRelaxationEntries = [this, &relaxationEntry](const QString& subDictionary, const QString& body) {
        auto matches = relaxationEntry.globalMatch(body);
        while (matches.hasNext()) {
            const auto match = matches.next();
            const int row = m_relaxationTable->rowCount();
            m_relaxationTable->insertRow(row);
            auto* typeItem = new QTableWidgetItem(subDictionary);
            m_relaxationTable->setItem(row, 0, typeItem);
            auto* keyItem = new QTableWidgetItem(match.captured(1).trimmed());
            m_relaxationTable->setItem(row, 1, keyItem);
            m_relaxationTable->setItem(row, 2, new QTableWidgetItem(match.captured(2).trimmed()));
        }
    };
    appendRelaxationEntries(QStringLiteral("fields"), fieldRelaxationBlock);
    appendRelaxationEntries(QStringLiteral("equations"), equationRelaxationBlock);
    relaxationLayout->addWidget(m_relaxationTable);
    auto* addRelaxationEntry = new QPushButton(QStringLiteral("Add relaxation factor"), relaxationGroup);
    addRelaxationEntry->setObjectName(QStringLiteral("addRelaxationFactorButton"));
    relaxationLayout->addWidget(addRelaxationEntry);
    connect(addRelaxationEntry, &QPushButton::clicked, this, [this]() {
        bool accepted = false;
        const QString groupName = QInputDialog::getItem(this, QStringLiteral("Add relaxation factor"),
            QStringLiteral("relaxationFactors sub-dictionary"), {QStringLiteral("fields"), QStringLiteral("equations")}, 0, false, &accepted);
        if (!accepted) return;
        const QString fieldName = QInputDialog::getText(this, QStringLiteral("Add relaxation factor"),
            QStringLiteral("Field or equation key (for example p, U, k, epsilon)"), QLineEdit::Normal, QString(), &accepted).trimmed();
        if (!accepted || fieldName.isEmpty()) return;
        const QString factor = QInputDialog::getText(this, QStringLiteral("Add relaxation factor"),
            QStringLiteral("Relaxation factor (finite positive number)"), QLineEdit::Normal, QStringLiteral("0.7"), &accepted).trimmed();
        if (!accepted) return;
        bool ok = false; const double numeric = factor.toDouble(&ok);
        if (!ok || !std::isfinite(numeric) || numeric <= 0.0) {
            QMessageBox::warning(this, QStringLiteral("Invalid relaxation factor"), QStringLiteral("Enter a finite positive numeric factor."));
            return;
        }
        const int row = m_relaxationTable->rowCount();
        m_relaxationTable->insertRow(row);
        m_relaxationTable->setItem(row, 0, new QTableWidgetItem(groupName));
        m_relaxationTable->setItem(row, 1, new QTableWidgetItem(fieldName));
        m_relaxationTable->setItem(row, 2, new QTableWidgetItem(factor));
    });
    graphicalLayout->addWidget(relaxationGroup);

    auto* note = new QLabel(QStringLiteral("This tab changes only the active %1 block, lists every existing field entry under solvers, and exposes common linear-solver/GAMG controls per field. Advanced mode edits the complete fvSolution, including all other solver-specific options and custom nested dictionaries. Use the fvSchemes task to edit fvSchemes; this editor changes fvSolution only.").arg(algorithm), graphicalPage);
    note->setWordWrap(true);
    graphicalLayout->addWidget(note);
    graphicalLayout->addStretch(1);
    graphicalScroll->setWidget(graphicalPage);
    tabs->addTab(graphicalScroll, QStringLiteral("Graphical controls"));

    auto* nativePage = new QWidget(tabs);
    auto* nativeLayout = new QVBoxLayout(nativePage);
    auto* nativeNote = new QLabel(QStringLiteral("Native OpenFOAM dictionary mode. Edit the complete system/fvSolution. If this text is changed, it becomes authoritative when saved; unknown keys, nested dictionaries and custom solver settings are retained exactly as entered."), nativePage);
    nativeNote->setWordWrap(true);
    nativeLayout->addWidget(nativeNote);
    m_nativeEditor = new QPlainTextEdit(m_originalContents, nativePage);
    m_nativeEditor->setObjectName(QStringLiteral("fvSolutionNativeEditor"));
    m_nativeEditor->setLineWrapMode(QPlainTextEdit::NoWrap);
    nativeLayout->addWidget(m_nativeEditor, 1);
    tabs->addTab(nativePage, QStringLiteral("Native Dictionary"));
    root->addWidget(tabs, 1);
    auto* buttons = new QDialogButtonBox(QDialogButtonBox::Save | QDialogButtonBox::Cancel, this);
    auto* applyButton = buttons->addButton(QStringLiteral("Apply"), QDialogButtonBox::ApplyRole);
    connect(buttons->button(QDialogButtonBox::Save), &QPushButton::clicked, this,
            [this]() { if (saveChanges()) accept(); });
    connect(applyButton, &QPushButton::clicked, this, [this]() { (void)saveChanges(); });
    connect(buttons, &QDialogButtonBox::rejected, this, &QDialog::reject);
    root->addWidget(buttons);
}

bool SolutionControlsDialog::saveChanges()
{
    QFile file(pathToQString(m_fvSolutionPath));
    if (!file.open(QIODevice::ReadOnly | QIODevice::Text)) {
        QMessageBox::critical(this, QStringLiteral("Cannot read fvSolution"), file.errorString());
        return false;
    }
    QString contents = QString::fromUtf8(file.readAll());
    file.close();
    if (m_nativeEditor != nullptr && m_nativeEditor->toPlainText() != m_originalContents) {
        contents = m_nativeEditor->toPlainText();
        int depth = 0;
        bool quoted = false;
        bool lineComment = false;
        bool blockComment = false;
        for (qsizetype i = 0; i < contents.size(); ++i) {
            const QChar c = contents.at(i);
            const QChar next = i + 1 < contents.size() ? contents.at(i + 1) : QChar();
            if (lineComment) { if (c == QLatin1Char('\n')) lineComment = false; continue; }
            if (blockComment) { if (c == QLatin1Char('*') && next == QLatin1Char('/')) { blockComment = false; ++i; } continue; }
            if (quoted) { if (c == QLatin1Char('"') && (i == 0 || contents.at(i - 1) != QLatin1Char('\\'))) quoted = false; continue; }
            if (c == QLatin1Char('/') && next == QLatin1Char('/')) { lineComment = true; ++i; continue; }
            if (c == QLatin1Char('/') && next == QLatin1Char('*')) { blockComment = true; ++i; continue; }
            if (c == QLatin1Char('"')) quoted = true;
            else if (c == QLatin1Char('{')) ++depth;
            else if (c == QLatin1Char('}')) --depth;
            if (depth < 0) break;
        }
        if (depth != 0 || quoted || blockComment) {
            QMessageBox::critical(this, QStringLiteral("Invalid fvSolution"), QStringLiteral("The native dictionary has unbalanced braces, quotes or comments. The original file was not changed."));
            return false;
        }
    } else {
    const QString block = m_algorithmName;
    const QString existingAlgorithmBlock = extractBlock(contents, block);
    bool ok = setScalarAtPath(contents, {block}, 0, QStringLiteral("nNonOrthogonalCorrectors"), QString::number(m_nonOrthogonalCorrectors->value()));
    if (ok && m_hasPressureReference && m_pressureReferenceCell != nullptr && m_pressureReferenceValue != nullptr) {
        ok = setScalarAtPath(contents, {block}, 0, QStringLiteral("pRefCell"), QString::number(m_pressureReferenceCell->value()))
            && setScalarAtPath(contents, {block}, 0, QStringLiteral("pRefValue"), QString::number(m_pressureReferenceValue->value(), 'g', 12));
    }
    if (!ok) {
        QMessageBox::critical(this, QStringLiteral("Invalid fvSolution"), QStringLiteral("The active %1 block could not be updated. The original file was not changed.").arg(block));
        return false;
    }
    if (m_residualControlEditor != nullptr
        && m_residualControlEditor->toPlainText().trimmed()
            != extractBlock(existingAlgorithmBlock, QStringLiteral("residualControl")).trimmed()) {
        const QString residualText = m_residualControlEditor->toPlainText();
        if (!hasBalancedDictionaryBraces(QStringLiteral("residualControl\n{\n%1\n}\n").arg(residualText))) {
            QMessageBox::critical(this, QStringLiteral("Invalid residualControl"),
                QStringLiteral("The residualControl entries have unbalanced braces, quotes or comments. The original dictionary was not changed."));
            return false;
        }
        if (!replaceNamedBlockAtPath(contents, {block}, 0, QStringLiteral("residualControl"), residualText)) {
            QMessageBox::critical(this, QStringLiteral("Invalid residualControl"),
                QStringLiteral("Could not update residualControl inside %1. The original dictionary was not changed.").arg(block));
            return false;
        }
    }
    if (m_transient) {
        if (!setScalarAtPath(contents, {block}, 0, QStringLiteral("nCorrectors"), QString::number(m_correctors->value()))) {
            QMessageBox::critical(this, QStringLiteral("Invalid transient algorithm block"), QStringLiteral("Could not update nCorrectors; the original file was not changed."));
            return false;
        }
        if (m_algorithmName == QStringLiteral("PIMPLE")
            && !setScalarAtPath(contents, {block}, 0, QStringLiteral("nOuterCorrectors"), QString::number(m_outerCorrectors->value()))) {
            QMessageBox::critical(this, QStringLiteral("Invalid PIMPLE block"), QStringLiteral("Could not update nOuterCorrectors; the original file was not changed."));
            return false;
        }
        if (m_momentumPredictor != nullptr
            && !setScalarAtPath(contents, {block}, 0, QStringLiteral("momentumPredictor"), m_momentumPredictor->isChecked() ? QStringLiteral("yes") : QStringLiteral("no"))) {
            QMessageBox::critical(this, QStringLiteral("Invalid algorithm block"), QStringLiteral("Could not update momentumPredictor; the original file was not changed."));
            return false;
        }
    }
    if (m_fieldSolverTable != nullptr) {
        const QStringList solverKeys = {
            QStringLiteral("solver"), QStringLiteral("tolerance"), QStringLiteral("relTol"),
            QStringLiteral("maxIter"), QStringLiteral("preconditioner"), QStringLiteral("smoother"),
            QStringLiteral("nSweeps"), QStringLiteral("agglomerator"), QStringLiteral("cacheAgglomeration"),
            QStringLiteral("nCellsInCoarsestLevel"), QStringLiteral("mergeLevels"),
            QStringLiteral("nPreSweeps"), QStringLiteral("nPostSweeps"), QStringLiteral("nFinestSweeps"),
            QStringLiteral("maxPreSweeps"), QStringLiteral("maxPostSweeps"),
            QStringLiteral("directSolveCoarsest"), QStringLiteral("preSweepsLevelMultiplier"),
            QStringLiteral("postSweepsLevelMultiplier"), QStringLiteral("interpolateCorrection"),
            QStringLiteral("scaleCorrection")
        };
        for (int row = 0; row < m_fieldSolverTable->rowCount(); ++row) {
            const auto* nameItem = m_fieldSolverTable->item(row, 0);
            if (nameItem == nullptr || nameItem->text().trimmed().isEmpty()) continue;
            const QString fieldName = nameItem->text().trimmed();
            static const QRegularExpression safeFieldKey(QStringLiteral(R"re(^\"?[A-Za-z0-9_.*|()$-]+\"?$)re"));
            if (!safeFieldKey.match(fieldName).hasMatch()) {
                QMessageBox::critical(this, QStringLiteral("Invalid solver field key"),
                    QStringLiteral("'%1' is not a valid field/regex key for the structured editor. Use Native Dictionary mode for advanced syntax.").arg(fieldName));
                return false;
            }
            if (extractBlock(extractBlock(contents, QStringLiteral("solvers")), fieldName).isEmpty()) {
                if (!insertNamedBlockAtPath(contents, {QStringLiteral("solvers")}, 0, fieldName,
                    QStringLiteral("        // Select a valid Foundation 14 linear solver\n        solver          GAMG;\n        tolerance       1e-8;\n        relTol          0.05;"))) {
                    QMessageBox::critical(this, QStringLiteral("Cannot add solver entry"),
                        QStringLiteral("Could not create '%1' inside the solvers dictionary.").arg(fieldName));
                    return false;
                }
            }
            const QString solverBody = extractBlock(extractBlock(contents, QStringLiteral("solvers")), fieldName);
            const bool inheritsSolver = QRegularExpression(QStringLiteral("(?:^|\\n)\\s*\\$[A-Za-z0-9_]+\\s*;")).match(solverBody).hasMatch();
            const auto cellText = [this, row](int column) {
                const auto* item = m_fieldSolverTable->item(row, column);
                return item == nullptr ? QString() : item->text().trimmed();
            };
            if (!inheritsSolver) {
                const QString solverType = cellText(1);
                const QString toleranceText = cellText(2);
                const QString relativeToleranceText = cellText(3);
                bool toleranceOk = false, relativeToleranceOk = false;
                const double tolerance = toleranceText.toDouble(&toleranceOk);
                const double relativeTolerance = relativeToleranceText.toDouble(&relativeToleranceOk);
                if (solverType.isEmpty() || !toleranceOk || !relativeToleranceOk
                    || !std::isfinite(tolerance) || tolerance < 0.0
                    || !std::isfinite(relativeTolerance) || relativeTolerance < 0.0) {
                    QMessageBox::critical(this, QStringLiteral("Incomplete linear solver"),
                        QStringLiteral("Each explicit solvers/%1 dictionary must define solver, non-negative tolerance and non-negative relTol. Inherited Final entries may use a valid $field; reference.").arg(fieldName));
                    return false;
                }
            }
            const QString maxIterText = cellText(4);
            if (!maxIterText.isEmpty()) {
                bool maxIterOk = false;
                const int maxIter = maxIterText.toInt(&maxIterOk);
                if (!maxIterOk || maxIter < 1) {
                    QMessageBox::critical(this, QStringLiteral("Invalid maxIter"),
                        QStringLiteral("solvers/%1 maxIter must be a positive integer.").arg(fieldName));
                    return false;
                }
            }
            for (int column = 1; column < m_fieldSolverTable->columnCount(); ++column) {
                const auto* item = m_fieldSolverTable->item(row, column);
                if (item == nullptr || item->text().trimmed().isEmpty()) continue;
                if (!setScalarAtPath(contents, {QStringLiteral("solvers"), fieldName}, 0, solverKeys.at(column - 1), item->text().trimmed())) {
                    QMessageBox::critical(this, QStringLiteral("Invalid fvSolution entries"),
                        QStringLiteral("Could not update %1 / %2. The original dictionary was not changed.")
                            .arg(fieldName, solverKeys.at(column - 1)));
                    return false;
                }
            }
        }
    }
    if (m_relaxationTable != nullptr) {
        for (int row = 0; row < m_relaxationTable->rowCount(); ++row) {
            const auto* groupItem = m_relaxationTable->item(row, 0);
            const auto* keyItem = m_relaxationTable->item(row, 1);
            const auto* valueItem = m_relaxationTable->item(row, 2);
            if (groupItem == nullptr || keyItem == nullptr || valueItem == nullptr) continue;
            const QString groupName = groupItem->text().trimmed();
            const QString fieldName = keyItem->text().trimmed();
            const QString factor = valueItem->text().trimmed();
            if (factor.isEmpty()) continue;
            bool factorOk = false;
            const double numericFactor = factor.toDouble(&factorOk);
            if (!factorOk || !std::isfinite(numericFactor) || numericFactor <= 0.0) {
                QMessageBox::critical(this, QStringLiteral("Invalid relaxation factor"),
                    QStringLiteral("%1 / %2 must be a finite positive numeric factor. Use Native Dictionary for a custom Foundation 14 expression.")
                        .arg(groupName, fieldName));
                return false;
            }
            if (groupName != QStringLiteral("fields") && groupName != QStringLiteral("equations")) {
                QMessageBox::critical(this, QStringLiteral("Invalid relaxationFactors group"), QStringLiteral("Only fields and equations are supported in this structured editor."));
                return false;
            }
            if (extractBlock(extractBlock(contents, QStringLiteral("relaxationFactors")), groupName).isEmpty()) {
                if (!insertNamedBlockAtPath(contents, {QStringLiteral("relaxationFactors")}, 0, groupName, QString())) {
                    QMessageBox::critical(this, QStringLiteral("Invalid relaxationFactors"), QStringLiteral("Could not create the %1 sub-dictionary.").arg(groupName));
                    return false;
                }
            }
            if (!setScalarAtPath(contents, {QStringLiteral("relaxationFactors"), groupName}, 0, fieldName, factor)) {
                QMessageBox::critical(this, QStringLiteral("Invalid fvSolution entries"),
                    QStringLiteral("Could not update relaxationFactors / %1 / %2. The original file was not changed.")
                        .arg(groupName, fieldName));
                return false;
            }
        }
    }
    }

    const QString backupDirectory = pathToQString(m_caseDirectory / ".cfdworkbench" / "backups");
    if (!QDir().mkpath(backupDirectory)) {
        QMessageBox::critical(this, QStringLiteral("Backup Failed"), QStringLiteral("Could not create the fvSolution backup directory."));
        return false;
    }
    const QString stamp = QDateTime::currentDateTimeUtc().toString(QStringLiteral("yyyyMMdd'T'HHmmsszzz'Z'"));
    const QString backupPath = QDir(backupDirectory).filePath(QStringLiteral("fvSolution-%1.bak").arg(stamp));
    QFile::remove(backupPath);
    if (!QFile::copy(pathToQString(m_fvSolutionPath), backupPath)) {
        QMessageBox::critical(this, QStringLiteral("Backup Failed"), QStringLiteral("Could not create a backup of system/fvSolution. No changes were written."));
        return false;
    }
    QSaveFile output(pathToQString(m_fvSolutionPath));
    if (!output.open(QIODevice::WriteOnly | QIODevice::Text)
        || output.write(contents.toUtf8()) < 0 || !output.commit()) {
        QMessageBox::critical(this, QStringLiteral("Save Failed"), output.errorString());
        return false;
    }
    m_originalContents = contents;
    if (m_nativeEditor != nullptr) m_nativeEditor->setPlainText(contents);
    return true;
}
