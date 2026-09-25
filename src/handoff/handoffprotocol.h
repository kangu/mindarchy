#pragma once

#include <QByteArrayView>
#include <QDateTime>
#include <QJsonObject>
#include <QString>
#include <QVector>

namespace mindarchy {

enum class HandoffEventType { Started, Progress, Completed, Cancelled };

struct HandoffNode {
    QString key;
    QString parentKey;
    QString text;
    QString status;
};

struct HandoffEvent {
    QString sessionId;
    QString eventId;
    qint64 sequence = 0;
    HandoffEventType type = HandoffEventType::Started;
    QDateTime timestamp;
    QString projectName;
    QString repository;
    QString branch;
    QString taskTitle;
    QString requestSummary;
    QVector<HandoffNode> nodes;
    QJsonObject review;
};

bool parseHandoffEvent(QByteArrayView json, HandoffEvent *event, QString *error);
QJsonObject handoffAcknowledgement(const QString &sessionId, qint64 sequence,
                                   const QString &status, const QString &error = {});

} // namespace mindarchy
