#include "handoffprotocol.h"

#include <QJsonArray>
#include <QJsonDocument>
#include <QJsonParseError>
#include <QSet>

namespace mindarchy {
namespace {
constexpr qsizetype MaxEventBytes = 256 * 1024;
constexpr qsizetype MaxTextBytes = 16 * 1024;
constexpr int MaxNodes = 128;
const QSet<QString> SectionKeys = {
    QStringLiteral("section.summary"), QStringLiteral("section.progress"),
    QStringLiteral("section.review"), QStringLiteral("section.changes"),
    QStringLiteral("section.validation"), QStringLiteral("section.risks"),
    QStringLiteral("section.followups")
};

bool fail(QString *error, const QString &message)
{
    if (error)
        *error = message;
    return false;
}

bool boundedString(const QJsonObject &object, const char *key, QString *value,
                   bool required, QString *error)
{
    const QString name = QString::fromLatin1(key);
    const QJsonValue raw = object.value(name);
    if (raw.isUndefined() && !required) {
        value->clear();
        return true;
    }
    if (!raw.isString())
        return fail(error, name + QStringLiteral(" must be a string"));
    *value = raw.toString();
    if ((required && value->trimmed().isEmpty()) || value->toUtf8().size() > MaxTextBytes)
        return fail(error, name + QStringLiteral(" is empty or too long"));
    return true;
}

bool onlyKeys(const QJsonObject &object, const QSet<QString> &allowed, QString *error)
{
    for (auto it = object.begin(); it != object.end(); ++it) {
        if (!allowed.contains(it.key()))
            return fail(error, QStringLiteral("unsupported field: ") + it.key());
    }
    return true;
}

bool validNodes(const QJsonValue &rawNodes, QVector<HandoffNode> *nodes, QString *error)
{
    if (!rawNodes.isArray())
        return fail(error, QStringLiteral("nodes must be an array"));
    const QJsonArray array = rawNodes.toArray();
    if (array.size() > MaxNodes)
        return fail(error, QStringLiteral("too many nodes"));

    QSet<QString> keys;
    for (const QJsonValue &value : array) {
        if (!value.isObject())
            return fail(error, QStringLiteral("each node must be an object"));
        const QJsonObject object = value.toObject();
        if (!onlyKeys(object, {QStringLiteral("key"), QStringLiteral("parentKey"),
                               QStringLiteral("text"), QStringLiteral("status")}, error))
            return false;
        HandoffNode node;
        if (!boundedString(object, "key", &node.key, true, error)
            || !boundedString(object, "parentKey", &node.parentKey, true, error)
            || !boundedString(object, "text", &node.text, true, error)
            || !boundedString(object, "status", &node.status, false, error))
            return false;
        if (node.key.toUtf8().size() > 128 || node.parentKey.toUtf8().size() > 128)
            return fail(error, QStringLiteral("node key is too long"));
        if (keys.contains(node.key))
            return fail(error, QStringLiteral("duplicate node key: ") + node.key);
        keys.insert(node.key);
        nodes->append(std::move(node));
    }

    QHash<QString, QString> parents;
    for (const HandoffNode &node : *nodes)
        parents.insert(node.key, node.parentKey);
    for (const HandoffNode &node : *nodes) {
        if (!SectionKeys.contains(node.parentKey) && !keys.contains(node.parentKey))
            return fail(error, QStringLiteral("unknown parent key: ") + node.parentKey);
        QSet<QString> seen{node.key};
        QString parent = node.parentKey;
        while (parents.contains(parent)) {
            if (seen.contains(parent))
                return fail(error, QStringLiteral("node parent cycle"));
            seen.insert(parent);
            parent = parents.value(parent);
        }
    }
    return true;
}
} // namespace

bool parseHandoffEvent(QByteArrayView json, HandoffEvent *event, QString *error)
{
    if (error)
        error->clear();
    if (!event)
        return fail(error, QStringLiteral("event output is required"));
    if (json.size() > MaxEventBytes)
        return fail(error, QStringLiteral("event exceeds 256 KiB"));
    QJsonParseError parseError;
    const QByteArray bytes(json.data(), json.size());
    const QJsonDocument document = QJsonDocument::fromJson(bytes, &parseError);
    if (parseError.error != QJsonParseError::NoError || !document.isObject())
        return fail(error, QStringLiteral("event must be a valid JSON object"));

    const QJsonObject root = document.object();
    const QSet<QString> allowed = {QStringLiteral("protocol"), QStringLiteral("sessionId"),
        QStringLiteral("eventId"), QStringLiteral("sequence"), QStringLiteral("type"),
        QStringLiteral("timestamp"), QStringLiteral("project"), QStringLiteral("task"),
        QStringLiteral("nodes"), QStringLiteral("review")};
    if (!onlyKeys(root, allowed, error))
        return false;
    if (root.value(QStringLiteral("protocol")).toString() != QStringLiteral("mindarchy.handoff.v1"))
        return fail(error, QStringLiteral("unsupported protocol"));

    HandoffEvent parsed;
    if (!boundedString(root, "sessionId", &parsed.sessionId, true, error)
        || !boundedString(root, "eventId", &parsed.eventId, true, error))
        return false;
    if (parsed.sessionId.toUtf8().size() > 128 || parsed.eventId.toUtf8().size() > 128)
        return fail(error, QStringLiteral("sessionId or eventId is too long"));
    const QJsonValue sequence = root.value(QStringLiteral("sequence"));
    if (!sequence.isDouble() || sequence.toDouble() < 1 || sequence.toDouble() != qint64(sequence.toDouble()))
        return fail(error, QStringLiteral("sequence must be a positive integer"));
    parsed.sequence = qint64(sequence.toDouble());
    const QString type = root.value(QStringLiteral("type")).toString();
    if (type == QStringLiteral("session.started")) parsed.type = HandoffEventType::Started;
    else if (type == QStringLiteral("session.progress")) parsed.type = HandoffEventType::Progress;
    else if (type == QStringLiteral("session.completed")) parsed.type = HandoffEventType::Completed;
    else if (type == QStringLiteral("session.cancelled")) parsed.type = HandoffEventType::Cancelled;
    else return fail(error, QStringLiteral("unsupported event type"));

    QString timestamp;
    if (!boundedString(root, "timestamp", &timestamp, true, error))
        return false;
    parsed.timestamp = QDateTime::fromString(timestamp, Qt::ISODateWithMs);
    if (!parsed.timestamp.isValid())
        parsed.timestamp = QDateTime::fromString(timestamp, Qt::ISODate);
    if (!parsed.timestamp.isValid())
        return fail(error, QStringLiteral("timestamp must be ISO 8601"));

    const QJsonValue project = root.value(QStringLiteral("project"));
    if (!project.isUndefined()) {
        if (!project.isObject() || !onlyKeys(project.toObject(), {QStringLiteral("name"), QStringLiteral("repository"), QStringLiteral("branch")}, error))
            return false;
        const QJsonObject value = project.toObject();
        if (!boundedString(value, "name", &parsed.projectName, false, error)
            || !boundedString(value, "repository", &parsed.repository, false, error)
            || !boundedString(value, "branch", &parsed.branch, false, error))
            return false;
    }
    const QJsonValue task = root.value(QStringLiteral("task"));
    if (!task.isUndefined()) {
        if (!task.isObject() || !onlyKeys(task.toObject(), {QStringLiteral("title"), QStringLiteral("requestSummary")}, error))
            return false;
        const QJsonObject value = task.toObject();
        if (!boundedString(value, "title", &parsed.taskTitle, false, error)
            || !boundedString(value, "requestSummary", &parsed.requestSummary, false, error))
            return false;
    }
    if (root.contains(QStringLiteral("nodes")) && parsed.type != HandoffEventType::Progress)
        return fail(error, QStringLiteral("nodes are only valid for progress events"));
    if (parsed.type == HandoffEventType::Progress && root.contains(QStringLiteral("nodes"))
        && !validNodes(root.value(QStringLiteral("nodes")), &parsed.nodes, error))
        return false;
    if (parsed.type == HandoffEventType::Started && (parsed.taskTitle.isEmpty() || !root.contains(QStringLiteral("task"))))
        return fail(error, QStringLiteral("started event requires task.title"));
    if (root.contains(QStringLiteral("review"))) {
        if (parsed.type != HandoffEventType::Completed || !root.value(QStringLiteral("review")).isObject())
            return fail(error, QStringLiteral("review is only valid as an object on completed events"));
        parsed.review = root.value(QStringLiteral("review")).toObject();
        if (!onlyKeys(parsed.review, {QStringLiteral("summary"), QStringLiteral("changes"),
                QStringLiteral("validation"), QStringLiteral("risks"), QStringLiteral("followUps")}, error))
            return false;
        if (parsed.review.contains(QStringLiteral("summary"))) {
            QString summary;
            if (!boundedString(parsed.review, "summary", &summary, false, error)) return false;
        }
        for (const QString &key : {QStringLiteral("changes"), QStringLiteral("validation"),
                                   QStringLiteral("risks"), QStringLiteral("followUps")}) {
            if (!parsed.review.contains(key)) continue;
            const QJsonValue value = parsed.review.value(key);
            if (!value.isArray() || value.toArray().size() > MaxNodes)
                return fail(error, key + QStringLiteral(" must be an array of at most 128 items"));
            for (const QJsonValue &item : value.toArray()) {
                if (!item.isString() && !item.isObject())
                    return fail(error, key + QStringLiteral(" items must be strings or objects"));
                const QByteArray serialized = item.isString() ? item.toString().toUtf8()
                    : QJsonDocument(item.toObject()).toJson(QJsonDocument::Compact);
                if (serialized.size() > MaxTextBytes)
                    return fail(error, key + QStringLiteral(" item is too long"));
            }
        }
    }
    *event = std::move(parsed);
    return true;
}

QJsonObject handoffAcknowledgement(const QString &sessionId, qint64 sequence,
                                   const QString &status, const QString &error)
{
    QJsonObject result{{QStringLiteral("protocol"), QStringLiteral("mindarchy.handoff.v1")},
                       {QStringLiteral("sessionId"), sessionId},
                       {QStringLiteral("sequence"), sequence},
                       {QStringLiteral("status"), status}};
    if (!error.isEmpty())
        result.insert(QStringLiteral("error"), error);
    return result;
}
} // namespace mindarchy
