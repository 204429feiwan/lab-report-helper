#include "sectionreviewdialog.h"

#include <QFrame>
#include <QHBoxLayout>
#include <QLabel>
#include <QPlainTextEdit>
#include <QPushButton>
#include <QVBoxLayout>

SectionReviewDialog::SectionReviewDialog(const QString &fileName,
                                         const QString &sectionLabel,
                                         const QString &content,
                                         QWidget *parent,
                                         bool showBatchControls)
    : QDialog(parent)
{
    setObjectName(QStringLiteral("reviewDialog"));
    setWindowTitle(QStringLiteral("内容预览"));
    setModal(true);
    resize(620, 460);

    auto *root = new QVBoxLayout(this);
    root->setContentsMargins(18, 18, 18, 18);
    root->setSpacing(14);

    auto *card = new QFrame(this);
    card->setObjectName(QStringLiteral("reviewCard"));
    auto *cardLayout = new QVBoxLayout(card);
    cardLayout->setContentsMargins(15, 15, 15, 15);
    cardLayout->setSpacing(10);

    auto *fileLabel = new QLabel(QStringLiteral("文件：%1").arg(fileName), card);
    fileLabel->setObjectName(QStringLiteral("paramTitle"));
    auto *sectionLabelWidget = new QLabel(QStringLiteral("栏目：%1").arg(sectionLabel), card);
    sectionLabelWidget->setObjectName(QStringLiteral("paramDesc"));
    auto *hintLabel = new QLabel(QStringLiteral("请确认 AI 生成的内容，可手动修改后再写入文档。"), card);
    hintLabel->setObjectName(QStringLiteral("cardHint"));

    m_contentEdit = new QPlainTextEdit(card);
    m_contentEdit->setObjectName(QStringLiteral("reviewCommentEdit"));
    m_contentEdit->setPlainText(content);
    m_contentEdit->setMinimumHeight(240);

    cardLayout->addWidget(fileLabel);
    cardLayout->addWidget(sectionLabelWidget);
    cardLayout->addWidget(hintLabel);
    cardLayout->addWidget(m_contentEdit);
    root->addWidget(card, 1);

    auto *buttonLayout = new QHBoxLayout();
    buttonLayout->setSpacing(10);

    auto *writeButton = new QPushButton(QStringLiteral("写入文档"), this);
    writeButton->setObjectName(QStringLiteral("writeButton"));
    auto *writeAllButton = new QPushButton(QStringLiteral("一键写入"), this);
    writeAllButton->setObjectName(QStringLiteral("batchControlButton"));
    writeAllButton->setVisible(showBatchControls);
    writeAllButton->setToolTip(QStringLiteral("写入当前内容，并对剩余栏目自动写入"));
    auto *regenButton = new QPushButton(QStringLiteral("重新生成"), this);
    regenButton->setObjectName(QStringLiteral("regenButton"));
    auto *skipButton = new QPushButton(QStringLiteral("跳过"), this);
    skipButton->setObjectName(QStringLiteral("skipButton"));

    buttonLayout->addWidget(writeButton, 1);
    if (showBatchControls) {
        buttonLayout->addWidget(writeAllButton, 1);
    }
    buttonLayout->addWidget(regenButton, 1);
    buttonLayout->addWidget(skipButton, 1);
    root->addLayout(buttonLayout);

    connect(writeButton, &QPushButton::clicked, this, [this]() {
        m_action = SectionReviewAction::Write;
        accept();
    });
    connect(writeAllButton, &QPushButton::clicked, this, [this]() {
        m_action = SectionReviewAction::WriteAll;
        accept();
    });
    connect(regenButton, &QPushButton::clicked, this, [this]() {
        m_action = SectionReviewAction::Regenerate;
        accept();
    });
    connect(skipButton, &QPushButton::clicked, this, [this]() {
        m_action = SectionReviewAction::Skip;
        reject();
    });
}

QString SectionReviewDialog::content() const
{
    return m_contentEdit->toPlainText().trimmed();
}
