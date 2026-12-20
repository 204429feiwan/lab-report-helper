#include "deepseekclient.h"

#include <QEventLoop>
#include <QJsonArray>
#include <QJsonDocument>
#include <QJsonObject>
#include <QJsonParseError>
#include <QNetworkAccessManager>
#include <QNetworkProxyFactory>
#include <QNetworkReply>
#include <QNetworkRequest>
#include <QRegularExpression>
#include <QSslSocket>
#include <QTimer>
#include <QUrl>

namespace {

bool validateApiInputs(const QString &apiUrl, const QString &apiKey, QString &error)
{
    const QString trimmedUrl = apiUrl.trimmed();
    if (trimmedUrl.isEmpty()) {
        error = QStringLiteral("API 地址不能为空");
        return false;
    }

    const QUrl url(trimmedUrl);
    if (!url.isValid() || url.scheme().isEmpty() || url.host().isEmpty())
    {
        error = QStringLiteral("API 地址格式无效");
        return false;
    }

    if (url.scheme() != QStringLiteral("http") && url.scheme() != QStringLiteral("https")) {
        error = QStringLiteral("API 地址仅支持 http 或 https 协议");
        return false;
    }

    if (url.scheme() == QStringLiteral("https") && !QSslSocket::supportsSsl()) {
        error = QStringLiteral(
            "HTTPS 不可用：未检测到 TLS 后端。\n"
            "请重新编译项目，并确认程序目录下存在 plugins/tls/qschannelbackend.dll");
        return false;
    }

    if (apiKey.trimmed().isEmpty()) {
        error = QStringLiteral("DeepSeek API Key 不能为空");
        return false;
    }

    return true;
}

QString sanitizeAiContent(const QString &content)
{
    QString cleaned = content.trimmed();
    if (cleaned.startsWith(QStringLiteral("```"))) {
        const int firstNewline = cleaned.indexOf(QLatin1Char('\n'));
        if (firstNewline >= 0) {
            cleaned = cleaned.mid(firstNewline + 1);
        }
        if (cleaned.endsWith(QStringLiteral("```"))) {
            cleaned.chop(3);
        }
        cleaned = cleaned.trimmed();
    }

    cleaned.replace(QRegularExpression(QStringLiteral("```[\\s\\S]*?```")), QString());
    cleaned.replace(QRegularExpression(QStringLiteral("\\*\\*([^*\\n]+)\\*\\*")), QStringLiteral("\\1"));
    cleaned.replace(QRegularExpression(QStringLiteral("(?<!\\*)\\*([^*\\n]+)\\*(?!\\*)")), QStringLiteral("\\1"));
    cleaned.replace(QRegularExpression(QStringLiteral("(?m)^#{1,6}\\s*")), QString());
    cleaned.replace(QRegularExpression(QStringLiteral("(?m)^[-*+]\\s+")), QString());
    return cleaned.trimmed();
}

QString formatNetworkError(QNetworkReply *reply)
{
    const QString host = reply->url().host();
    const QString detail = reply->errorString();

    switch (reply->error()) {
    case QNetworkReply::HostNotFoundError:
        return QStringLiteral(
                   "无法解析 API 域名「%1」。\n\n"
                   "请依次检查：\n"
                   "1. 电脑是否已正常联网\n"
                   "2. 浏览器能否访问 https://api.deepseek.com\n"
                   "3. 若使用校园网/代理/VPN，请先在系统中配置代理（程序会自动读取系统代理）\n"
                   "4. API 地址是否为：https://api.deepseek.com/chat/completions")
            .arg(host.isEmpty() ? QStringLiteral("api.deepseek.com") : host);
    case QNetworkReply::ConnectionRefusedError:
    case QNetworkReply::TimeoutError:
        return QStringLiteral("连接 API 超时或被拒绝：%1\n请检查网络、防火墙或代理设置").arg(detail);
    case QNetworkReply::SslHandshakeFailedError:
        return QStringLiteral(
            "HTTPS 握手失败：%1\n请确认 exe 目录下存在 plugins/tls/qschannelbackend.dll，并重新 Build 项目")
            .arg(detail);
    default:
        break;
    }

    return QStringLiteral("API 请求失败：%1").arg(detail);
}

} // namespace

DeepSeekClient::DeepSeekClient(QObject *parent)
    : QObject(parent)
    , m_manager(new QNetworkAccessManager(this))
{
    QNetworkProxyFactory::setUseSystemConfiguration(true);
    m_manager->setTransferTimeout(90000);
}

