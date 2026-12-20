#include "mainwindow.h"

#include "appstyle.h"

#include <QApplication>
#include <QClipboard>
#include <QCloseEvent>
#include <QDir>
#include <QFileInfo>
#include <QGuiApplication>
#include <QScreen>
#include "prompttemplates.h"
#include "reportsections.h"
#include "sectionreviewdialog.h"
#include "sectionsettingsdialog.h"

#include <QCheckBox>
#include <QAbstractItemView>
#include <QComboBox>
#include <QDesktopServices>
#include <QFileDialog>
#include <QFontDatabase>
#include <QFrame>
#include <QHash>
#include <QFile>
#include <QGridLayout>
#include <algorithm>
#include <QHBoxLayout>
#include <QLabel>
#include <QLineEdit>
#include <QMessageBox>
#include <QPlainTextEdit>
#include <QProgressBar>
#include <QPushButton>
#include <QScrollArea>
#include <QSettings>
#include <QShowEvent>
#include <QSplitter>
#include <QTextEdit>
#include <QUrl>
#include <QVBoxLayout>

namespace {

struct FontPreset
{
    const char *family;
    int sizePt;
};

const FontPreset kFontPresets[] = {
    {"仿宋", 14},
    {"宋体", 12},
    {"微软雅黑", 12},
    {"楷体", 12},
    {"Times New Roman", 12},
};

QFrame *createConfigCard(QWidget *parent, const QString &title)
{
    auto *card = new QFrame(parent);
    card->setObjectName(QStringLiteral("configCard"));
    auto *layout = new QVBoxLayout(card);
    layout->setContentsMargins(10, 8, 10, 8);
    layout->setSpacing(6);

    auto *titleLabel = new QLabel(title, card);
    titleLabel->setObjectName(QStringLiteral("configCardTitle"));
    layout->addWidget(titleLabel);
    card->setProperty("cardLayout", QVariant::fromValue(static_cast<void *>(layout)));
    return card;
}

QVBoxLayout *cardLayout(QFrame *card)
{
    return static_cast<QVBoxLayout *>(card->property("cardLayout").value<void *>());
}

void setupExpandingEditor(QWidget *widget)
{
    widget->setSizePolicy(QSizePolicy::Expanding, QSizePolicy::Expanding);
    widget->setMinimumWidth(0);
    widget->setMinimumHeight(120);

    if (auto *plain = qobject_cast<QPlainTextEdit *>(widget)) {
        plain->setLineWrapMode(QPlainTextEdit::WidgetWidth);
        plain->setVerticalScrollBarPolicy(Qt::ScrollBarAsNeeded);
        plain->setHorizontalScrollBarPolicy(Qt::ScrollBarAsNeeded);
        plain->document()->setDocumentMargin(12);
    } else if (auto *rich = qobject_cast<QTextEdit *>(widget)) {
        rich->setVerticalScrollBarPolicy(Qt::ScrollBarAsNeeded);
        rich->setHorizontalScrollBarPolicy(Qt::ScrollBarAsNeeded);
        rich->document()->setDocumentMargin(8);
    }
}

void syncPromptEditInteraction(QPlainTextEdit *promptEdit, bool uiEnabled, bool autoTemplate)
{
    if (!promptEdit) {
        return;
    }

    promptEdit->setReadOnly(autoTemplate || !uiEnabled);
    promptEdit->setEnabled(uiEnabled || autoTemplate);
}

void centerWindowOnScreen(QWidget *window)
{
    if (!window) {
        return;
    }

    QScreen *screen = window->screen();
    if (!screen) {
        screen = QGuiApplication::primaryScreen();
    }
    if (!screen) {
        return;
    }

    const QRect available = screen->availableGeometry();
    const QRect frame = window->frameGeometry();
    window->move(available.center() - frame.center() + window->pos());
}

QWidget *createWorkColumn(QWidget *parent, QWidget *settingsCard, QWidget *workCard)
{
    auto *column = new QWidget(parent);
    column->setObjectName(QStringLiteral("workColumn"));
    auto *layout = new QVBoxLayout(column);
    layout->setContentsMargins(0, 0, 0, 0);
    layout->setSpacing(10);
    settingsCard->setSizePolicy(QSizePolicy::Preferred, QSizePolicy::Maximum);
    workCard->setSizePolicy(QSizePolicy::Expanding, QSizePolicy::Expanding);
    layout->addWidget(settingsCard, 0);
    layout->addWidget(workCard, 1);
    return column;
}

QWidget *createMiddleColumn(QWidget *parent, QWidget *settingsCard, QWidget *notesCard, QWidget *logPanel)
{
    auto *column = new QWidget(parent);
    column->setObjectName(QStringLiteral("workColumn"));
    auto *layout = new QVBoxLayout(column);
    layout->setContentsMargins(0, 0, 0, 0);
    layout->setSpacing(10);
    settingsCard->setSizePolicy(QSizePolicy::Preferred, QSizePolicy::Maximum);
    notesCard->setSizePolicy(QSizePolicy::Expanding, QSizePolicy::Expanding);
    logPanel->setSizePolicy(QSizePolicy::Expanding, QSizePolicy::Expanding);
    layout->addWidget(settingsCard, 0);
    layout->addWidget(notesCard, 1);
    layout->addWidget(logPanel, 1);
    return column;
}

void setupComboPopup(QComboBox *combo)
{
    combo->setMaxVisibleItems(8);
    combo->setMinimumWidth(0);
    combo->setSizePolicy(QSizePolicy::Ignored, QSizePolicy::Fixed);
    if (QAbstractItemView *view = combo->view()) {
        view->setObjectName(QStringLiteral("comboPopupList"));
    }
}

QLabel *createFieldLabel(const QString &text, QWidget *parent)
{
    auto *label = new QLabel(text, parent);
    label->setObjectName(QStringLiteral("fieldLabel"));
    return label;
}

QLineEdit *createConfigInput(QWidget *parent)
{
    auto *edit = new QLineEdit(parent);
    edit->setObjectName(QStringLiteral("configInput"));
    return edit;
}

QPushButton *createSmallButton(const QString &text, QWidget *parent)
{
    auto *button = new QPushButton(text, parent);
    button->setObjectName(QStringLiteral("smallButton"));
    button->setCursor(Qt::PointingHandCursor);
    return button;
}

QSettings createAppSettings()
{
    return QSettings(QStringLiteral("SCJDesign"), QStringLiteral("实验报告撰写助手"));
}

} // namespace

namespace {

DocxReportInfo enrichReportInfo(const DocxReportInfo &info)
{
    DocxReportInfo enriched = info;
    const ExperimentRequirements defaults = PromptTemplates::requirementsForExperiment(info.experimentName);
    if (enriched.experimentGoal.trimmed().isEmpty()) {
        enriched.experimentGoal = defaults.goal;
    }
    if (enriched.experimentEnvironment.trimmed().isEmpty()) {
        enriched.experimentEnvironment = defaults.environment;
    }
    if (enriched.experimentContent.trimmed().isEmpty()) {
        enriched.experimentContent = defaults.content;
    }
    return enriched;
}

} // namespace

