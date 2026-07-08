#include "prompttemplates.h"

#include <QJsonArray>
#include <QJsonDocument>
#include <QJsonObject>
#include <QRegularExpression>
#include <QSettings>

namespace {

QVector<PromptTemplate> builtinTemplates()
{
    return {
        {QStringLiteral("自动模板"),
         QStringLiteral(
             "（自动模板：从 docx 读取实验目标、实验环境、实验内容/要求，"
             "自动生成完整写作提示词；字段为空时按实验名称补充默认要求。）"),
         false},

        {QStringLiteral("实验1：链表的应用（设计型）"),
         QStringLiteral(
             "实验名称：链表的应用（设计型）\n"
             "实验目标：熟悉链表的使用；熟悉链表的增删与访问。\n"
             "实验内容：构造一个链表，实现增、删和查找三个函数。\n"
             "实验环境：Windows 10/11，GCC 编译器。\n\n"
             "撰写要求（参照标准实验报告格式）：\n"
             "· 实验步骤：定义结点结构体 → 尾插法建表 → 实现增删查 → 主函数测试\n"
             "· 关键点：结点指针连接、删除时边界处理、查找遍历逻辑\n"
             "· 总结：第一人称，写对指针和链表操作的理解与收获"),
         false},

        {QStringLiteral("实验2：栈应用（设计型）"),
         QStringLiteral(
             "实验名称：栈应用（设计型）\n"
             "实验目标：熟悉栈的概念；熟悉入栈与出栈规则。\n"
             "实验内容：用顺序栈将十进制数转换为八进制数。\n"
             "实验环境：Windows 10/11，GCC 编译器。\n\n"
             "撰写要求：\n"
             "· 实验步骤：定义顺序栈 → 初始化 → 输入十进制数 → 除8取余入栈 → 出栈输出\n"
             "· 关键点：LIFO 特性、栈空判断、余数逆序输出\n"
             "· 总结：写对栈原理和进制转换应用的理解"),
         false},

        {QStringLiteral("实验3：图的应用（综合性）"),
         QStringLiteral(
             "实验名称：图的应用（综合性）\n"
             "实验目标：熟悉图的使用；熟悉 Dijkstra 算法。\n"
             "实验内容：根据有向带权图，用 Dijkstra 算法求从 A 点到各点最短路径。\n"
             "实验环境：Windows 10/11，GCC 编译器。\n\n"
             "撰写要求：\n"
             "· 实验步骤：图的建模与邻接矩阵 → 算法初始化 → 松弛更新 → 输出最短路径\n"
             "· 关键点：INF 防溢出、邻接矩阵构建、visited 数组与 dist 更新\n"
             "· 总结：写对 Dijkstra 算法和图存储的理解；附实验过程材料处留空"),
         false},

        {QStringLiteral("实验4：编写排序算法（综合性）"),
         QStringLiteral(
             "实验名称：编写排序算法（综合性）\n"
             "实验目标：熟悉排序算法；熟悉排序算法的时间复杂度。\n"
             "实验内容：随机生成数组，实现冒泡、归并、快速三种排序并比较。\n"
             "实验环境：Windows 10/11，GCC 编译器。\n\n"
             "撰写要求：\n"
             "· 实验步骤：生成随机数组 → 分别实现三种排序 → 输出结果对比\n"
             "· 关键点：数组拷贝保证公平、递归边界、分区 pivot 选择\n"
             "· 总结：比较三种算法效率与适用场景，写时间复杂度认识"),
         false},

        {QStringLiteral("通用实验报告（通用模板）"),
         QStringLiteral(
             "本次为数据结构课程实验报告撰写。\n"
             "报告模板包含：实验目标、实验环境、实验内容、教学实验报告正文四部分。\n"
             "正文须含：实验步骤、二、实验的关键点及解决方法、三、实验总结。\n"
             "实验目标/环境用编号条目；关键点每点含「解决方法：」；总结用第一人称。\n"
             "附实验过程材料处只写标题，不要生成大段代码。"),
         false},
    };
}

QString normalizeExperimentKey(const QString &experimentName)
{
    QString key = experimentName.trimmed();
    key.replace(QRegularExpression(QStringLiteral("[\\s\\u3000]+")), QString());
    return key;
}

} // namespace

QString PromptTemplates::generalTemplateName()
{
    return QStringLiteral("通用实验报告（通用模板）");
}

QString PromptTemplates::autoTemplateName()
{
    return QStringLiteral("自动模板");
}

bool PromptTemplates::isAutoTemplate(const QString &name)
{
    return name == autoTemplateName();
}