QString DeepSeekClient::postChatCompletion(const QString &apiUrl,
                                           const QString &apiKey,
                                           const QJsonObject &payload,
                                           QString &error) const
{
    if (!validateApiInputs(apiUrl, apiKey, error)) {
        return {};
    }

    const QUrl url(apiUrl.trimmed());
    QNetworkRequest request(url);
    request.setHeader(QNetworkRequest::ContentTypeHeader, QStringLiteral("application/json"));
    request.setRawHeader("Authorization", QByteArray("Bearer ") + apiKey.trimmed().toUtf8());
    request.setAttribute(QNetworkRequest::RedirectPolicyAttribute,
                         QNetworkRequest::NoLessSafeRedirectPolicy);

    QNetworkReply *reply = m_manager->post(request, QJsonDocument(payload).toJson(QJsonDocument::Compact));

    QEventLoop loop;
    QTimer timer;
    timer.setSingleShot(true);
    QObject::connect(&timer, &QTimer::timeout, &loop, &QEventLoop::quit);
    QObject::connect(reply, &QNetworkReply::finished, &loop, &QEventLoop::quit);
    timer.start(90000);
    loop.exec();

    const QByteArray responseBody = reply->readAll();

    if (!timer.isActive()) {
        reply->abort();
        error = QStringLiteral("API 请求超时");
        reply->deleteLater();
        return {};
    }

    if (reply->error() != QNetworkReply::NoError) {
        const QJsonDocument errDoc = QJsonDocument::fromJson(responseBody);
        const QString apiError = errDoc.object()
                                       .value(QStringLiteral("error"))
                                       .toObject()
                                       .value(QStringLiteral("message"))
                                       .toString();
        error = apiError.isEmpty() ? formatNetworkError(reply) : apiError;
        reply->deleteLater();
        return {};
    }

    reply->deleteLater();

    QJsonParseError parseError;
    const QJsonDocument doc = QJsonDocument::fromJson(responseBody, &parseError);
    if (parseError.error != QJsonParseError::NoError || !doc.isObject()) {
        error = QStringLiteral("API 返回了无效 JSON：%1").arg(parseError.errorString());
        return {};
    }
    const QJsonArray choices = doc.object().value(QStringLiteral("choices")).toArray();
    if (choices.isEmpty()) {
        const QString apiError = doc.object().value(QStringLiteral("error"))
                                     .toObject()
                                     .value(QStringLiteral("message"))
                                     .toString();
        error = apiError.isEmpty() ? QStringLiteral("API 返回内容为空") : apiError;
        return {};
    }

    const QString content = choices.first()
                                .toObject()
                                .value(QStringLiteral("message"))
                                .toObject()
                                .value(QStringLiteral("content"))
                                .toString()
                                .trimmed();
    if (content.isEmpty()) {
        error = QStringLiteral("API 返回缺少 message.content 或内容为空");
    }
    return content;
}