MainWindow::MainWindow(QWidget *parent)
    : QMainWindow(parent)
    , m_aiClient(new DeepSeekClient(this))
{
    setWindowTitle(QStringLiteral("实验报告撰写助手"));
    resize(1480, 960);
    setMinimumSize(1120, 780);

    auto *central = new QWidget(this);
    central->setObjectName(QStringLiteral("centralWidget"));
    auto *root = new QVBoxLayout(central);
    root->setContentsMargins(12, 10, 12, 10);
    root->setSpacing(10);

    auto *header = new QFrame(central);
    header->setObjectName(QStringLiteral("headerCard"));
    header->setSizePolicy(QSizePolicy::Expanding, QSizePolicy::Fixed);
    header->setMaximumHeight(52);
    auto *headerGrid = new QGridLayout(header);
    headerGrid->setContentsMargins(10, 6, 10, 6);
    headerGrid->setHorizontalSpacing(8);
    headerGrid->setVerticalSpacing(0);
    m_themeToggleButton = new QPushButton(QStringLiteral("深色模式"), header);
    m_themeToggleButton->setObjectName(QStringLiteral("themeToggleButton"));
    m_themeToggleButton->setCursor(Qt::PointingHandCursor);
    auto *titleLabel = new QLabel(QStringLiteral("实验报告撰写助手"), header);
    titleLabel->setObjectName(QStringLiteral("titleLabel"));
    titleLabel->setAlignment(Qt::AlignCenter);
    auto *subtitleLabel = new QLabel(QStringLiteral("读取 docx 要求 · DeepSeek 生成正文 · 写入 Word"), header);
    subtitleLabel->setObjectName(QStringLiteral("subtitleLabel"));
    subtitleLabel->setAlignment(Qt::AlignCenter);
    auto *titleColumn = new QVBoxLayout();
    titleColumn->setSpacing(0);
    titleColumn->addWidget(titleLabel);
    titleColumn->addWidget(subtitleLabel);
    headerGrid->addLayout(titleColumn, 0, 1, 2, 1, Qt::AlignCenter);
    headerGrid->addWidget(m_themeToggleButton, 0, 2, 2, 1, Qt::AlignRight | Qt::AlignVCenter);
    headerGrid->setColumnStretch(0, 1);
    headerGrid->setColumnStretch(1, 0);
    headerGrid->setColumnStretch(2, 1);
    root->addWidget(header);

    auto *fileCard = createConfigCard(central, QStringLiteral("文件处理设置"));
    auto *fileLayout = cardLayout(fileCard);
    m_modeCombo = new QComboBox(fileCard);
    m_modeCombo->setObjectName(QStringLiteral("configInput"));
    m_modeCombo->addItem(QStringLiteral("批量文件夹"), QStringLiteral("folder"));
    m_modeCombo->addItem(QStringLiteral("单个文件"), QStringLiteral("file"));
    setupComboPopup(m_modeCombo);
    fileLayout->addWidget(createFieldLabel(QStringLiteral("处理模式"), fileCard));
    fileLayout->addWidget(m_modeCombo);
    m_filePathEdit = createConfigInput(fileCard);
    m_filePathEdit->setPlaceholderText(QStringLiteral("选择包含 docx 的文件夹"));
    fileLayout->addWidget(createFieldLabel(QStringLiteral("报告路径"), fileCard));
    fileLayout->addWidget(m_filePathEdit);
    auto *fileBtnRow = new QHBoxLayout();
    fileBtnRow->setSpacing(8);
    m_browseButton = createSmallButton(QStringLiteral("浏览"), fileCard);
    m_openFolderButton = createSmallButton(QStringLiteral("打开目录"), fileCard);
    m_clearPathButton = createSmallButton(QStringLiteral("清空路径"), fileCard);
    fileBtnRow->addWidget(m_browseButton);
    fileBtnRow->addWidget(m_openFolderButton);
    fileBtnRow->addWidget(m_clearPathButton);
    fileLayout->addLayout(fileBtnRow);
    m_classNameEdit = createConfigInput(fileCard);
    m_classNameEdit->setPlaceholderText(QStringLiteral("如：424软工3班"));
    m_studentIdEdit = createConfigInput(fileCard);
    m_studentIdEdit->setPlaceholderText(QStringLiteral("如：2024184127"));
    m_studentNameEdit = createConfigInput(fileCard);
    m_studentNameEdit->setPlaceholderText(QStringLiteral("如：张三"));
    m_writeStudentInfoCheck = new QCheckBox(QStringLiteral("写入班级 / 学号 / 姓名到报告"), fileCard);
    m_writeStudentInfoCheck->setObjectName(QStringLiteral("sectionCheck"));
    m_writeStudentInfoCheck->setChecked(true);
    auto *studentGrid = new QGridLayout();
    studentGrid->setHorizontalSpacing(8);
    studentGrid->setVerticalSpacing(2);
    studentGrid->addWidget(createFieldLabel(QStringLiteral("班级"), fileCard), 0, 0);
    studentGrid->addWidget(m_classNameEdit, 1, 0);
    studentGrid->addWidget(createFieldLabel(QStringLiteral("学号"), fileCard), 0, 1);
    studentGrid->addWidget(m_studentIdEdit, 1, 1);
    studentGrid->addWidget(createFieldLabel(QStringLiteral("姓名"), fileCard), 0, 2);
    studentGrid->addWidget(m_studentNameEdit, 1, 2);
    studentGrid->setColumnStretch(0, 1);
    studentGrid->setColumnStretch(1, 1);
    studentGrid->setColumnStretch(2, 1);
    fileLayout->addLayout(studentGrid);
    fileLayout->addWidget(m_writeStudentInfoCheck);

    auto *apiCard = createConfigCard(central, QStringLiteral("AI 接口鉴权设置"));
    auto *apiLayout = cardLayout(apiCard);
    m_apiUrlEdit = createConfigInput(apiCard);
    m_apiUrlEdit->setPlaceholderText(QStringLiteral("https://api.deepseek.com/chat/completions"));
    m_apiKeyEdit = createConfigInput(apiCard);
    m_apiKeyEdit->setEchoMode(QLineEdit::Password);
    m_apiKeyEdit->setPlaceholderText(QStringLiteral("sk- 开头，保存后下次自动加载"));
    m_apiKeyErrorLabel = new QLabel(apiCard);
    m_apiKeyErrorLabel->setObjectName(QStringLiteral("errorHint"));
    m_apiKeyErrorLabel->hide();
    m_apiStatusLabel = new QLabel(apiCard);
    m_apiStatusLabel->setObjectName(QStringLiteral("apiStatusLabel"));
    m_toggleKeyButton = createSmallButton(QStringLiteral("显示密钥"), apiCard);
    m_copyKeyButton = createSmallButton(QStringLiteral("复制密钥"), apiCard);
    m_testApiButton = createSmallButton(QStringLiteral("测试连接"), apiCard);
    auto *apiBtnRow = new QHBoxLayout();
    apiBtnRow->setSpacing(8);
    apiBtnRow->addWidget(m_toggleKeyButton);
    apiBtnRow->addWidget(m_copyKeyButton);
    apiBtnRow->addWidget(m_testApiButton);
    apiBtnRow->addStretch();
    apiLayout->addWidget(createFieldLabel(QStringLiteral("API 地址"), apiCard));
    apiLayout->addWidget(m_apiUrlEdit);
    apiLayout->addWidget(createFieldLabel(QStringLiteral("API Key"), apiCard));
    apiLayout->addWidget(m_apiKeyEdit);
    apiLayout->addWidget(m_apiKeyErrorLabel);
    apiLayout->addLayout(apiBtnRow);
    apiLayout->addWidget(m_apiStatusLabel);

    auto *rulesCard = createConfigCard(central, QStringLiteral("生成规则设置"));
    auto *rulesLayout = cardLayout(rulesCard);
    m_templateCombo = new QComboBox(rulesCard);
    m_templateCombo->setObjectName(QStringLiteral("configInput"));
    setupComboPopup(m_templateCombo);
    rulesLayout->addWidget(createFieldLabel(QStringLiteral("提示词模板"), rulesCard));
    rulesLayout->addWidget(m_templateCombo);
    auto *templateBtnRow = new QHBoxLayout();
    templateBtnRow->setSpacing(8);
    auto *importButton = createSmallButton(QStringLiteral("导入 txt"), rulesCard);
    auto *exportButton = createSmallButton(QStringLiteral("导出 txt"), rulesCard);
    templateBtnRow->addWidget(importButton);
    templateBtnRow->addWidget(exportButton);
    templateBtnRow->addStretch();
    rulesLayout->addLayout(templateBtnRow);

    m_sectionSummaryLabel = new QLabel(rulesCard);
    m_sectionSummaryLabel->setObjectName(QStringLiteral("fieldLabel"));
    m_sectionSummaryLabel->setWordWrap(true);
    m_sectionSettingsButton = createSmallButton(QStringLiteral("设置栏目…"), rulesCard);
    auto *sectionRow = new QHBoxLayout();
    sectionRow->setSpacing(8);
    sectionRow->addWidget(createFieldLabel(QStringLiteral("生成栏目"), rulesCard));
    sectionRow->addStretch();
    sectionRow->addWidget(m_sectionSettingsButton);
    rulesLayout->addLayout(sectionRow);
    rulesLayout->addWidget(m_sectionSummaryLabel);
    m_fontCombo = new QComboBox(rulesCard);
    m_fontCombo->setObjectName(QStringLiteral("configInput"));
    setupComboPopup(m_fontCombo);
    rulesLayout->addWidget(createFieldLabel(QStringLiteral("正文字体"), rulesCard));
    rulesLayout->addWidget(m_fontCombo);
    auto *fontHintLabel = new QLabel(QStringLiteral("写入 Word 正文，需已安装所选字体"), rulesCard);
    fontHintLabel->setObjectName(QStringLiteral("fieldLabel"));
    fontHintLabel->setWordWrap(true);
    rulesLayout->addWidget(fontHintLabel);

    auto *promptCard = new QFrame(central);
    promptCard->setObjectName(QStringLiteral("promptCard"));
    auto *promptLayout = new QVBoxLayout(promptCard);
    promptLayout->setContentsMargins(12, 10, 12, 10);
    promptLayout->setSpacing(8);
    auto *promptTitle = new QLabel(QStringLiteral("实验提示词"), promptCard);
    promptTitle->setObjectName(QStringLiteral("sectionTitle"));
    promptLayout->addWidget(promptTitle);
    auto *toolGrid = new QGridLayout();
    toolGrid->setHorizontalSpacing(8);
    toolGrid->setVerticalSpacing(8);
    auto *clearPromptBtn = createSmallButton(QStringLiteral("清空"), promptCard);
    auto *importPromptBtn = createSmallButton(QStringLiteral("导入 txt"), promptCard);
    auto *exportPromptBtn = createSmallButton(QStringLiteral("导出 txt"), promptCard);
    toolGrid->addWidget(clearPromptBtn, 0, 0);
    toolGrid->addWidget(importPromptBtn, 0, 1);
    toolGrid->addWidget(exportPromptBtn, 0, 2);
    m_charCountLabel = new QLabel(QStringLiteral("0 字"), promptCard);
    m_charCountLabel->setObjectName(QStringLiteral("charCountLabel"));
    m_charCountLabel->setAlignment(Qt::AlignRight | Qt::AlignVCenter);
    toolGrid->addWidget(m_charCountLabel, 0, 3);
    promptLayout->addLayout(toolGrid);
    m_promptEdit = new QPlainTextEdit(promptCard);
    m_promptEdit->setObjectName(QStringLiteral("promptEdit"));
    m_promptEdit->setPlaceholderText(QStringLiteral("切换上方模板自动填充，或在此编辑 AI 撰写核心提示词……"));
    setupExpandingEditor(m_promptEdit);
    promptLayout->addWidget(m_promptEdit, 1);

    auto *notesCard = new QFrame(central);
    notesCard->setObjectName(QStringLiteral("promptCard"));
    auto *notesLayout = new QVBoxLayout(notesCard);
    notesLayout->setContentsMargins(12, 10, 12, 10);
    notesLayout->setSpacing(8);
    auto *notesTitle = new QLabel(QStringLiteral("补充笔记（可选）"), notesCard);
    notesTitle->setObjectName(QStringLiteral("sectionTitle"));
    notesLayout->addWidget(notesTitle);
    m_notesEdit = new QPlainTextEdit(notesCard);
    m_notesEdit->setObjectName(QStringLiteral("promptEdit"));
    m_notesEdit->setPlaceholderText(QStringLiteral("实验数据、代码片段、运行结果等，AI 会参考这些内容"));
    setupExpandingEditor(m_notesEdit);
    notesLayout->addWidget(m_notesEdit, 1);

    auto *logPanel = new QFrame(central);
    logPanel->setObjectName(QStringLiteral("logPanel"));
    auto *logPanelLayout = new QVBoxLayout(logPanel);
    logPanelLayout->setContentsMargins(12, 10, 12, 10);
    logPanelLayout->setSpacing(8);
    auto *logTitle = new QLabel(QStringLiteral("进度与运行日志"), logPanel);
    logTitle->setObjectName(QStringLiteral("sectionTitle"));
    logPanelLayout->addWidget(logTitle);
    m_progressDetailLabel = new QLabel(QStringLiteral("等待开始..."), logPanel);
    m_progressDetailLabel->setObjectName(QStringLiteral("progressDetail"));
    m_progressDetailLabel->setFixedHeight(28);
    m_progressDetailLabel->setWordWrap(false);
    m_progressBar = new QProgressBar(logPanel);
    m_progressBar->setObjectName(QStringLiteral("progressBar"));
    m_progressBar->setRange(0, 100);
    m_progressBar->setValue(0);
    m_progressBar->setTextVisible(false);
    logPanelLayout->addWidget(m_progressDetailLabel);
    logPanelLayout->addWidget(m_progressBar);
    auto *logToolRow = new QHBoxLayout();
    logToolRow->addStretch();
    auto *clearLogBtn = createSmallButton(QStringLiteral("清空日志"), logPanel);
    auto *copyLogBtn = createSmallButton(QStringLiteral("复制日志"), logPanel);
    auto *exportLogBtn = createSmallButton(QStringLiteral("导出日志"), logPanel);
    logToolRow->addWidget(clearLogBtn);
    logToolRow->addWidget(copyLogBtn);
    logToolRow->addWidget(exportLogBtn);
    logPanelLayout->addLayout(logToolRow);
    m_logEdit = new QTextEdit(logPanel);
    m_logEdit->setObjectName(QStringLiteral("logEdit"));
    m_logEdit->setReadOnly(true);
    m_logEdit->setTextInteractionFlags(Qt::TextSelectableByMouse | Qt::TextSelectableByKeyboard);
    setupExpandingEditor(m_logEdit);
    logPanelLayout->addWidget(m_logEdit, 1);

    auto *previewCard = new QFrame(central);
    previewCard->setObjectName(QStringLiteral("previewCard"));
    auto *previewLayout = new QVBoxLayout(previewCard);
    previewLayout->setContentsMargins(12, 10, 12, 10);
    previewLayout->setSpacing(8);
    auto *previewTitle = new QLabel(QStringLiteral("文件预览"), previewCard);
    previewTitle->setObjectName(QStringLiteral("sectionTitle"));
    auto *previewHeaderRow = new QHBoxLayout();
    previewHeaderRow->setSpacing(8);
    m_previewRefreshButton = createSmallButton(QStringLiteral("刷新"), previewCard);
    m_openFileButton = createSmallButton(QStringLiteral("打开"), previewCard);
    m_openFileButton->setToolTip(QStringLiteral("用 Word 等默认程序打开当前实验报告"));
    previewHeaderRow->addWidget(previewTitle);
    previewHeaderRow->addStretch();
    previewHeaderRow->addWidget(m_previewRefreshButton);
    previewHeaderRow->addWidget(m_openFileButton);
    previewLayout->addLayout(previewHeaderRow);
    m_previewMetaLabel = new QLabel(QStringLiteral("请选择报告路径后预览"), previewCard);
    m_previewMetaLabel->setObjectName(QStringLiteral("previewMeta"));
    m_previewMetaLabel->setWordWrap(true);
    previewLayout->addWidget(m_previewMetaLabel);
    m_previewEdit = new QTextEdit(previewCard);
    m_previewEdit->setObjectName(QStringLiteral("previewEdit"));
    m_previewEdit->setReadOnly(true);
    m_previewEdit->setPlaceholderText(QStringLiteral("此处显示 docx 正文，点击「刷新」更新"));
    setupExpandingEditor(m_previewEdit);
    previewLayout->addWidget(m_previewEdit, 1);

    m_mainSplitter = new QSplitter(Qt::Horizontal, central);
    m_mainSplitter->setObjectName(QStringLiteral("mainSplitter"));
    m_mainSplitter->setChildrenCollapsible(false);
    m_mainSplitter->setHandleWidth(6);
    m_mainSplitter->addWidget(createWorkColumn(central, fileCard, promptCard));
    m_mainSplitter->addWidget(createMiddleColumn(central, apiCard, notesCard, logPanel));
    m_mainSplitter->addWidget(createWorkColumn(central, rulesCard, previewCard));
    m_mainSplitter->setStretchFactor(0, 5);
    m_mainSplitter->setStretchFactor(1, 3);
    m_mainSplitter->setStretchFactor(2, 5);
    m_mainSplitter->setSizes({540, 320, 540});
    root->addWidget(m_mainSplitter, 1);

    auto *startRow = new QHBoxLayout();
    startRow->addStretch();
    m_startButton = new QPushButton(QStringLiteral("开始 AI 撰写"), central);
    m_startButton->setObjectName(QStringLiteral("primaryButton"));
    m_startButton->setCursor(Qt::PointingHandCursor);
    m_startButton->setFixedWidth(220);
    startRow->addWidget(m_startButton);
    startRow->addStretch();
    root->addLayout(startRow);

    setCentralWidget(central);

    connect(m_modeCombo, QOverload<int>::of(&QComboBox::currentIndexChanged), this, &MainWindow::updatePathPlaceholder);
    connect(m_modeCombo, QOverload<int>::of(&QComboBox::currentIndexChanged), this, &MainWindow::saveSettings);
    connect(m_browseButton, &QPushButton::clicked, this, &MainWindow::onBrowseClicked);
    connect(m_openFolderButton, &QPushButton::clicked, this, &MainWindow::openFolder);
    connect(m_clearPathButton, &QPushButton::clicked, this, &MainWindow::clearPath);
    connect(m_openFileButton, &QPushButton::clicked, this, &MainWindow::openCurrentReport);
    connect(m_previewRefreshButton, &QPushButton::clicked, this, &MainWindow::refreshPreview);
    connect(clearPromptBtn, &QPushButton::clicked, this, &MainWindow::clearPrompt);
    connect(importPromptBtn, &QPushButton::clicked, this, &MainWindow::importPrompt);
    connect(exportPromptBtn, &QPushButton::clicked, this, &MainWindow::exportPrompt);
    connect(importButton, &QPushButton::clicked, this, &MainWindow::importPrompt);
    connect(exportButton, &QPushButton::clicked, this, &MainWindow::exportPrompt);
    connect(clearLogBtn, &QPushButton::clicked, this, &MainWindow::clearLog);
    connect(copyLogBtn, &QPushButton::clicked, this, &MainWindow::copyLog);
    connect(exportLogBtn, &QPushButton::clicked, this, &MainWindow::exportLog);
    connect(m_sectionSettingsButton, &QPushButton::clicked, this, &MainWindow::openSectionSettings);
    connect(m_templateCombo, QOverload<int>::of(&QComboBox::currentIndexChanged), this, &MainWindow::onTemplateChanged);
    connect(m_themeToggleButton, &QPushButton::clicked, this, &MainWindow::toggleDarkMode);
    connect(m_startButton, &QPushButton::clicked, this, &MainWindow::startProcessing);
    connect(m_filePathEdit, &QLineEdit::textChanged, this, &MainWindow::saveSettings);
    connect(m_filePathEdit, &QLineEdit::textChanged, this, &MainWindow::refreshPreview);
    connect(m_classNameEdit, &QLineEdit::textChanged, this, &MainWindow::saveSettings);
    connect(m_studentIdEdit, &QLineEdit::textChanged, this, &MainWindow::saveSettings);
    connect(m_studentNameEdit, &QLineEdit::textChanged, this, &MainWindow::saveSettings);
    connect(m_writeStudentInfoCheck, &QCheckBox::toggled, this, &MainWindow::saveSettings);
    connect(m_apiUrlEdit, &QLineEdit::textChanged, this, &MainWindow::validateApiKeyInput);
    connect(m_apiUrlEdit, &QLineEdit::textChanged, this, &MainWindow::saveSettings);
    connect(m_apiUrlEdit, &QLineEdit::editingFinished, this, &MainWindow::saveSettings);
    connect(m_apiKeyEdit, &QLineEdit::textChanged, this, &MainWindow::validateApiKeyInput);
    connect(m_apiKeyEdit, &QLineEdit::textChanged, this, &MainWindow::saveSettings);
    connect(m_apiKeyEdit, &QLineEdit::editingFinished, this, &MainWindow::saveSettings);
    connect(m_toggleKeyButton, &QPushButton::clicked, this, &MainWindow::toggleApiKeyVisible);
    connect(m_copyKeyButton, &QPushButton::clicked, this, &MainWindow::copyApiKey);
    connect(m_testApiButton, &QPushButton::clicked, this, &MainWindow::testApiConnection);
    connect(m_promptEdit, &QPlainTextEdit::textChanged, this, &MainWindow::saveSettings);
    connect(m_promptEdit, &QPlainTextEdit::textChanged, this, &MainWindow::updateCharCount);
    connect(m_notesEdit, &QPlainTextEdit::textChanged, this, &MainWindow::saveSettings);
    connect(m_fontCombo, QOverload<int>::of(&QComboBox::currentIndexChanged), this, &MainWindow::saveSettings);
    connect(m_mainSplitter, &QSplitter::splitterMoved, this, &MainWindow::saveSettings);

    initializeSectionSettings();
    m_loadingSettings = true;
    reloadTemplateCombo();
    reloadFontCombo();
    updatePathPlaceholder();
    loadSettings();
    updateCharCount();
    updateSectionSummaryLabel();
    setStyleSheet(AppStyle::stylesheet(m_darkMode));
}

