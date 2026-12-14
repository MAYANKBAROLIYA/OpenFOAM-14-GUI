#include "ui/project_dialog.h"

#include <QDialogButtonBox>
#include <QFileDialog>
#include <QFormLayout>
#include <QHBoxLayout>
#include <QLabel>
#include <QLineEdit>
#include <QPlainTextEdit>
#include <QPushButton>
#include <QVBoxLayout>

ProjectDialog::ProjectDialog(const QString& defaultParentDirectory, QWidget* parent)
    : QDialog(parent)
{
    buildUi(true, QStringLiteral("Untitled CFD Project"), QString(), defaultParentDirectory);
}

ProjectDialog::ProjectDialog(const QString& projectName,
                             const QString& description,
                             QWidget* parent)
    : QDialog(parent)
{
    buildUi(false, projectName, description, QString());
}

void ProjectDialog::buildUi(bool createMode,
                            const QString& projectName,
                            const QString& description,
                            const QString& parentDirectory)
{
    setObjectName(createMode ? QStringLiteral("createProjectDialog")
                             : QStringLiteral("projectPropertiesDialog"));
    setWindowTitle(createMode ? QStringLiteral("Create CFD Project")
                              : QStringLiteral("Project Properties"));
    setMinimumWidth(500);

    auto* layout = new QVBoxLayout(this);
    auto* intro = new QLabel(createMode
        ? QStringLiteral("Create a project folder with the standard geometry, mesh, case, results, logs and autosave structure.")
        : QStringLiteral("Edit the project metadata. The project directory and existing simulation files will not be moved."), this);
    intro->setWordWrap(true);

    auto* form = new QFormLayout();
    m_name = new QLineEdit(projectName, this);
    m_name->setObjectName(QStringLiteral("projectNameEdit"));
    m_name->setMaxLength(100);
    form->addRow(QStringLiteral("Project name:"), m_name);

    if (createMode) {
        auto* locationRow = new QWidget(this);
        auto* locationLayout = new QHBoxLayout(locationRow);
        locationLayout->setContentsMargins(0, 0, 0, 0);
        m_parentDirectory = new QLineEdit(parentDirectory, locationRow);
        m_parentDirectory->setObjectName(QStringLiteral("projectParentDirectoryEdit"));
        auto* browse = new QPushButton(QStringLiteral("Browse..."), locationRow);
        browse->setObjectName(QStringLiteral("browseProjectParentButton"));
        connect(browse, &QPushButton::clicked, this, [this]() { browseForParentDirectory(); });
        locationLayout->addWidget(m_parentDirectory, 1);
        locationLayout->addWidget(browse);
        form->addRow(QStringLiteral("Create under:"), locationRow);
    }

    m_description = new QPlainTextEdit(description, this);
    m_description->setObjectName(QStringLiteral("projectDescriptionEdit"));
    m_description->setPlaceholderText(QStringLiteral("Optional project description"));
    m_description->setMaximumBlockCount(100);
    m_description->setMinimumHeight(100);
    form->addRow(QStringLiteral("Description:"), m_description);

    auto* buttons = new QDialogButtonBox(QDialogButtonBox::Ok | QDialogButtonBox::Cancel, this);
    buttons->setObjectName(QStringLiteral("projectDialogButtons"));
    buttons->button(QDialogButtonBox::Ok)->setText(createMode ? QStringLiteral("Create")
                                                             : QStringLiteral("Apply"));
    connect(buttons, &QDialogButtonBox::accepted, this, &QDialog::accept);
    connect(buttons, &QDialogButtonBox::rejected, this, &QDialog::reject);

    layout->addWidget(intro);
    layout->addSpacing(8);
    layout->addLayout(form);
    layout->addStretch(1);
    layout->addWidget(buttons);

    if (createMode) {
        m_name->selectAll();
    }
}

QString ProjectDialog::projectName() const
{
    return m_name->text().trimmed();
}

QString ProjectDialog::description() const
{
    return m_description->toPlainText();
}

QString ProjectDialog::parentDirectory() const
{
    return m_parentDirectory != nullptr ? m_parentDirectory->text().trimmed() : QString();
}

void ProjectDialog::browseForParentDirectory()
{
    const QString selected = QFileDialog::getExistingDirectory(
        this, QStringLiteral("Choose Parent Directory"), m_parentDirectory->text());
    if (!selected.isEmpty()) {
        m_parentDirectory->setText(selected);
    }
}
