#ifndef DEEPSEEKCLIENT_H
#define DEEPSEEKCLIENT_H

#include <QObject>
#include <QString>

class QJsonObject;
class QNetworkAccessManager;

class DeepSeekClient : public QObject
{
    Q_OBJECT

public:
    explicit DeepSeekClient(QObject *parent = nullptr);

    QString generateSectionContent(const QString &apiUrl,
                                   const QString &apiKey,
                                   const QString &prompt,
                                   const QString &sectionLabel,
                                   const QString &sectionDescription,
                                   const QString &existingContent,
                                   const QString &studentNotes,
                                   const QString &reportContext,
                                   int wordMin,
                                   int wordMax,
                                   QString &error);

    bool testConnection(const QString &apiUrl, const QString &apiKey, QString &error);

private:
    QString postChatCompletion(const QString &apiUrl,
                               const QString &apiKey,
                               const QJsonObject &payload,
                               QString &error) const;

    QNetworkAccessManager *m_manager;
};

#endif // DEEPSEEKCLIENT_H