void MainWindow::showEvent(QShowEvent *event)
{
    QMainWindow::showEvent(event);
    if (m_needsCenter) {
        m_needsCenter = false;
        centerWindowOnScreen(this);
    }
}

void MainWindow::initializeSectionSettings()
{
    m_sectionChecked.clear();
    m_sectionWordMin.clear();
    m_sectionWordMax.clear();
    for (const ReportSection &section : ReportSections::all()) {
        m_sectionChecked.insert(section.key, true);
        m_sectionWordMin.insert(section.key, section.wordMin);
        m_sectionWordMax.insert(section.key, section.wordMax);
    }
}

QList<SectionSettingState> MainWindow::currentSectionStates() const
{
    QList<SectionSettingState> states;
    for (const ReportSection &section : ReportSections::all()) {
        SectionSettingState state;
        state.key = section.key;
        state.label = section.label;
        state.checked = m_sectionChecked.value(section.key, true);
        state.wordMin = m_sectionWordMin.value(section.key, section.wordMin);
        state.wordMax = m_sectionWordMax.value(section.key, section.wordMax);
        states.append(state);
    }
    return states;
}

void MainWindow::applySectionStates(const QList<SectionSettingState> &states)
{
    for (const SectionSettingState &state : states) {
        m_sectionChecked.insert(state.key, state.checked);
        m_sectionWordMin.insert(state.key, state.wordMin);
        m_sectionWordMax.insert(state.key, state.wordMax);
    }
    updateSectionSummaryLabel();
    saveSettings();
}

