#ifndef MAINWINDOW_H
#define MAINWINDOW_H

#include "deepseekclient.h"
#include "docxhandler.h"
#include "sectionsettingsdialog.h"

#include <QHash>
#include <QMainWindow>
#include <QStringList>

class QCheckBox;
class QCloseEvent;
class QComboBox;
class QShowEvent;
class QLabel;
class QLineEdit;
class QPlainTextEdit;
class QProgressBar;
class QPushButton;
class QSpinBox;
class QSplitter;
class QTextEdit;

class MainWindow : public QMainWindow
{
    Q_OBJECT

public:
    explicit MainWindow(QWidget *parent = nullptr);

protected:
    void closeEvent(QCloseEvent *event) override;
    void showEvent(QShowEvent *event) override;

private slots:
    void onBrowseClicked();
    void openCurrentReport();
    void openFolder();
    void clearPath();
    void updatePathPlaceholder();
    void clearPrompt();
    void clearLog();
    void copyLog();
    void exportLog();
    void updateCharCount();
    void openSectionSettings();
    void reloadTemplateCombo();
    void onTemplateChanged(int index);
    void toggleDarkMode();
    void saveSettings();
    void loadSettings();
    void reloadFontCombo();
    void refreshPreview();
    void startProcessing();
    void appendLog(const QString &message, const QString &color = QStringLiteral("#334155"));
    void importPrompt();
    void exportPrompt();
    void toggleApiKeyVisible();
    void copyApiKey();
    void validateApiKeyInput();
    void updateApiStatusLabel();
    void testApiConnection();

private:
    QString currentPromptText() const;
    ReportFontStyle currentFontStyle() const;
    QStringList selectedSectionKeys() const;
    bool sectionWordRangeForKey(const QString &key, int &wordMin, int &wordMax) const;
    QStringList collectTargetFiles() const;
    bool validateInputs(QString &error) const;
    void processSingleFile(const QString &filePath, int fileIndex, int fileCount);
    QString resolvePromptForFile(const DocxReportInfo &info) const;
    void refreshAutoPromptFromCurrentFile();
    void updatePreviewForFile(const QString &filePath);
    void setProcessingEnabled(bool enabled);
    void updateSectionSummaryLabel();
    void initializeSectionSettings();
    QList<SectionSettingState> currentSectionStates() const;
    void applySectionStates(const QList<SectionSettingState> &states);

    QComboBox *m_modeCombo = nullptr;
    QLineEdit *m_filePathEdit;
    QLineEdit *m_classNameEdit;
    QLineEdit *m_studentIdEdit;
    QLineEdit *m_studentNameEdit;
    QCheckBox *m_writeStudentInfoCheck = nullptr;
    QLineEdit *m_apiUrlEdit;
    QLineEdit *m_apiKeyEdit;
    QLabel *m_apiKeyErrorLabel = nullptr;
    QLabel *m_apiStatusLabel = nullptr;
    QPushButton *m_toggleKeyButton = nullptr;
    QPushButton *m_copyKeyButton = nullptr;
    QPushButton *m_testApiButton = nullptr;
    QComboBox *m_templateCombo;
    QComboBox *m_fontCombo;
    QPlainTextEdit *m_promptEdit;
    QPlainTextEdit *m_notesEdit;
    QTextEdit *m_previewEdit;
    QLabel *m_previewMetaLabel = nullptr;
    QTextEdit *m_logEdit;
    QProgressBar *m_progressBar;
    QLabel *m_progressDetailLabel;
    QLabel *m_charCountLabel = nullptr;
    QLabel *m_sectionSummaryLabel = nullptr;
    QPushButton *m_sectionSettingsButton = nullptr;

    QHash<QString, bool> m_sectionChecked;
    QHash<QString, int> m_sectionWordMin;
    QHash<QString, int> m_sectionWordMax;
    QPushButton *m_startButton;
    QPushButton *m_browseButton = nullptr;
    QPushButton *m_openFolderButton = nullptr;
    QPushButton *m_clearPathButton = nullptr;
    QPushButton *m_openFileButton = nullptr;
    QPushButton *m_previewRefreshButton = nullptr;
    QPushButton *m_themeToggleButton;
    QSplitter *m_mainSplitter = nullptr;
    bool m_needsCenter = true;
    bool m_darkMode = false;
    bool m_batchAutoWrite = false;
    bool m_processing = false;
    bool m_loadingSettings = false;

    DeepSeekClient *m_aiClient;
};

#endif // MAINWINDOW_H
