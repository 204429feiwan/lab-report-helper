#ifndef DOCXHANDLER_H
#define DOCXHANDLER_H

#include <QByteArray>
#include <QString>
#include <QVector>

struct DocxReportInfo
{
    QString studentName;
    QString studentId;
    QString className;
    QString experimentName;
    QString experimentDate;
    QString teacherName;
    QString experimentGoal;
    QString experimentEnvironment;
    QString experimentContent;
    QString previewText;
};

struct ReportFontStyle
{
    QString family = QStringLiteral("宋体");
    int sizePt = 12;
};

struct DocxPreviewImage
{
    QString name;
    QByteArray data;
};

class DocxHandler
{
public:
    static bool readReportInfo(const QString &filePath, DocxReportInfo &info, QString &error);
    static QVector<DocxPreviewImage> extractPreviewImages(const QString &filePath, QString &error);
    static QString extractSectionContent(const QString &filePath, const QString &sectionLabel, QString &error);
    static QString extractBodyPartContent(const QString &filePath, int partIndex, QString &error);
    static bool writeSectionContent(const QString &filePath,
                                    const QString &sectionLabel,
                                    const QString &content,
                                    QString &error,
                                    const ReportFontStyle &style = ReportFontStyle());
    static bool writeBodyPartContent(const QString &filePath,
                                     int partIndex,
                                     const QString &content,
                                     QString &error,
                                     const ReportFontStyle &style = ReportFontStyle());
    static QString buildAutoPromptFromReport(const DocxReportInfo &info);
    static bool writeStudentInfo(const QString &filePath,
                                 const QString &className,
                                 const QString &studentId,
                                 const QString &studentName,
                                 QString &error,
                                 const ReportFontStyle &style = ReportFontStyle());
};

#endif // DOCXHANDLER_H
