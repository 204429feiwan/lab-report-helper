#include "sectionsettingsdialog.h"

#include "reportsections.h"

#include <QCheckBox>
#include <QFrame>
#include <QGridLayout>
#include <QHBoxLayout>
#include <QLabel>
#include <QPushButton>
#include <QScrollArea>
#include <QSpinBox>
#include <QStyle>
#include <QVBoxLayout>

#include <algorithm>

namespace {

constexpr int kWordSpinWidth = 112;
constexpr int kGlobalLabelWidth = 40;

QSpinBox *createWordCountSpin(int value, QWidget *parent)
{
    auto *spin = new QSpinBox(parent);
    spin->setObjectName(QStringLiteral("configInput"));
    spin->setRange(50, 5000);
    spin->setSingleStep(50);
    spin->setValue(value);
    spin->setSuffix(QStringLiteral(" 字"));
    spin->setAlignment(Qt::AlignRight);
    spin->setFixedWidth(kWordSpinWidth);
    return spin;
}

QLabel *createFieldLabel(const QString &text, QWidget *parent, const char *objectName = "fieldLabel")
{
    auto *label = new QLabel(text, parent);
    label->setObjectName(QString::fromUtf8(objectName));
    return label;
}

QPushButton *createSmallButton(const QString &text, QWidget *parent)
{
    auto *button = new QPushButton(text, parent);
    button->setObjectName(QStringLiteral("smallButton"));
    button->setCursor(Qt::PointingHandCursor);
    return button;
}

QPushButton *createPresetButton(const QString &text, QWidget *parent, bool wide = false)
{
    auto *button = new QPushButton(text, parent);
    button->setObjectName(QStringLiteral("presetButton"));
    button->setCursor(Qt::PointingHandCursor);
    button->setFixedHeight(32);
    if (wide) {
        button->setMinimumWidth(128);
        button->setMaximumWidth(140);
    } else {
        button->setFixedWidth(92);
    }
    return button;
}

QPushButton *createPrimaryButton(const QString &text, QWidget *parent)
{
    auto *button = new QPushButton(text, parent);
    button->setObjectName(QStringLiteral("primaryButton"));
    button->setCursor(Qt::PointingHandCursor);
    button->setFixedSize(100, 38);
    return button;
}

QFrame *createDivider(QWidget *parent)
{
    auto *divider = new QFrame(parent);
    divider->setObjectName(QStringLiteral("sectionDivider"));
    divider->setFrameShape(QFrame::HLine);
    divider->setFrameShadow(QFrame::Plain);
    divider->setFixedHeight(1);
    return divider;
}

} // namespace

