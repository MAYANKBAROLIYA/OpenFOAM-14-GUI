#include "ui/properties_panel.h"

#include <QAbstractItemView>
#include <QHeaderView>
#include <QLabel>
#include <QTableWidget>
#include <QTableWidgetItem>
#include <QPushButton>
#include <QVBoxLayout>

PropertiesPanel::PropertiesPanel(QWidget* parent)
    : QWidget(parent)
{
    setObjectName(QStringLiteral("propertiesPanel"));

    auto* layout = new QVBoxLayout(this);
    layout->setContentsMargins(10, 10, 10, 10);
    layout->setSpacing(8);

    m_titleLabel = new QLabel(QStringLiteral("CFD Project"), this);
    m_titleLabel->setObjectName(QStringLiteral("propertiesTitle"));
    m_titleLabel->setProperty("role", QStringLiteral("panelHeading"));

    m_descriptionLabel = new QLabel(
        QStringLiteral("Select an item in the simulation tree to inspect its properties."), this);
    m_descriptionLabel->setObjectName(QStringLiteral("propertiesDescription"));
    m_descriptionLabel->setWordWrap(true);

    auto* sectionLabel = new QLabel(QStringLiteral("DEFINITION"), this);
    sectionLabel->setObjectName(QStringLiteral("propertiesSectionLabel"));

    m_table = new QTableWidget(0, 2, this);
    m_table->setObjectName(QStringLiteral("propertiesTable"));
    m_table->setHorizontalHeaderLabels({QStringLiteral("Property"), QStringLiteral("Value")});
    m_table->horizontalHeader()->setSectionResizeMode(0, QHeaderView::ResizeToContents);
    m_table->horizontalHeader()->setSectionResizeMode(1, QHeaderView::Stretch);
    m_table->verticalHeader()->setVisible(false);
    m_table->setAlternatingRowColors(true);
    m_table->setEditTriggers(QAbstractItemView::NoEditTriggers);
    m_table->setSelectionMode(QAbstractItemView::NoSelection);
    m_table->setShowGrid(false);

    layout->addWidget(m_titleLabel);
    layout->addWidget(m_descriptionLabel);
    layout->addSpacing(8);
    layout->addWidget(sectionLabel);
    layout->addWidget(m_table, 1);

    m_primaryActionButton = new QPushButton(this);
    m_primaryActionButton->setObjectName(QStringLiteral("propertiesPrimaryAction"));
    m_primaryActionButton->setVisible(false);
    layout->addWidget(m_primaryActionButton);

    showSelection(QStringLiteral("CFD Project"),
                  QStringLiteral("Create or open a project, then select an object in the Simulation Tree. Use the action below or right-click an object to open its available workflow."),
                  {{QStringLiteral("Application"), QStringLiteral("CFD Workbench")},
                   {QStringLiteral("Project"), QStringLiteral("No project open")},
                   {QStringLiteral("Workspace"), QStringLiteral("Ready")}});
}

void PropertiesPanel::showSelection(const QString& title,
                                    const QString& description,
                                    const QList<QPair<QString, QString>>& properties)
{
    m_titleLabel->setText(title);
    m_descriptionLabel->setText(description);
    m_table->setRowCount(static_cast<int>(properties.size()));

    for (qsizetype row = 0; row < properties.size(); ++row) {
        auto* keyItem = new QTableWidgetItem(properties.at(row).first);
        auto* valueItem = new QTableWidgetItem(properties.at(row).second);
        keyItem->setForeground(palette().color(QPalette::Mid));
        m_table->setItem(static_cast<int>(row), 0, keyItem);
        m_table->setItem(static_cast<int>(row), 1, valueItem);
    }
}

void PropertiesPanel::setPrimaryAction(const QString& text, bool enabled, const QString& tooltip)
{
    if (m_primaryActionButton == nullptr) return;
    m_primaryActionButton->setText(text);
    m_primaryActionButton->setToolTip(tooltip);
    m_primaryActionButton->setEnabled(enabled);
    m_primaryActionButton->setVisible(!text.isEmpty());
}

QPushButton* PropertiesPanel::primaryActionButton() const noexcept
{
    return m_primaryActionButton;
}
