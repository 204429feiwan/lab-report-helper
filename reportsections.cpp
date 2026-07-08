#include "reportsections.h"

QVector<ReportSection> ReportSections::all()
{
    return {
        {QStringLiteral("body_step"),
         QStringLiteral("实验步骤"),
         QStringLiteral("根据文档中的实验目标、环境、题目要求，撰写具体操作步骤（约350~420字）"),
         350,
         420},
        {QStringLiteral("body_key"),
         QStringLiteral("二、实验的关键点及解决方法"),
         QStringLiteral("结合实验过程，写2~3个关键点，每点含「解决方法：」（约350~420字）"),
         350,
         420},
        {QStringLiteral("body_summary"),
         QStringLiteral("三、实验总结"),
         QStringLiteral("2~3段第一人称总结（约250~400字），末尾单独一行「附实验过程材料」，不写代码"),
         250,
         400},
    };
}

ReportSection ReportSections::findByKey(const QString &key)
{
    for (const ReportSection &section : all()) {
        if (section.key == key) {
            return section;
        }
    }
    return {};
}

int ReportSections::bodyPartIndexForKey(const QString &key)
{
    if (key == QStringLiteral("body_step")) {
        return 0;
    }
    if (key == QStringLiteral("body_key")) {
        return 1;
    }
    if (key == QStringLiteral("body_summary")) {
        return 2;
    }
    return -1;
}

QString ReportSections::markerForLabel(const QString &label)
{
    return QStringLiteral("【%1】").arg(label);
}

QString ReportSections::bodyPartTitle(int partIndex)
{
    switch (partIndex) {
    case 0:
        return QStringLiteral("实验步骤");
    case 1:
        return QStringLiteral("二、实验的关键点及解决方法");
    case 2:
        return QStringLiteral("三、实验总结");
    default:
        return {};
    }
}

int ReportSections::bodyPartCount()
{
    return 3;
}