SectionSettingsDialog::SectionSettingsDialog(const QList<SectionSettingState> &states, QWidget *parent)
    : QDialog(parent)
{
    setObjectName(QStringLiteral("sectionSettingsDialog"));
    setWindowTitle(QStringLiteral("生成栏目设置"));
    setModal(true);
    resize(680, 500);
    setMinimumSize(580, 420);

    if (parent && !parent->styleSheet().isEmpty()) {
        setStyleSheet(parent->styleSheet());
    }

    auto *root = new QVBoxLayout(this);
    root->setContentsMargins(16, 16, 16, 16);
    root->setSpacing(12);

    auto *card = new QFrame(this);
    card->setObjectName(QStringLiteral("reviewCard"));
    auto *cardLayout = new QVBoxLayout(card);
    cardLayout->setContentsMargins(16, 16, 16, 14);
    cardLayout->setSpacing(10);

    auto *dialogTitle = new QLabel(QStringLiteral("生成栏目设置"), card);
    dialogTitle->setObjectName(QStringLiteral("dialogTitle"));
    cardLayout->addWidget(dialogTitle);

    auto *descLabel = new QLabel(
        QStringLiteral("勾选要 AI 生成的正文栏目，并设置每部分字数范围"), card);
    descLabel->setObjectName(QStringLiteral("paramDesc"));
    descLabel->setWordWrap(true);
    cardLayout->addWidget(descLabel);

    auto *toolRow = new QHBoxLayout();
    toolRow->setSpacing(8);
    auto *selectAllButton = createSmallButton(QStringLiteral("全选"), card);
    selectAllButton->setToolTip(QStringLiteral("一键勾选全部栏目"));
    auto *clearAllButton = createSmallButton(QStringLiteral("全不选"), card);
    clearAllButton->setToolTip(QStringLiteral("一键取消全部栏目勾选"));
    toolRow->addWidget(selectAllButton);
    toolRow->addWidget(clearAllButton);
    toolRow->addStretch();
    cardLayout->addLayout(toolRow);

    auto *wordGrid = new QGridLayout();
    wordGrid->setHorizontalSpacing(10);
    wordGrid->setVerticalSpacing(0);
    wordGrid->setColumnMinimumWidth(0, kGlobalLabelWidth);
    wordGrid->setColumnMinimumWidth(2, kGlobalLabelWidth);
    wordGrid->setColumnStretch(4, 1);

    auto *minLabel = createFieldLabel(QStringLiteral("最少"), card, "globalFieldLabel");
    minLabel->setAlignment(Qt::AlignRight | Qt::AlignVCenter);
    auto *maxLabel = createFieldLabel(QStringLiteral("最多"), card, "globalFieldLabel");
    maxLabel->setAlignment(Qt::AlignRight | Qt::AlignVCenter);
    m_globalWordMinSpin = createWordCountSpin(350, card);
    m_globalWordMaxSpin = createWordCountSpin(420, card);
    wordGrid->addWidget(minLabel, 0, 0);
    wordGrid->addWidget(m_globalWordMinSpin, 0, 1);
    wordGrid->addWidget(maxLabel, 0, 2);
    wordGrid->addWidget(m_globalWordMaxSpin, 0, 3);
    cardLayout->addLayout(wordGrid);

    m_wordCountErrorLabel = new QLabel(card);
    m_wordCountErrorLabel->setObjectName(QStringLiteral("errorHint"));
    m_wordCountErrorLabel->hide();
    cardLayout->addWidget(m_wordCountErrorLabel);

    auto *presetRow = new QHBoxLayout();
    presetRow->setSpacing(8);
    for (const QString &label :
         {QStringLiteral("350-420"), QStringLiteral("300-400"), QStringLiteral("250-400")}) {
        auto *btn = createPresetButton(label, card);
        btn->setProperty("preset", label);
        btn->setToolTip(QStringLiteral("将 %1 填入上方全局字数区间").arg(label));
        connect(btn, &QPushButton::clicked, this, &SectionSettingsDialog::applyWordPresetFromButton);
        presetRow->addWidget(btn);
    }
    auto *applyAllButton = createPresetButton(QStringLiteral("应用到全部栏目"), card, true);
    applyAllButton->setToolTip(QStringLiteral("将上方最少 / 最多字数同步至所有已勾选栏目"));
    connect(applyAllButton, &QPushButton::clicked, this, &SectionSettingsDialog::applyGlobalWordRangeToAll);
    presetRow->addWidget(applyAllButton);
    presetRow->addStretch();
    cardLayout->addLayout(presetRow);

    auto *logicHint = new QLabel(
        QStringLiteral("提示：快捷字数仅填充上方全局区间；「应用到全部栏目」同步至已勾选栏目"), card);
    logicHint->setObjectName(QStringLiteral("cardHint"));
    logicHint->setWordWrap(true);
    cardLayout->addWidget(logicHint);

    cardLayout->addWidget(createDivider(card));

    auto *sectionPanel = new QFrame(card);
    sectionPanel->setObjectName(QStringLiteral("sectionPanel"));
    auto *sectionGrid = new QGridLayout(sectionPanel);
    sectionGrid->setContentsMargins(4, 6, 4, 4);
    sectionGrid->setHorizontalSpacing(8);
    sectionGrid->setVerticalSpacing(8);
    sectionGrid->setColumnStretch(0, 1);
    sectionGrid->setColumnMinimumWidth(1, 32);
    sectionGrid->setColumnMinimumWidth(2, kWordSpinWidth);
    sectionGrid->setColumnMinimumWidth(3, 16);
    sectionGrid->setColumnMinimumWidth(4, kWordSpinWidth);

    auto *headerTitle = createFieldLabel(QStringLiteral("栏目名称"), sectionPanel, "sectionGridHeader");
    auto *headerWord = createFieldLabel(QStringLiteral("字数"), sectionPanel, "sectionGridHeader");
    headerWord->setAlignment(Qt::AlignRight | Qt::AlignVCenter);
    sectionGrid->addWidget(headerTitle, 0, 0, Qt::AlignLeft | Qt::AlignVCenter);
    sectionGrid->addWidget(headerWord, 0, 1, 1, 4, Qt::AlignRight | Qt::AlignVCenter);

    QList<SectionSettingState> initialStates = states;
    if (initialStates.isEmpty()) {
        for (const ReportSection &section : ReportSections::all()) {
            SectionSettingState state;
            state.key = section.key;
            state.label = section.label;
            state.checked = true;
            state.wordMin = section.wordMin;
            state.wordMax = section.wordMax;
            initialStates.append(state);
        }
    }

    int rowIndex = 1;
    for (const SectionSettingState &state : initialStates) {
        RowWidgets row;
        row.key = state.key;
        row.label = state.label;

        row.check = new QCheckBox(state.label, sectionPanel);
        row.check->setObjectName(QStringLiteral("sectionCheck"));
        row.check->setChecked(state.checked);

        auto *wordLabel = createFieldLabel(QStringLiteral("字数"), sectionPanel);
        wordLabel->setAlignment(Qt::AlignRight | Qt::AlignVCenter);
        row.minSpin = createWordCountSpin(state.wordMin, sectionPanel);
        auto *rangeLabel = createFieldLabel(QStringLiteral("~"), sectionPanel);
        rangeLabel->setAlignment(Qt::AlignCenter);
        row.maxSpin = createWordCountSpin(state.wordMax, sectionPanel);

        sectionGrid->addWidget(row.check, rowIndex, 0, Qt::AlignVCenter);
        sectionGrid->addWidget(wordLabel, rowIndex, 1, Qt::AlignRight | Qt::AlignVCenter);
        sectionGrid->addWidget(row.minSpin, rowIndex, 2);
        sectionGrid->addWidget(rangeLabel, rowIndex, 3, Qt::AlignCenter);
        sectionGrid->addWidget(row.maxSpin, rowIndex, 4);

        connect(row.minSpin, QOverload<int>::of(&QSpinBox::valueChanged), this, [this](int) {
            validateWordRangeUI();
        });
        connect(row.maxSpin, QOverload<int>::of(&QSpinBox::valueChanged), this, [this](int) {
            validateWordRangeUI();
        });

        sectionGrid->setRowMinimumHeight(rowIndex, 36);
        m_rows.append(row);
        ++rowIndex;
    }

    auto *scroll = new QScrollArea(card);
    scroll->setObjectName(QStringLiteral("sectionScroll"));
    scroll->setWidgetResizable(true);
    scroll->setFrameShape(QFrame::NoFrame);
    scroll->setHorizontalScrollBarPolicy(Qt::ScrollBarAlwaysOff);
    scroll->setWidget(sectionPanel);
    cardLayout->addWidget(scroll, 1);

    root->addWidget(card, 1);

    auto *buttonRow = new QHBoxLayout();
    buttonRow->setSpacing(10);
    buttonRow->addStretch();
    auto *cancelButton = createSmallButton(QStringLiteral("取消"), this);
    cancelButton->setObjectName(QStringLiteral("dialogCancelButton"));
    cancelButton->setFixedSize(100, 38);
    auto *okButton = createPrimaryButton(QStringLiteral("确定"), this);
    buttonRow->addWidget(cancelButton);
    buttonRow->addWidget(okButton);
    root->addLayout(buttonRow);

    connect(selectAllButton, &QPushButton::clicked, this, [this]() {
        for (const RowWidgets &row : m_rows) {
            row.check->setChecked(true);
        }
    });
    connect(clearAllButton, &QPushButton::clicked, this, [this]() {
        for (const RowWidgets &row : m_rows) {
            row.check->setChecked(false);
        }
    });
    connect(m_globalWordMinSpin, QOverload<int>::of(&QSpinBox::valueChanged), this, [this](int) {
        validateWordRangeUI();
    });
    connect(m_globalWordMaxSpin, QOverload<int>::of(&QSpinBox::valueChanged), this, [this](int) {
        validateWordRangeUI();
    });
    connect(okButton, &QPushButton::clicked, this, [this]() {
        validateWordRangeUI();
        if (m_wordCountErrorLabel->isVisible()) {
            return;
        }
        for (const RowWidgets &row : m_rows) {
            if (row.minSpin->value() > row.maxSpin->value()) {
                m_wordCountErrorLabel->setText(QStringLiteral("存在栏目最少字数大于最多字数，请调整"));
                m_wordCountErrorLabel->show();
                return;
            }
        }
        if (std::none_of(m_rows.cbegin(), m_rows.cend(), [](const RowWidgets &row) {
                return row.check->isChecked();
            })) {
            m_wordCountErrorLabel->setText(QStringLiteral("请至少勾选一个正文生成栏目"));
            m_wordCountErrorLabel->show();
            return;
        }
        accept();
    });
    connect(cancelButton, &QPushButton::clicked, this, &SectionSettingsDialog::reject);

    syncGlobalWordRangeFromRows();
    validateWordRangeUI();
}