QString DeepSeekClient::generateSectionContent(const QString &apiUrl,
                                               const QString &apiKey,
                                               const QString &prompt,
                                               const QString &sectionLabel,
                                               const QString &sectionDescription,
                                               const QString &existingContent,
                                               const QString &studentNotes,
                                               const QString &reportContext,
                                               int wordMin,
                                               int wordMax,
                                               QString &error)
{
    QString notesBlock;
    if (!studentNotes.trimmed().isEmpty()) {
        notesBlock = QStringLiteral("学生补充笔记/实验数据：\n%1\n\n").arg(studentNotes.trimmed());
    }

    QString existingBlock;
    if (!existingContent.trimmed().isEmpty()) {
        existingBlock = QStringLiteral("该栏目已有内容（可在其基础上完善或改写）：\n%1\n\n")
                            .arg(existingContent.trimmed());
    }

    QString contextBlock;
    if (!reportContext.trimmed().isEmpty()) {
        const QString trimmed =
            reportContext.length() > 8000 ? reportContext.left(8000) + QStringLiteral("\n……（已截断）")
                                          : reportContext;
        contextBlock = QStringLiteral("报告其他部分摘要：\n%1\n\n").arg(trimmed);
    }

    QString structureBlock;
    if (sectionLabel == QStringLiteral("实验步骤")) {
        structureBlock = QStringLiteral(
            "只撰写「实验步骤」部分。\n"
            "第一行标题：实验步骤\n"
            "用「1. …」「2. …」或短标题+段落描述定义、实现、测试等步骤。\n"
            "不要写实验目标、实验环境、实验内容，不要写关键点和总结。\n\n");
    } else if (sectionLabel == QStringLiteral("二、实验的关键点及解决方法")) {
        structureBlock = QStringLiteral(
            "只撰写「二、实验的关键点及解决方法」部分。\n"
            "第一行标题：二、实验的关键点及解决方法\n"
            "每点格式：\n"
            "1. 关键点名称\n"
            "问题描述\n"
            "解决方法：\n"
            "具体做法\n"
            "不要写实验步骤和总结，不要写目标/环境/内容。\n\n");
    } else if (sectionLabel == QStringLiteral("三、实验总结")) {
        structureBlock = QStringLiteral(
            "只撰写「三、实验总结」部分。\n"
            "第一行标题：三、实验总结\n"
            "2~3段第一人称总结；最后单独一行：附实验过程材料\n"
            "不要生成 C 语言代码，不要写步骤和关键点，不要写目标/环境/内容。\n\n");
    } else if (sectionLabel == QStringLiteral("教学实验报告正文")) {
        structureBlock = QStringLiteral(
            "正文结构（参照人工完成的优秀报告，纯文本，禁止 markdown）：\n\n"
            "【第一节】标题单独一行：实验步骤\n"
            "  用「1. …」「2. …」或短标题+段落，描述定义结构、实现功能、测试等步骤，约350~420字。\n\n"
            "【第二节】标题单独一行：二、实验的关键点及解决方法\n"
            "  每点格式：\n"
            "  1. 关键点名称\n"
            "  问题描述\n"
            "  解决方法：\n"
            "  具体做法\n"
            "  约350~420字，2~3个关键点。\n\n"
            "【第三节】标题单独一行：三、实验总结\n"
            "  2~3段第一人称总结（约250~400字），写收获与理解。\n"
            "  最后单独一行：附实验过程材料\n"
            "  （不要生成 C 语言代码，代码由学生自行粘贴）\n\n");
    }

    QString formatRule;
    if (sectionLabel == QStringLiteral("实验步骤") || sectionLabel == QStringLiteral("二、实验的关键点及解决方法")
        || sectionLabel == QStringLiteral("三、实验总结") || sectionLabel == QStringLiteral("教学实验报告正文")) {
        formatRule = QStringLiteral("4. 只输出当前栏目内容，不要重复写其他栏目\n");
    } else {
        formatRule = QStringLiteral("4. 语言简洁，直接描述实验任务\n");
    }

    const QString titleRule = formatRule
        + QStringLiteral("5. 不要生成实验目标、实验环境、实验内容；禁止 markdown\n");

    const QString userMessage = QStringLiteral(
                                  "实验说明/要求：\n%1\n\n"
                                  "%2"
                                  "%3"
                                  "%4"
                                  "%5"
                                  "请协助学生撰写实验报告中的「%6」部分。\n"
                                  "栏目说明：%7\n\n"
                                  "写作要求：\n"
                                  "1. 以第一人称学生口吻撰写，语言规范、条理清晰\n"
                                  "2. 结合实验说明与已有内容，内容具体、可落地\n"
                                  "3. 字数约 %8~%9 字\n"
                                  "%10"
                                  "6. 只输出该栏目的正文内容")
                                  .arg(prompt.trimmed(),
                                       notesBlock,
                                       existingBlock,
                                       contextBlock,
                                       structureBlock,
                                       sectionLabel,
                                       sectionDescription,
                                       QString::number(wordMin),
                                       QString::number(wordMax),
                                       titleRule);

    QJsonObject payload;
    payload.insert(QStringLiteral("model"), QStringLiteral("deepseek-chat"));
    payload.insert(QStringLiteral("messages"),
                   QJsonArray{
                       QJsonObject{
                           {QStringLiteral("role"), QStringLiteral("system")},
                           {QStringLiteral("content"),
                            QStringLiteral("你是实验报告写作助手，帮助学生完成规范的实验报告正文。"
                                           "输出必须是纯文本，禁止使用任何 markdown 语法。")},
                       },
                       QJsonObject{
                           {QStringLiteral("role"), QStringLiteral("user")},
                           {QStringLiteral("content"), userMessage},
                       },
                   });
    payload.insert(QStringLiteral("temperature"), 0.65);

    const QString content = postChatCompletion(apiUrl, apiKey, payload, error);
    if (content.isEmpty()) {
        return {};
    }

    return sanitizeAiContent(content);
}

bool DeepSeekClient::testConnection(const QString &apiUrl, const QString &apiKey, QString &error)
{
    QJsonObject payload;
    payload.insert(QStringLiteral("model"), QStringLiteral("deepseek-chat"));
    payload.insert(QStringLiteral("messages"),
                   QJsonArray{
                       QJsonObject{
                           {QStringLiteral("role"), QStringLiteral("user")},
                           {QStringLiteral("content"), QStringLiteral("ping")},
                       },
                   });
    payload.insert(QStringLiteral("max_tokens"), 8);

    const QString result = postChatCompletion(apiUrl, apiKey, payload, error);
    if (!result.isEmpty()) {
        error.clear();
        return true;
    }
    return false;
}