QString PromptTemplates::templateNameForExperiment(const QString &experimentName)
{
    const QString key = normalizeExperimentKey(experimentName);
    if (key.isEmpty()) {
        return generalTemplateName();
    }

    struct MatchRule
    {
        QStringList keywords;
        const char *templateName;
    };

    static const MatchRule rules[] = {
        {{"实验1", "报告1", "链表", "linkedlist", "linked"}, "实验1：链表的应用（设计型）"},
        {{"实验2", "报告2", "栈", "stack", "八进制", "进制转换"}, "实验2：栈应用（设计型）"},
        {{"实验3", "报告3", "dijkstra", "Dijkstra", "最短路径", "邻接矩阵", "图的应用"},
         "实验3：图的应用（综合性）"},
        {{"实验4", "报告4", "排序", "冒泡", "归并", "快速排序", "quicksort", "mergesort"},
         "实验4：编写排序算法（综合性）"},
    };

    auto matchesKeyword = [&](const QString &keyword) {
        return key.contains(keyword, Qt::CaseInsensitive) || experimentName.contains(keyword);
    };

    for (const MatchRule &rule : rules) {
        for (const QString &keyword : rule.keywords) {
            if (matchesKeyword(keyword)) {
                return QString::fromUtf8(rule.templateName);
            }
        }
    }

    if (key.contains(QStringLiteral("图"), Qt::CaseInsensitive)
        && !key.contains(QStringLiteral("图像"))) {
        return QStringLiteral("实验3：图的应用（综合性）");
    }

    return generalTemplateName();
}

QString PromptTemplates::contentForTemplateName(const QString &templateName)
{
    if (templateName.trimmed().isEmpty()) {
        return {};
    }

    for (const PromptTemplate &item : merged()) {
        if (item.name == templateName) {
            return item.content;
        }
    }
    return {};
}

QString extractLabeledLine(const QString &text, const QString &label)
{
    static const QRegularExpression pattern(
        QStringLiteral("%1\\s*[：:]\\s*([^\\n]+)").arg(QRegularExpression::escape(label)));
    const auto match = pattern.match(text);
    return match.hasMatch() ? match.captured(1).trimmed() : QString();
}

ExperimentRequirements PromptTemplates::requirementsForExperiment(const QString &experimentName)
{
    const QString templateContent = contentForTemplateName(templateNameForExperiment(experimentName));
    ExperimentRequirements requirements;
    if (templateContent.trimmed().isEmpty()) {
        return requirements;
    }

    requirements.goal = extractLabeledLine(templateContent, QStringLiteral("实验目标"));
    requirements.environment = extractLabeledLine(templateContent, QStringLiteral("实验环境"));
    requirements.content = extractLabeledLine(templateContent, QStringLiteral("实验内容"));
    return requirements;
}

QVector<PromptTemplate> PromptTemplates::builtin()
{
    return builtinTemplates();
}

bool PromptTemplates::isBuiltinName(const QString &name)
{
    for (const PromptTemplate &item : builtinTemplates()) {
        if (item.name == name) {
            return true;
        }
    }
    return false;
}

QVector<PromptTemplate> PromptTemplates::loadCustom()
{
    QSettings settings(QStringLiteral("SCJDesign"), QStringLiteral("实验报告撰写助手"));
    const QJsonDocument doc = QJsonDocument::fromJson(
        settings.value(QStringLiteral("customPromptTemplates")).toByteArray());
    if (!doc.isArray()) {
        return {};
    }

    QVector<PromptTemplate> templates;
    for (const QJsonValue &value : doc.array()) {
        const QJsonObject obj = value.toObject();
        const QString name = obj.value(QStringLiteral("name")).toString().trimmed();
        const QString content = obj.value(QStringLiteral("content")).toString().trimmed();
        if (name.isEmpty() || content.isEmpty()) {
            continue;
        }
        templates.push_back({name, content, true});
    }
    return templates;
}

void PromptTemplates::saveCustom(const QVector<PromptTemplate> &templates)
{
    QJsonArray array;
    for (const PromptTemplate &item : templates) {
        QJsonObject obj;
        obj.insert(QStringLiteral("name"), item.name);
        obj.insert(QStringLiteral("content"), item.content);
        array.append(obj);
    }

    QSettings settings(QStringLiteral("SCJDesign"), QStringLiteral("实验报告撰写助手"));
    settings.setValue(QStringLiteral("customPromptTemplates"),
                     QJsonDocument(array).toJson(QJsonDocument::Compact));
}

QVector<PromptTemplate> PromptTemplates::merged()
{
    QVector<PromptTemplate> templates = builtinTemplates();
    templates += loadCustom();
    return templates;
}