QList<SectionSettingState> SectionSettingsDialog::states() const
{
    QList<SectionSettingState> result;
    result.reserve(m_rows.size());
    for (const RowWidgets &row : m_rows) {
        SectionSettingState state;
        state.key = row.key;
        state.label = row.label;
        state.checked = row.check->isChecked();
        state.wordMin = row.minSpin->value();
        state.wordMax = row.maxSpin->value();
        if (state.wordMin > state.wordMax) {
            qSwap(state.wordMin, state.wordMax);
        }
        result.append(state);
    }
    return result;
}

void SectionSettingsDialog::applyWordRangeToRows(int wordMin, int wordMax, bool checkedOnly)
{
    for (RowWidgets &row : m_rows) {
        if (checkedOnly && !row.check->isChecked()) {
            continue;
        }
        row.minSpin->blockSignals(true);
        row.maxSpin->blockSignals(true);
        row.minSpin->setValue(wordMin);
        row.maxSpin->setValue(wordMax);
        row.minSpin->blockSignals(false);
        row.maxSpin->blockSignals(false);
    }
    validateWordRangeUI();
}

void SectionSettingsDialog::applyWordPresetFromButton()
{
    const auto *button = qobject_cast<QPushButton *>(sender());
    if (!button) {
        return;
    }

    const QStringList parts = button->property("preset").toString().split(QLatin1Char('-'));
    if (parts.size() != 2) {
        return;
    }

    const int wordMin = parts.at(0).toInt();
    const int wordMax = parts.at(1).toInt();
    m_globalWordMinSpin->setValue(wordMin);
    m_globalWordMaxSpin->setValue(wordMax);
    validateWordRangeUI();
}

