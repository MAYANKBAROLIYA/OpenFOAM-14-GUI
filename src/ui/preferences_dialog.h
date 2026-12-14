#pragma once

#include <QDialog>
#include <QString>

class QCheckBox;
class QComboBox;

class PreferencesDialog final : public QDialog {
public:
    explicit PreferencesDialog(bool restoreLayoutOnStartup,
                               const QString& theme,
                               QWidget* parent = nullptr);

    bool restoreLayoutOnStartup() const;
    QString selectedTheme() const;

private:
    QCheckBox* m_restoreLayout = nullptr;
    QComboBox* m_theme = nullptr;
};
