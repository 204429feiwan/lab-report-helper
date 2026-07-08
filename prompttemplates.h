#ifndef PROMPTTEMPLATES_H
#define PROMPTTEMPLATES_H

#include <QString>
#include <QVector>

struct ExperimentRequirements
{
    QString goal;
    QString environment;
    QString content;
};

struct PromptTemplate
{
    QString name;
    QString content;
    bool custom = false;
};

class PromptTemplates
{
public:
    static QString generalTemplateName();
    static QString autoTemplateName();
    static bool isAutoTemplate(const QString &name);
    static QString templateNameForExperiment(const QString &experimentName);
    static QString contentForTemplateName(const QString &templateName);
    static ExperimentRequirements requirementsForExperiment(const QString &experimentName);
    static QVector<PromptTemplate> builtin();
    static QVector<PromptTemplate> loadCustom();
    static void saveCustom(const QVector<PromptTemplate> &templates);
    static QVector<PromptTemplate> merged();
    static bool isBuiltinName(const QString &name);
};

#endif // PROMPTTEMPLATES_H
