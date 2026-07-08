#ifndef SECTIONSETTINGSDIALOG_H
#define SECTIONSETTINGSDIALOG_H

#include <QDialog>
#include <QList>
#include <QString>

struct SectionSettingState
{
    QString key;
    QString label;
    bool checked = true;
    int wordMin = 300;
    int wordMax = 400;
};

class SectionSettingsDialog : public QDialog
{
    Q_OBJECT

public:
    explicit SectionSettingsDialog(const QList<SectionSettingState> &states, QWidget *parent = nullptr);

    QList<SectionSettingState> states() const;

private slots:
    void applyWordPresetFromButton();
    void applyGlobalWordRangeToAll();
    void syncGlobalWordRangeFromRows();

private:
    void applyWordRangeToRows(int wordMin, int wordMax, bool checkedOnly);
    void validateWordRangeUI();

    struct RowWidgets
    {
        QString key;
        QString label;
        class QCheckBox *check = nullptr;
        class QSpinBox *minSpin = nullptr;
        class QSpinBox *maxSpin = nullptr;
    };

    QList<RowWidgets> m_rows;
    class QSpinBox *m_globalWordMinSpin = nullptr;
    class QSpinBox *m_globalWordMaxSpin = nullptr;
    class QLabel *m_wordCountErrorLabel = nullptr;
};

#endif // SECTIONSETTINGSDIALOG_H
