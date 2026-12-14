#pragma once

#include <QDialog>
#include <QString>

#include <filesystem>

class QCheckBox;
class QComboBox;
class QLineEdit;
class QPlainTextEdit;
class QTabWidget;

// Foundation 14 controlDict editor. Structured controls cover the common
// incompressible workflow; native mode preserves access to all other entries.
class ControlDictDialog final : public QDialog {
public:
    explicit ControlDictDialog(const std::filesystem::path& caseDirectory,
                               QWidget* parent = nullptr);

private:
    bool saveChanges();
    void updateAdaptiveControls();
    void syncGraphicalToDictionary();
    void syncDictionaryToGraphical();

    std::filesystem::path m_caseDirectory;
    std::filesystem::path m_controlDictPath;
    QString m_originalContents;
    bool m_syncingDictionary = false;
    bool m_nativeEditPending = false;
    QTabWidget* m_tabs = nullptr;
    QComboBox* m_solver = nullptr;
    QComboBox* m_startFrom = nullptr;
    QLineEdit* m_startTime = nullptr;
    QLineEdit* m_beginTime = nullptr;
    QComboBox* m_stopAt = nullptr;
    QLineEdit* m_endTime = nullptr;
    QLineEdit* m_deltaT = nullptr;
    QCheckBox* m_adjustTimeStep = nullptr;
    QLineEdit* m_maxCo = nullptr;
    QLineEdit* m_maxDeltaT = nullptr;
    QComboBox* m_writeControl = nullptr;
    QLineEdit* m_writeInterval = nullptr;
    QLineEdit* m_purgeWrite = nullptr;
    QComboBox* m_writeFormat = nullptr;
    QLineEdit* m_writePrecision = nullptr;
    QCheckBox* m_writeCompression = nullptr;
    QComboBox* m_timeFormat = nullptr;
    QLineEdit* m_timePrecision = nullptr;
    QCheckBox* m_runTimeModifiable = nullptr;
    QPlainTextEdit* m_nativeEditor = nullptr;
};