void MainWindow::updateSectionSummaryLabel()
{
    if (!m_sectionSummaryLabel) {
        return;
    }

    int checkedCount = 0;
    QStringList parts;
    for (const ReportSection &section : ReportSections::all()) {
        if (!m_sectionChecked.value(section.key, true)) {
            continue;
        }
        ++checkedCount;
        const int wordMin = m_sectionWordMin.value(section.key, section.wordMin);
        const int wordMax = m_sectionWordMax.value(section.key, section.wordMax);
        QString shortLabel = section.label;
        if (shortLabel.size() > 12) {
            shortLabel = shortLabel.left(12) + QStringLiteral("…");
        }
        parts.append(QStringLiteral("%1 %2~%3").arg(shortLabel).arg(wordMin).arg(wordMax));
    }

    if (checkedCount == 0) {
        m_sectionSummaryLabel->setText(QStringLiteral("未选择任何栏目，请点击「设置栏目」"));
        return;
    }

    m_sectionSummaryLabel->setText(
        QStringLiteral("已选 %1 项：%2").arg(checkedCount).arg(parts.join(QStringLiteral("；"))));
}

void MainWindow::openSectionSettings()
{
    SectionSettingsDialog dialog(currentSectionStates(), this);
    if (dialog.exec() != QDialog::Accepted) {
        return;
    }
    applySectionStates(dialog.states());
}

void MainWindow::onBrowseClicked()
{
    const bool singleFile = m_modeCombo->currentData().toString() == QStringLiteral("file");
    const QString startDir = m_filePathEdit->text().trimmed();
    if (singleFile) {
        const QString path = QFileDialog::getOpenFileName(
            this,
            QStringLiteral("选择实验报告"),
            startDir.isEmpty() ? QString() : startDir,
            QStringLiteral("Word 文档 (*.docx)"));
        if (!path.isEmpty()) {
            m_filePathEdit->setText(QDir::toNativeSeparators(path));
        }
    } else {
        const QString path = QFileDialog::getExistingDirectory(
            this, QStringLiteral("选择报告文件夹"), startDir.isEmpty() ? QString() : startDir);
        if (!path.isEmpty()) {
            m_filePathEdit->setText(QDir::toNativeSeparators(path));
        }
    }
    saveSettings();
    refreshPreview();
}

void MainWindow::updatePathPlaceholder()
{
    const bool singleFile = m_modeCombo->currentData().toString() == QStringLiteral("file");
    m_filePathEdit->setPlaceholderText(singleFile ? QStringLiteral("选择 docx 文件")
                                                 : QStringLiteral("选择包含 docx 的文件夹"));
    m_browseButton->setText(singleFile ? QStringLiteral("选文件") : QStringLiteral("浏览"));
    m_openFolderButton->setVisible(!singleFile);
}

void MainWindow::clearPath()
{
    m_filePathEdit->clear();
    m_previewMetaLabel->setText(QStringLiteral("请选择报告路径后预览"));
    m_previewEdit->clear();
    saveSettings();
}

void MainWindow::openFolder()
{
    const QString path = m_filePathEdit->text().trimmed();
    if (path.isEmpty()) {
        return;
    }
    const QFileInfo info(path);
    const QString folder = info.isDir() ? path : info.absolutePath();
    QDesktopServices::openUrl(QUrl::fromLocalFile(folder));
}