void SectionSettingsDialog::applyGlobalWordRangeToAll()
{
    int wordMin = m_globalWordMinSpin->value();
    int wordMax = m_globalWordMaxSpin->value();
    if (wordMin > wordMax) {
        qSwap(wordMin, wordMax);
        m_globalWordMinSpin->setValue(wordMin);
        m_globalWordMaxSpin->setValue(wordMax);
    }
    applyWordRangeToRows(wordMin, wordMax, true);
}

void SectionSettingsDialog::syncGlobalWordRangeFromRows()
{
    if (m_rows.isEmpty()) {
        return;
    }

    m_globalWordMinSpin->blockSignals(true);
    m_globalWordMaxSpin->blockSignals(true);
    m_globalWordMinSpin->setValue(m_rows.first().minSpin->value());
    m_globalWordMaxSpin->setValue(m_rows.first().maxSpin->value());
    m_globalWordMinSpin->blockSignals(false);
    m_globalWordMaxSpin->blockSignals(false);
}

void SectionSettingsDialog::validateWordRangeUI()
{
    const int minWords = m_globalWordMinSpin->value();
    const int maxWords = m_globalWordMaxSpin->value();
    const bool invalid = minWords > maxWords;

    m_globalWordMinSpin->setProperty("invalid", invalid);
    m_globalWordMaxSpin->setProperty("invalid", invalid);
    if (QStyle *style = m_globalWordMinSpin->style()) {
        style->unpolish(m_globalWordMinSpin);
        style->polish(m_globalWordMinSpin);
        style->unpolish(m_globalWordMaxSpin);
        style->polish(m_globalWordMaxSpin);
    }

    if (invalid) {
        m_wordCountErrorLabel->setText(QStringLiteral("最少字数不能大于最多字数"));
        m_wordCountErrorLabel->show();
    } else {
        m_wordCountErrorLabel->hide();
    }
}
