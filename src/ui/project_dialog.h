#pragma once

#include <QDialog>
#include <QString>

class QLineEdit;
class QPlainTextEdit;

class ProjectDialog final : public QDialog {
public:
    explicit ProjectDialog(const QString& defaultParentDirectory,
                           QWidget* parent = nullptr);
    ProjectDialog(const QString& projectName,
                  const QString& description,
                  QWidget* parent = nullptr);

    [[nodiscard]] QString projectName() const;
    [[nodiscard]] QString description() const;
    [[nodiscard]] QString parentDirectory() const;

private:
    void buildUi(bool createMode, const QString& projectName,
                 const QString& description, const QString& parentDirectory);
    void browseForParentDirectory();

    QLineEdit* m_name = nullptr;
    QLineEdit* m_parentDirectory = nullptr;
    QPlainTextEdit* m_description = nullptr;
};