void MainWindow::openCurrentReport()
{
    QString path = m_filePathEdit->text().trimmed();
    const QFileInfo info(path);
    if (info.isDir()) {
        const QFileInfoList files = QDir(path).entryInfoList(QStringList{QStringLiteral("*.docx")},
                                                             QDir::Files,
                                                             QDir::Name);
        if (files.isEmpty()) {
            QMessageBox::information(this,
                                     QStringLiteral("提示"),
                                     QStringLiteral("文件夹中未找到 .docx 文件。"));
            return;
        }
        path = files.first().absoluteFilePath();
    } else if (!info.isFile()) {
        QMessageBox::information(this,
                                 QStringLiteral("提示"),
                                 QStringLiteral("请先点击「浏览」指定实验报告路径。"));
        return;
    }

    path = QFileInfo(path).absoluteFilePath();
    if (!QDesktopServices::openUrl(QUrl::fromLocalFile(path))) {
        QMessageBox::warning(this,
                             QStringLiteral("打开失败"),
                             QStringLiteral("无法用系统默认程序打开该文件，请确认已安装 Word 且文件存在。"));
        return;
    }

    appendLog(QStringLiteral("已用系统默认程序打开：%1").arg(QFileInfo(path).fileName()),
              QStringLiteral("#5086ff"));
}

void MainWindow::updateCharCount()
{
    if (!m_charCountLabel) {
        return;
    }
    m_charCountLabel->setText(QStringLiteral("%1 字").arg(m_promptEdit->toPlainText().size()));
}

void MainWindow::clearPrompt()
{
    m_promptEdit->clear();
    updateCharCount();
    saveSettings();
}

void MainWindow::clearLog()
{
    m_logEdit->clear();
}

void MainWindow::copyLog()
{
    QApplication::clipboard()->setText(m_logEdit->toPlainText());
}

void MainWindow::exportLog()
{
    const QString path = QFileDialog::getSaveFileName(
        this, QStringLiteral("导出日志"), QStringLiteral("run-log.txt"), QStringLiteral("文本文件 (*.txt)"));
    if (path.isEmpty()) {
        return;
    }
    QFile file(path);
    if (!file.open(QIODevice::WriteOnly | QIODevice::Text)) {
        QMessageBox::warning(this, QStringLiteral("导出失败"), QStringLiteral("无法写入文件"));
        return;
    }
    file.write(m_logEdit->toPlainText().toUtf8());
}

void MainWindow::reloadTemplateCombo()
{
    const QString current = m_templateCombo->currentText();
    m_templateCombo->blockSignals(true);
    m_templateCombo->clear();
    for (const PromptTemplate &item : PromptTemplates::merged()) {
        m_templateCombo->addItem(item.name, item.content);
    }
    const int index = m_templateCombo->findText(current);
    m_templateCombo->setCurrentIndex(index >= 0 ? index : 0);
    m_templateCombo->blockSignals(false);
    onTemplateChanged(m_templateCombo->currentIndex());
}

void MainWindow::onTemplateChanged(int index)
{
    if (index < 0) {
        return;
    }

    const bool autoTemplate = PromptTemplates::isAutoTemplate(m_templateCombo->itemText(index));
    syncPromptEditInteraction(m_promptEdit, true, autoTemplate);
    if (autoTemplate) {
        refreshAutoPromptFromCurrentFile();
    } else {
        m_promptEdit->setPlainText(m_templateCombo->itemData(index).toString());
    }
    if (!m_loadingSettings) {
        saveSettings();
    }
}

void MainWindow::toggleDarkMode()
{
    m_darkMode = !m_darkMode;
    m_themeToggleButton->setText(m_darkMode ? QStringLiteral("浅色模式") : QStringLiteral("深色模式"));
    setStyleSheet(AppStyle::stylesheet(m_darkMode));
    saveSettings();
}

void MainWindow::closeEvent(QCloseEvent *event)
{
    if (m_processing) {
        QMessageBox::information(this, QStringLiteral("正在处理"),
                                 QStringLiteral("正在进行 API 请求或文档写入，请等待当前操作完成后再关闭。"));
        event->ignore();
        return;
    }
    saveSettings();
    QMainWindow::closeEvent(event);
}

void MainWindow::saveSettings()
{
    if (m_loadingSettings) {
        return;
    }

    QSettings settings = createAppSettings();
    settings.setValue(QStringLiteral("filePath"), m_filePathEdit->text());
    settings.setValue(QStringLiteral("processMode"), m_modeCombo->currentData().toString());
    settings.setValue(QStringLiteral("className"), m_classNameEdit->text());
    settings.setValue(QStringLiteral("studentId"), m_studentIdEdit->text());
    settings.setValue(QStringLiteral("studentName"), m_studentNameEdit->text());
    settings.setValue(QStringLiteral("writeStudentInfo"), m_writeStudentInfoCheck->isChecked());
    settings.setValue(QStringLiteral("apiUrl"), m_apiUrlEdit->text().trimmed());
    settings.setValue(QStringLiteral("apiKey"), m_apiKeyEdit->text().trimmed());
    settings.setValue(QStringLiteral("templateName"), m_templateCombo->currentText());
    settings.setValue(QStringLiteral("promptText"), m_promptEdit->toPlainText());
    settings.setValue(QStringLiteral("studentNotes"), m_notesEdit->toPlainText());
    settings.setValue(QStringLiteral("fontFamily"), m_fontCombo->currentText());
    settings.setValue(QStringLiteral("darkMode"), m_darkMode);
    if (m_mainSplitter) {
        settings.setValue(QStringLiteral("mainSplitterState"), m_mainSplitter->saveState());
    }

    QStringList checkedSections;
    for (auto it = m_sectionChecked.constBegin(); it != m_sectionChecked.constEnd(); ++it) {
        if (it.value()) {
            checkedSections.append(it.key());
        }
    }
    settings.setValue(QStringLiteral("checkedSections"), checkedSections);

    for (auto it = m_sectionWordMin.constBegin(); it != m_sectionWordMin.constEnd(); ++it) {
        settings.setValue(QStringLiteral("wordMin_%1").arg(it.key()), it.value());
    }
    for (auto it = m_sectionWordMax.constBegin(); it != m_sectionWordMax.constEnd(); ++it) {
        settings.setValue(QStringLiteral("wordMax_%1").arg(it.key()), it.value());
    }

    settings.sync();
    if (settings.status() != QSettings::NoError && m_apiStatusLabel) {
        m_apiStatusLabel->setText(QStringLiteral("⚠ 配置保存失败，请检查写入权限"));
    } else {
        updateApiStatusLabel();
    }
}

void MainWindow::loadSettings()
{
    m_loadingSettings = true;

    QSettings settings = createAppSettings();
    m_filePathEdit->setText(settings.value(QStringLiteral("filePath")).toString());
    const QString processMode = settings.value(QStringLiteral("processMode"), QStringLiteral("folder")).toString();
    const int modeIndex = m_modeCombo->findData(processMode);
    if (modeIndex >= 0) {
        m_modeCombo->setCurrentIndex(modeIndex);
    }
    updatePathPlaceholder();
    m_classNameEdit->setText(settings.value(QStringLiteral("className")).toString());
    m_studentIdEdit->setText(settings.value(QStringLiteral("studentId")).toString());
    m_studentNameEdit->setText(settings.value(QStringLiteral("studentName")).toString());
    m_writeStudentInfoCheck->setChecked(settings.value(QStringLiteral("writeStudentInfo"), true).toBool());
    m_apiUrlEdit->setText(settings.value(QStringLiteral("apiUrl"),
                                           QStringLiteral("https://api.deepseek.com/chat/completions"))
                              .toString());
    m_apiKeyEdit->setText(settings.value(QStringLiteral("apiKey")).toString());
    m_notesEdit->setPlainText(settings.value(QStringLiteral("studentNotes")).toString());
    m_darkMode = settings.value(QStringLiteral("darkMode"), false).toBool();
    m_themeToggleButton->setText(m_darkMode ? QStringLiteral("浅色模式") : QStringLiteral("深色模式"));
    setStyleSheet(AppStyle::stylesheet(m_darkMode));

    const QString templateName = settings.value(QStringLiteral("templateName")).toString();
    int templateIndex = m_templateCombo->findText(templateName);
    if (templateIndex < 0) {
        templateIndex = m_templateCombo->findText(PromptTemplates::autoTemplateName());
    }
    if (templateIndex >= 0) {
        m_templateCombo->setCurrentIndex(templateIndex);
    }

    const QString savedPrompt = settings.value(QStringLiteral("promptText")).toString();
    if (!savedPrompt.isEmpty() && !PromptTemplates::isAutoTemplate(m_templateCombo->currentText())) {
        m_promptEdit->setPlainText(savedPrompt);
    }

    const QString fontFamily = settings.value(QStringLiteral("fontFamily"), QStringLiteral("仿宋")).toString();
    const int fontIndex = m_fontCombo->findText(fontFamily);
    if (fontIndex >= 0) {
        m_fontCombo->setCurrentIndex(fontIndex);
    }

    const QStringList checkedSections = settings.value(QStringLiteral("checkedSections")).toStringList();
    QStringList validKeys;
    for (const QString &key : checkedSections) {
        if (ReportSections::bodyPartIndexForKey(key) >= 0) {
            validKeys.append(key);
        }
    }
    for (const ReportSection &section : ReportSections::all()) {
        if (validKeys.isEmpty()) {
            m_sectionChecked.insert(section.key, true);
        } else {
            m_sectionChecked.insert(section.key, validKeys.contains(section.key));
        }
        const int defaultMin = section.wordMin > 0 ? section.wordMin : 300;
        const int defaultMax = section.wordMax > 0 ? section.wordMax : 400;
        m_sectionWordMin.insert(section.key,
                                settings.value(QStringLiteral("wordMin_%1").arg(section.key), defaultMin).toInt());
        m_sectionWordMax.insert(section.key,
                                settings.value(QStringLiteral("wordMax_%1").arg(section.key), defaultMax).toInt());
    }

    const QByteArray splitterState = settings.value(QStringLiteral("mainSplitterState")).toByteArray();
    if (m_mainSplitter) {
        if (!splitterState.isEmpty()) {
            m_mainSplitter->restoreState(splitterState);
        } else {
            m_mainSplitter->setSizes({540, 320, 540});
        }
    }

    m_loadingSettings = false;
    validateApiKeyInput();
    updateApiStatusLabel();
    updateSectionSummaryLabel();

    const QString filePath = m_filePathEdit->text().trimmed();
    if (!filePath.isEmpty()) {
        refreshPreview();
    }
}

