#include "ui/preferences_dialog.h"

#include <QCheckBox>
#include <QComboBox>
#include <QDialogButtonBox>
#include <QFormLayout>
#include <QLabel>
#include <QVBoxLayout>

PreferencesDialog::PreferencesDialog(bool restoreLayoutOnStartup,
                                     const QString& theme,
                                     QWidget* parent)
    : QDialog(parent)
{
    setObjectName(QStringLiteral("preferencesDialog"));
    setWindowTitle(QStringLiteral("CFD Workbench Preferences"));
    setMinimumWidth(380);

    auto* layout = new QVBoxLayout(this);
    auto* intro = new QLabel(
        QStringLiteral("Configure the desktop interface. Simulation and solver preferences will be added in later phases."),
        this);
    intro->setWordWrap(true);

    auto* form = new QFormLayout();
    m_theme = new QComboBox(this);
    m_theme->setObjectName(QStringLiteral("themeSelector"));
    m_theme->addItem(QStringLiteral("System default"), QStringLiteral("system"));
    m_theme->addItem(QStringLiteral("Light"), QStringLiteral("light"));
    m_theme->addItem(QStringLiteral("Dark"), QStringLiteral("dark"));
    const int themeIndex = m_theme->findData(theme);
    m_theme->setCurrentIndex(themeIndex >= 0 ? themeIndex : 0);

    m_restoreLayout = new QCheckBox(QStringLiteral("Restore window layout on startup"), this);
    m_restoreLayout->setObjectName(QStringLiteral("restoreLayoutCheckBox"));
    m_restoreLayout->setChecked(restoreLayoutOnStartup);

    form->addRow(QStringLiteral("Interface theme:"), m_theme);

    auto* buttons = new QDialogButtonBox(QDialogButtonBox::Ok | QDialogButtonBox::Cancel, this);
    buttons->setObjectName(QStringLiteral("preferencesButtons"));
    connect(buttons, &QDialogButtonBox::accepted, this, &QDialog::accept);
    connect(buttons, &QDialogButtonBox::rejected, this, &QDialog::reject);

    layout->addWidget(intro);
    layout->addSpacing(8);
    layout->addLayout(form);
    layout->addWidget(m_restoreLayout);
    layout->addStretch(1);
    layout->addWidget(buttons);
}

bool PreferencesDialog::restoreLayoutOnStartup() const
{
    return m_restoreLayout->isChecked();
}

QString PreferencesDialog::selectedTheme() const
{
    return m_theme->currentData().toString();
}
