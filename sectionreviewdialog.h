#ifndef SECTIONREVIEWDIALOG_H
#define SECTIONREVIEWDIALOG_H

#include <QDialog>
#include <QString>

class QPlainTextEdit;

enum class SectionReviewAction
{
    Write,
    WriteAll,
    Regenerate,
    Skip
};

class SectionReviewDialog : public QDialog
{
    Q_OBJECT

public:
    explicit SectionReviewDialog(const QString &fileName,
                                 const QString &sectionLabel,
                                 const QString &content,
                                 QWidget *parent = nullptr,
                                 bool showBatchControls = false);

    SectionReviewAction action() const { return m_action; }
    QString content() const;

private:
    SectionReviewAction m_action = SectionReviewAction::Skip;
    QPlainTextEdit *m_contentEdit;
};

#endif // SECTIONREVIEWDIALOG_H