void MainWindow::toggleApiKeyVisible()
{
    const bool hidden = m_apiKeyEdit->echoMode() == QLineEdit::Password;
    m_apiKeyEdit->setEchoMode(hidden ? QLineEdit::Normal : QLineEdit::Password);
    m_toggleKeyButton->setText(hidden ? QStringLiteral("隐藏密钥") : QStringLiteral("显示密钥"));
}

void MainWindow::copyApiKey()
{
    const QString key = m_apiKeyEdit->text().trimmed();
    if (key.isEmpty()) {
        return;
    }
    QApplication::clipboard()->setText(key);
    appendLog(QStringLiteral("API Key 已复制到剪贴板"), QStringLiteral("#0d9488"));
}

void MainWindow::validateApiKeyInput()
{
    const QString key = m_apiKeyEdit->text().trimmed();
    if (key.isEmpty()) {
        m_apiKeyErrorLabel->hide();
        m_apiKeyEdit->setProperty("invalid", false);
    } else if (key.length() < 20 || !key.startsWith(QStringLiteral("sk-"))) {
        m_apiKeyErrorLabel->setText(QStringLiteral("密钥格式可能不正确，请检查是否为 DeepSeek API Key"));
        m_apiKeyErrorLabel->show();
        m_apiKeyEdit->setProperty("invalid", true);
    } else {
        m_apiKeyErrorLabel->hide();
        m_apiKeyEdit->setProperty("invalid", false);
    }

    m_apiKeyEdit->style()->unpolish(m_apiKeyEdit);
    m_apiKeyEdit->style()->polish(m_apiKeyEdit);

    if (m_copyKeyButton) {
        m_copyKeyButton->setEnabled(!key.isEmpty());
    }
}

void MainWindow::testApiConnection()
{
    if (m_processing) {
        QMessageBox::information(this, QStringLiteral("正在处理"), QStringLiteral("请等待当前操作完成后再测试 API。"));
        return;
    }
    if (m_apiUrlEdit->text().trimmed().isEmpty()) {
        QMessageBox::warning(this, QStringLiteral("无法测试"), QStringLiteral("请先填写 API 地址"));
        return;
    }
    if (m_apiKeyEdit->text().trimmed().isEmpty()) {
        QMessageBox::warning(this, QStringLiteral("无法测试"), QStringLiteral("请先填写 API Key"));
        return;
    }

    setProcessingEnabled(false);
    m_apiStatusLabel->setText(QStringLiteral("正在测试 API 连接……"));
    QString error;
    const bool ok = m_aiClient->testConnection(m_apiUrlEdit->text(), m_apiKeyEdit->text(), error);
    setProcessingEnabled(true);

    if (ok) {
        m_apiStatusLabel->setText(QStringLiteral("✓ API 连接成功，可以开始撰写"));
        appendLog(QStringLiteral("API 连接测试成功"), QStringLiteral("#059669"));
        return;
    }
    m_apiStatusLabel->setText(QStringLiteral("✗ API 连接失败，请检查网络与配置"));
    appendLog(QStringLiteral("API 连接测试失败：%1").arg(error.split(QLatin1Char('\n')).first()),
              QStringLiteral("#dc2626"));
    QMessageBox::warning(this, QStringLiteral("API 连接失败"), error);
}

void MainWindow::updateApiStatusLabel()
{
    if (!m_apiStatusLabel) {
        return;
    }

    const QString url = m_apiUrlEdit->text().trimmed();
    const QString key = m_apiKeyEdit->text().trimmed();
    if (url.isEmpty() && key.isEmpty()) {
        m_apiStatusLabel->setText(QStringLiteral("填写 API 地址与 Key，修改后将自动保存"));
    } else if (key.isEmpty()) {
        m_apiStatusLabel->setText(QStringLiteral("已保存 API 地址，请填写 Key 后自动保存"));
    } else if (url.isEmpty()) {
        m_apiStatusLabel->setText(QStringLiteral("已保存 API Key，请填写 API 地址"));
    } else {
        m_apiStatusLabel->setText(QStringLiteral("✓ API 配置已保存，可点击「测试连接」验证网络"));
    }
}

void MainWindow::reloadFontCombo()
{
    m_fontCombo->clear();
    const QFontDatabase db;
    for (const FontPreset &preset : kFontPresets) {
        const QString family = QString::fromUtf8(preset.family);
        if (db.hasFamily(family)) {
            m_fontCombo->addItem(family, preset.sizePt);
        }
    }
    if (m_fontCombo->count() == 0) {
        m_fontCombo->addItem(QStringLiteral("宋体"), 12);
    }
}

void MainWindow::refreshPreview()
{
    if (!m_previewMetaLabel) {
        return;
    }

    const QString path = m_filePathEdit->text().trimmed();
    if (path.isEmpty()) {
        m_previewMetaLabel->setText(QStringLiteral("请选择报告路径后预览"));
        m_previewEdit->clear();
        return;
    }

    const QFileInfo info(path);
    if (info.isFile()) {
        updatePreviewForFile(path);
        return;
    }

    if (info.isDir()) {
        const QFileInfoList files = QDir(path).entryInfoList(QStringList{QStringLiteral("*.docx")},
                                                               QDir::Files,
                                                               QDir::Name);
        if (files.isEmpty()) {
            m_previewMetaLabel->setText(QStringLiteral("文件夹中未找到 .docx 文件"));
            m_previewEdit->clear();
            return;
        }
        updatePreviewForFile(files.first().absoluteFilePath());
        m_previewMetaLabel->setText(
            m_previewMetaLabel->text()
            + QStringLiteral("\n（预览文件夹中第一个文件，共 %1 个）").arg(files.size()));
    }
}

QString MainWindow::currentPromptText() const
{
    return m_promptEdit->toPlainText().trimmed();
}

ReportFontStyle MainWindow::currentFontStyle() const
{
    ReportFontStyle style;
    style.family = m_fontCombo->currentText();
    style.sizePt = m_fontCombo->currentData().toInt();
    if (style.sizePt <= 0) {
        style.sizePt = 12;
    }
    return style;
}

QStringList MainWindow::selectedSectionKeys() const
{
    QStringList keys;
    for (auto it = m_sectionChecked.constBegin(); it != m_sectionChecked.constEnd(); ++it) {
        if (it.value()) {
            keys.append(it.key());
        }
    }
    return keys;
}

bool MainWindow::sectionWordRangeForKey(const QString &key, int &wordMin, int &wordMax) const
{
    const ReportSection section = ReportSections::findByKey(key);
    wordMin = m_sectionWordMin.value(key, section.wordMin);
    wordMax = m_sectionWordMax.value(key, section.wordMax);
    if (wordMin > wordMax) {
        qSwap(wordMin, wordMax);
    }
    return wordMin > 0 && wordMax > 0;
}

