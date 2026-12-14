#pragma once

#include <QDialog>
#include <QString>

#include <filesystem>

class QPlainTextEdit;

// Native text editor for an individual OpenFOAM dictionary not yet covered by
// a dedicated structured editor. The editor writes only the selected file.
class OpenFoamDictionaryDialog final : public QDialog {
public:
    OpenFoamDictionaryDialog(const std::filesystem::path& caseDirectory,
                             const std::filesystem::path& relativeDictionaryPath,
                             QWidget* parent = nullptr);

private:
    bool saveChanges();
    bool validateDictionary(const QString& text, QString* error) const;

    std::filesystem::path m_caseDirectory;
    std::filesystem::path m_relativePath;
    std::filesystem::path m_dictionaryPath;
    QString m_originalContents;
    QPlainTextEdit* m_editor = nullptr;
};
