#include <QApplication>
#include <QFont>
#include <QMessageBox>
#include <QSslSocket>

#include "mainwindow.h"
#include "deepseekclient.h"
#include "docxhandler.h"

#include <QNetworkProxyFactory>

int main(int argc, char *argv[])
{
    QApplication app(argc, argv);
    app.setApplicationName(QStringLiteral("实验报告撰写助手"));
    app.setOrganizationName(QStringLiteral("SCJDesign"));

    QNetworkProxyFactory::setUseSystemConfiguration(true);

    QFont font = app.font();
    font.setFamily(QStringLiteral("Microsoft YaHei UI"));
    font.setPointSize(10);
    app.setFont(font);

    const QStringList args = QCoreApplication::arguments();
    if (args.contains(QStringLiteral("--docx-self-test"))) {
        const int option = args.indexOf(QStringLiteral("--docx-self-test"));
        if (option + 2 >= args.size()) {
            return 64;
        }
        DocxReportInfo info;
        QString error;
        if (!DocxHandler::readReportInfo(args.at(option + 1), info, error) || info.previewText.trimmed().isEmpty()) {
            return 1;
        }
        if (!DocxHandler::writeSectionContent(args.at(option + 1),
                                              QStringLiteral("实验步骤"),
                                              QStringLiteral("回归测试写入内容：已验证安全保存。"),
                                              error)) {
            return 2;
        }
        DocxReportInfo chineseInfo;
        if (!DocxHandler::readReportInfo(args.at(option + 2), chineseInfo, error)
            || chineseInfo.previewText.trimmed().isEmpty()) {
            return 3;
        }
        DocxReportInfo missingInfo;
        if (DocxHandler::readReportInfo(QStringLiteral("Z:/does-not-exist.docx"), missingInfo, error)) {
            return 4;
        }
        for (int invalidIndex = option + 3; invalidIndex < args.size(); ++invalidIndex) {
            DocxReportInfo invalidInfo;
            if (DocxHandler::readReportInfo(args.at(invalidIndex), invalidInfo, error)) {
                return 7;
            }
        }

        return 0;
    }
    if (args.contains(QStringLiteral("--api-self-test"))) {
        DeepSeekClient client;
        QString error;
        if (client.testConnection(QStringLiteral("https://api.deepseek.com/chat/completions"), QString(), error)
            || error.isEmpty()) {
            return 5;
        }
        if (client.testConnection(QStringLiteral("file:///invalid"), QStringLiteral("sk-test"), error)
            || error.isEmpty()) {
            return 6;
        const int testUrlIndex = args.indexOf(QStringLiteral("--api-self-test")) + 1;
        if (testUrlIndex < args.size() && args.at(testUrlIndex).startsWith(QStringLiteral("http"))) {
            if (client.testConnection(args.at(testUrlIndex), QStringLiteral("sk-test"), error) || error.isEmpty()) {
                return 8;
            }
        }

        }
        return 0;
    }

    MainWindow window;
    window.show();

    if (!QSslSocket::supportsSsl()) {
        QMessageBox::warning(
            &window,
            QStringLiteral("TLS 未就绪"),
            QStringLiteral(
                "当前程序未加载 TLS 插件，HTTPS 请求将失败。\n\n"
                "解决方法：\n"
                "1. 在 CLion 中重新 Build 项目\n"
                "2. 确认 exe 同目录存在 plugins/tls/qschannelbackend.dll\n"
                "3. 或手动运行 windeployqt 部署 Qt 依赖"));
    }

    return QApplication::exec();
}