QStringList MainWindow::collectTargetFiles() const
{
    const QString path = m_filePathEdit->text().trimmed();
    if (path.isEmpty()) {
        return {};
    }

    QFileInfo info(path);
    if (info.isFile()) {
        return info.suffix().compare(QStringLiteral("docx"), Qt::CaseInsensitive) == 0 ? QStringList{info.absoluteFilePath()}
                                                                                       : QStringList{};
    }

    if (!info.isDir()) {
        return {};
    }

    QStringList files;
    const QFileInfoList entries = QDir(path).entryInfoList(QStringList{QStringLiteral("*.docx")},
                                                           QDir::Files,
                                                           QDir::Name);
    for (const QFileInfo &entry : entries) {
        files.append(entry.absoluteFilePath());
    }
    return files;
}

bool MainWindow::validateInputs(QString &error) const
{
    if (collectTargetFiles().isEmpty()) {
        error = QStringLiteral("请选择有效的 .docx 文件或包含 docx 的文件夹");
        return false;
    }

    if (m_apiUrlEdit->text().trimmed().isEmpty()) {
        error = QStringLiteral("请填写 API 地址");
        return false;
    }

    if (m_apiKeyEdit->text().trimmed().isEmpty()) {
        error = QStringLiteral("请填写 API Key");
        return false;
    }

    if (selectedSectionKeys().isEmpty()) {
        error = QStringLiteral("请至少选择一个正文生成栏目");
        return false;
    }

    const QString path = m_filePathEdit->text().trimmed();
    if (QFileInfo(path).isFile()) {
        DocxReportInfo info;
        QString readError;
        if (!DocxHandler::readReportInfo(path, info, readError)) {
            error = QStringLiteral("无法读取 DOCX：%1").arg(readError);
            return false;
        }
        const DocxReportInfo enriched = enrichReportInfo(info);
        if (enriched.previewText.trimmed().isEmpty()) {
            error = QStringLiteral("DOCX 没有可读取的正文内容");
            return false;
        }
        if (enriched.experimentGoal.trimmed().isEmpty() && enriched.experimentEnvironment.trimmed().isEmpty()
            && enriched.experimentContent.trimmed().isEmpty()) {
            error = QStringLiteral("文档中未读取到实验目标 / 环境 / 内容，请先打开含题目要求的报告");
            return false;
        }
    }

    if (!PromptTemplates::isAutoTemplate(m_templateCombo->currentText()) && currentPromptText().isEmpty()) {
        error = QStringLiteral("请填写实验说明/提示词，或选择自动模板");
        return false;
    }

    return true;
}

QString MainWindow::resolvePromptForFile(const DocxReportInfo &info) const
{
    if (PromptTemplates::isAutoTemplate(m_templateCombo->currentText())) {
        return DocxHandler::buildAutoPromptFromReport(enrichReportInfo(info));
    }
    return currentPromptText();
}

void MainWindow::refreshAutoPromptFromCurrentFile()
{
    if (!PromptTemplates::isAutoTemplate(m_templateCombo->currentText())) {
        return;
    }

    const QString path = m_filePathEdit->text().trimmed();
    if (!QFileInfo(path).isFile()) {
        m_promptEdit->blockSignals(true);
        m_promptEdit->setPlainText(m_templateCombo->currentData().toString());
        m_promptEdit->blockSignals(false);
        return;
    }

    DocxReportInfo info;
    QString error;
    if (!DocxHandler::readReportInfo(path, info, error)) {
        m_promptEdit->blockSignals(true);
        m_promptEdit->setPlainText(m_templateCombo->currentData().toString());
        m_promptEdit->blockSignals(false);
        return;
    }

    m_promptEdit->blockSignals(true);
    m_promptEdit->setPlainText(resolvePromptForFile(info));
    m_promptEdit->blockSignals(false);
}

void MainWindow::updatePreviewForFile(const QString &filePath)
{
    DocxReportInfo info;
    QString error;
    if (!DocxHandler::readReportInfo(filePath, info, error)) {
        if (m_previewMetaLabel) {
            m_previewMetaLabel->setText(error);
        }
        m_previewEdit->setPlainText({});
        return;
    }

    QString matchedTemplateName;
    const DocxReportInfo enriched = enrichReportInfo(info);
    if (PromptTemplates::isAutoTemplate(m_templateCombo->currentText())) {
        matchedTemplateName = PromptTemplates::templateNameForExperiment(info.experimentName);
        refreshAutoPromptFromCurrentFile();
    }

    QString meta = QStringLiteral("实验名称：%1\n")
                       .arg(info.experimentName.isEmpty() ? QStringLiteral("—") : info.experimentName);
    if (!matchedTemplateName.isEmpty()) {
        meta += QStringLiteral("匹配模板：%1\n").arg(matchedTemplateName);
    }
    if (!enriched.experimentGoal.isEmpty()) {
        meta += QStringLiteral("实验目标：%1\n").arg(enriched.experimentGoal);
    }
    if (!enriched.experimentEnvironment.isEmpty()) {
        meta += QStringLiteral("实验环境：%1\n").arg(enriched.experimentEnvironment);
    }
    if (!enriched.experimentContent.isEmpty()) {
        meta += QStringLiteral("实验内容：%1\n").arg(enriched.experimentContent);
    }
    meta += QStringLiteral("姓名：%1 · 学号：%2 · 班级：%3")
                .arg(info.studentName.isEmpty() ? QStringLiteral("—") : info.studentName,
                     info.studentId.isEmpty() ? QStringLiteral("—") : info.studentId,
                     info.className.isEmpty() ? QStringLiteral("—") : info.className);
    if (m_previewMetaLabel) {
        m_previewMetaLabel->setText(meta);
    }
    m_previewEdit->setPlainText(info.previewText);

    if (!info.className.isEmpty()) {
        m_classNameEdit->setText(info.className);
    }
    if (!info.studentId.isEmpty()) {
        m_studentIdEdit->setText(info.studentId);
    }
    if (!info.studentName.isEmpty()) {
        m_studentNameEdit->setText(info.studentName);
    }
}

void MainWindow::setProcessingEnabled(bool enabled)
{
    m_processing = !enabled;
    m_startButton->setEnabled(enabled);
    if (m_browseButton) {
        m_browseButton->setEnabled(enabled);
    }
    if (m_openFolderButton) {
        m_openFolderButton->setEnabled(enabled);
    }
    if (m_clearPathButton) {
        m_clearPathButton->setEnabled(enabled);
    }
    if (m_modeCombo) {
        m_modeCombo->setEnabled(enabled);
    }
    if (m_openFileButton) {
        m_openFileButton->setEnabled(enabled);
    }
    if (m_previewRefreshButton) {
        m_previewRefreshButton->setEnabled(enabled);
    }
    m_filePathEdit->setEnabled(enabled);
    m_classNameEdit->setEnabled(enabled);
    m_studentIdEdit->setEnabled(enabled);
    m_studentNameEdit->setEnabled(enabled);
    m_writeStudentInfoCheck->setEnabled(enabled);
    m_apiUrlEdit->setEnabled(enabled);
    m_apiKeyEdit->setEnabled(enabled);
    if (m_toggleKeyButton) {
        m_toggleKeyButton->setEnabled(enabled);
    }
    if (m_copyKeyButton) {
        m_copyKeyButton->setEnabled(enabled);
    }
    if (m_testApiButton) {
        m_testApiButton->setEnabled(enabled);
    }
    m_templateCombo->setEnabled(enabled);
    m_fontCombo->setEnabled(enabled);
    syncPromptEditInteraction(
        m_promptEdit,
        enabled,
        PromptTemplates::isAutoTemplate(m_templateCombo->currentText()));
    m_notesEdit->setEnabled(enabled);
    if (m_sectionSettingsButton) {
        m_sectionSettingsButton->setEnabled(enabled);
    }
}

void MainWindow::appendLog(const QString &message, const QString &color)
{
    m_logEdit->append(QStringLiteral("<span style='color:%1;'>%2</span>").arg(color, message.toHtmlEscaped()));
}

void MainWindow::importPrompt()
{
    const QString path = QFileDialog::getOpenFileName(
        this, QStringLiteral("导入提示词"), QString(), QStringLiteral("文本文件 (*.txt)"));
    if (path.isEmpty()) {
        return;
    }

    QFile file(path);
    if (!file.open(QIODevice::ReadOnly | QIODevice::Text)) {
        QMessageBox::warning(this, QStringLiteral("导入失败"), file.errorString());
        return;
    }

    m_promptEdit->setPlainText(QString::fromUtf8(file.readAll()));
    updateCharCount();
    saveSettings();
}

