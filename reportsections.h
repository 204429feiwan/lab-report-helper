#ifndef REPORTSECTIONS_H
#define REPORTSECTIONS_H

#include <QString>
#include <QVector>

struct ReportSection
{
    QString key;
    QString label;
    QString description;
    int wordMin = 80;
    int wordMax = 200;
};

class ReportSections
{
public:
    static QVector<ReportSection> all();
    static ReportSection findByKey(const QString &key);
    static int bodyPartIndexForKey(const QString &key);
    static QString markerForLabel(const QString &label);
    static QString bodyPartTitle(int partIndex);
    static int bodyPartCount();
};

#endif // REPORTSECTIONS_H
