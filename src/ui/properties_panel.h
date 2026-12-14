#pragma once

#include <QWidget>

class QPushButton;

#include <QList>
#include <QPair>
#include <QString>

class QLabel;
class QTableWidget;

class PropertiesPanel final : public QWidget {
public:
    explicit PropertiesPanel(QWidget* parent = nullptr);

    void showSelection(const QString& title,
                       const QString& description,
                       const QList<QPair<QString, QString>>& properties);
    void setPrimaryAction(const QString& text, bool enabled, const QString& tooltip = {});
    [[nodiscard]] QPushButton* primaryActionButton() const noexcept;

private:
    QLabel* m_titleLabel = nullptr;
    QLabel* m_descriptionLabel = nullptr;
    QTableWidget* m_table = nullptr;
    QPushButton* m_primaryActionButton = nullptr;
};