void MainWindow::exportPrompt()
{
    const QString path = QFileDialog::getSaveFileName(
        this, QStringLiteral("导出提示词"), QString(), QStringLiteral("文本文件 (*.txt)"));
    if (path.isEmpty()) {
        return;
    }

    QFile file(path);
    if (!file.open(QIODevice::WriteOnly | QIODevice::Text)) {
        QMessageBox::warning(this, QStringLiteral("导出失败"), file.errorString());
        return;
    }

    file.write(m_promptEdit->toPlainText().toUtf8());
}

void MainWindow::processSingleFile(const QString &filePath, int fileIndex, int fileCount)
{
    const QFileInfo fileInfo(filePath);
    appendLog(QStringLiteral("▶ 处理 [%1/%2] %3").arg(fileIndex).arg(fileCount).arg(fileInfo.fileName()),
              QStringLiteral("#2563eb"));

    DocxReportInfo info;
    QString error;
    if (!DocxHandler::readReportInfo(filePath, info, error)) {
        appendLog(QStringLiteral("  ✗ 读取失败：%1").arg(error), QStringLiteral("#dc2626"));
        return;
    }

    updatePreviewForFile(filePath);

    const DocxReportInfo enrichedInfo = enrichReportInfo(info);
    if (enrichedInfo.experimentGoal.trimmed().isEmpty() && enrichedInfo.experimentEnvironment.trimmed().isEmpty()
        && enrichedInfo.experimentContent.trimmed().isEmpty()) {
        appendLog(QStringLiteral("  ✗ 未读取到实验目标/环境/内容，已跳过"), QStringLiteral("#dc2626"));
        return;
    }

    if (!m_classNameEdit->text().trimmed().isEmpty()) {
        info.className = m_classNameEdit->text().trimmed();
    }
    if (!m_studentIdEdit->text().trimmed().isEmpty()) {
        info.studentId = m_studentIdEdit->text().trimmed();
    }
    if (!m_studentNameEdit->text().trimmed().isEmpty()) {
        info.studentName = m_studentNameEdit->text().trimmed();
    }

    const QString prompt = resolvePromptForFile(info);
    if (PromptTemplates::isAutoTemplate(m_templateCombo->currentText())) {
        const DocxReportInfo enriched = enrichReportInfo(info);
        appendLog(QStringLiteral("  ◎ 匹配模板：%1")
                      .arg(PromptTemplates::templateNameForExperiment(info.experimentName)),
                  QStringLiteral("#7c3aed"));
        if (!enriched.experimentGoal.isEmpty() || !enriched.experimentContent.isEmpty()) {
            appendLog(QStringLiteral("  ◎ 已读取实验目标/环境/要求，自动生成提示词"),
                      QStringLiteral("#7c3aed"));
        }
    }
    const QString notes = m_notesEdit->toPlainText().trimmed();
    const ReportFontStyle fontStyle = currentFontStyle();
    const QStringList sectionKeys = selectedSectionKeys();
    const bool showBatchControls = fileCount > 1 || sectionKeys.size() > 1;

    if (m_writeStudentInfoCheck->isChecked()) {
        const QString className = m_classNameEdit->text().trimmed();
        const QString studentId = m_studentIdEdit->text().trimmed();
        const QString studentName = m_studentNameEdit->text().trimmed();
        if (!className.isEmpty() || !studentId.isEmpty() || !studentName.isEmpty()) {
            if (DocxHandler::writeStudentInfo(filePath, className, studentId, studentName, error, fontStyle)) {
                appendLog(QStringLiteral("  ✓ 已写入班级 / 学号 / 姓名"), QStringLiteral("#059669"));
            } else if (!error.isEmpty()) {
                appendLog(QStringLiteral("  ✗ 学生信息写入失败：%1").arg(error), QStringLiteral("#dc2626"));
            }
            error.clear();
        }
    }

    for (int i = 0; i < sectionKeys.size(); ++i) {
        if (m_batchAutoWrite && i > 0) {
            // continue auto write
        }

        const ReportSection section = ReportSections::findByKey(sectionKeys.at(i));
        if (section.key.isEmpty()) {
            continue;
        }

        m_progressDetailLabel->setText(
            QStringLiteral("正在生成：%1 — %2").arg(fileInfo.fileName(), section.label));

        const int partIndex = ReportSections::bodyPartIndexForKey(section.key);
        QString existingContent;
        if (partIndex >= 0) {
            existingContent = DocxHandler::extractBodyPartContent(filePath, partIndex, error);
        } else {
            existingContent = DocxHandler::extractSectionContent(filePath, section.label, error);
        }
        error.clear();

        int wordMin = section.wordMin;
        int wordMax = section.wordMax;
        sectionWordRangeForKey(section.key, wordMin, wordMax);

        bool regenerate = true;
        QString generated;
        while (regenerate) {
            regenerate = false;
            generated = m_aiClient->generateSectionContent(m_apiUrlEdit->text(),
                                                           m_apiKeyEdit->text(),
                                                           prompt,
                                                           section.label,
                                                           section.description,
                                                           existingContent,
                                                           notes,
                                                           info.previewText,
                                                           wordMin,
                                                           wordMax,
                                                           error);
            if (generated.isEmpty()) {
                appendLog(QStringLiteral("  ✗ [%1] AI 生成失败：%2").arg(section.label, error.split(QLatin1Char('\n')).first()),
                          QStringLiteral("#dc2626"));
                if (error.contains(QStringLiteral("无法解析"))
                    || error.contains(QStringLiteral("连接 API"))
                    || error.contains(QStringLiteral("HTTPS 握手"))
                    || error.contains(QStringLiteral("API 请求超时"))) {
                    appendLog(QStringLiteral("  ✗ 网络不可用，已中止本文件剩余栏目"), QStringLiteral("#dc2626"));
                    break;
                }
                break;
            }

            if (m_batchAutoWrite) {
                break;
            }

            SectionReviewDialog dialog(fileInfo.fileName(), section.label, generated, this, showBatchControls);
            if (dialog.exec() != QDialog::Accepted) {
                appendLog(QStringLiteral("  ○ [%1] 已跳过").arg(section.label), QStringLiteral("#64748b"));
                break;
            }

            switch (dialog.action()) {
            case SectionReviewAction::Write:
                generated = dialog.content();
                break;
            case SectionReviewAction::WriteAll:
                generated = dialog.content();
                m_batchAutoWrite = true;
                break;
            case SectionReviewAction::Regenerate:
                regenerate = true;
                continue;
            case SectionReviewAction::Skip:
                generated.clear();
                break;
            }
        }

        if (generated.isEmpty()) {
            continue;
        }

        bool written = false;
        if (partIndex >= 0) {
            written = DocxHandler::writeBodyPartContent(filePath, partIndex, generated, error, fontStyle);
        } else {
            written = DocxHandler::writeSectionContent(filePath, section.label, generated, error, fontStyle);
        }
        if (!written) {
            appendLog(QStringLiteral("  ✗ [%1] 写入失败：%2").arg(section.label, error),
                      QStringLiteral("#dc2626"));
            continue;
        }

        appendLog(QStringLiteral("  ✓ [%1] 已写入（%2 字）").arg(section.label).arg(generated.size()),
                  QStringLiteral("#059669"));
        DocxHandler::readReportInfo(filePath, info, error);
    }
}

void MainWindow::startProcessing()
{
    if (m_processing) {
        return;
    }

    QString error;
    if (!validateInputs(error)) {
        QMessageBox::warning(this, QStringLiteral("无法开始"), error);
        return;
    }

    const QStringList files = collectTargetFiles();
    if (files.size() >= 5) {
        const auto answer = QMessageBox::question(
            this,
            QStringLiteral("确认批处理"),
            QStringLiteral("将处理 %1 个文件，是否继续？").arg(files.size()));
        if (answer != QMessageBox::Yes) {
            return;
        }
    }

    saveSettings();
    m_batchAutoWrite = false;
    setProcessingEnabled(false);
    m_logEdit->clear();
    m_progressBar->setValue(0);
    appendLog(QStringLiteral("开始 AI 撰写，共 %1 个文件").arg(files.size()), QStringLiteral("#2563eb"));

    for (int i = 0; i < files.size(); ++i) {
        processSingleFile(files.at(i), i + 1, files.size());
        m_progressBar->setValue((i + 1) * 100 / files.size());
        QApplication::processEvents();
    }

    m_progressDetailLabel->setText(QStringLiteral("处理完成"));
    appendLog(QStringLiteral("全部处理完成"), QStringLiteral("#059669"));
    setProcessingEnabled(true);

    const QString path = m_filePathEdit->text().trimmed();
    if (QFileInfo(path).isFile()) {
        updatePreviewForFile(path);
    }
}
