#pragma once

#include <QDialog>
#include <filesystem>

class QLineEdit;
class QTreeWidget;
class QTreeWidgetItem;

// Browses the complete case hierarchy so advanced users can edit existing
// native files and create additional dictionaries/directories without being
// limited to a hard-coded Simulation Tree list.
class OpenFoamCaseBrowserDialog final : public QDialog {
public:
    explicit OpenFoamCaseBrowserDialog(const std::filesystem::path& caseDirectory,
                                       QWidget* parent = nullptr,
                                       const QString& initialRelativeDirectory = {});

private:
    void refresh();
    void applyFilter(QTreeWidgetItem* item, const QString& filter) const;
    void editSelected();
    void createFile();
    void createDirectory();
    void openFile(const std::filesystem::path& relativePath);

    std::filesystem::path m_caseDirectory;
    QString m_initialRelativeDirectory;
    QTreeWidget* m_tree = nullptr;
    QLineEdit* m_filter = nullptr;
};
