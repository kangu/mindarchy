#include "engine.h"
#include "handoff/handoffprotocol.h"

#include <QJsonObject>
#include <QtTest>

using namespace mindarchy;

class CodingSessionTest final : public QObject {
    Q_OBJECT
private slots:
    void startIsIdempotentAndBuildsSessionBranch();
    void progressUpsertsAreIdempotentAndOrdered();
    void terminalEventsAndMetadataSurviveRoundTrip();
    void addingSessionPreservesManualNodeGeometry();
    void progressBatchMayArriveChildBeforeParent();
    void deletingSessionBranchKeepsDocumentReadableAndRejectsFurtherWrites();
    void visualStateIsTransientAndTracksCompletion();
    void updatesToRestoredSessionsDoNotRestoreVisualState();
};

static HandoffEvent startEvent(const QString &session = QStringLiteral("s1"))
{
    HandoffEvent event;
    event.sessionId = session;
    event.eventId = QStringLiteral("start-1");
    event.sequence = 1;
    event.type = HandoffEventType::Started;
    event.taskTitle = QStringLiteral("Implement the handoff");
    event.requestSummary = QStringLiteral("Deliver progress into the active map");
    return event;
}

static HandoffEvent progressEvent(const QString &eventId, qint64 sequence, const QString &text)
{
    HandoffEvent event;
    event.sessionId = QStringLiteral("s1");
    event.eventId = eventId;
    event.sequence = sequence;
    event.type = HandoffEventType::Progress;
    event.nodes.append({QStringLiteral("progress.latest"), QStringLiteral("section.progress"), text, {}});
    return event;
}

void CodingSessionTest::startIsIdempotentAndBuildsSessionBranch()
{
    Engine engine(nullptr, Engine::InitialContent::Blank);
    QString error;
    QVERIFY2(engine.applyHandoffEvent(startEvent(), &error), qPrintable(error));
    const int count = engine.nodeCount();
    QVERIFY(count >= 3);
    QVERIFY2(engine.applyHandoffEvent(startEvent(), &error), qPrintable(error));
    QCOMPARE(engine.nodeCount(), count);
    QVERIFY(engine.handoffSessionRoot(QStringLiteral("s1")) > 1);
}

void CodingSessionTest::progressUpsertsAreIdempotentAndOrdered()
{
    Engine engine(nullptr, Engine::InitialContent::Blank);
    QString error;
    QVERIFY(engine.applyHandoffEvent(startEvent(), &error));
    const HandoffEvent progress = progressEvent(QStringLiteral("progress-2"), 2, QStringLiteral("Found the cause"));
    QVERIFY2(engine.applyHandoffEvent(progress, &error), qPrintable(error));
    const int count = engine.nodeCount();
    QVERIFY(engine.applyHandoffEvent(progress, &error));
    QCOMPARE(engine.nodeCount(), count);
    QVERIFY(!engine.applyHandoffEvent(progressEvent(QStringLiteral("stale"), 2, QStringLiteral("stale")), &error));
    const int id = engine.handoffNodeId(QStringLiteral("s1"), QStringLiteral("progress.latest"));
    QVERIFY(id > 0);
    QCOMPARE(engine.nodes().value(id).text, QStringLiteral("Found the cause"));
}

void CodingSessionTest::terminalEventsAndMetadataSurviveRoundTrip()
{
    Engine engine(nullptr, Engine::InitialContent::Blank);
    QString error;
    QVERIFY(engine.applyHandoffEvent(startEvent(), &error));
    const auto progress = progressEvent(QStringLiteral("progress-2"), 2, QStringLiteral("Tested"));
    QVERIFY(engine.applyHandoffEvent(progress, &error));
    Engine restored(nullptr, Engine::InitialContent::Blank);
    QVERIFY2(restored.loadDocumentBytes(engine.documentBytes(), {}), qPrintable(restored.error()));
    QVERIFY(restored.handoffSessionRoot(QStringLiteral("s1")) > 0);
    QCOMPARE(restored.handoffNodeId(QStringLiteral("s1"), QStringLiteral("progress.latest")),
             engine.handoffNodeId(QStringLiteral("s1"), QStringLiteral("progress.latest")));
    HandoffEvent completed;
    completed.sessionId = QStringLiteral("s1");
    completed.eventId = QStringLiteral("complete-3");
    completed.sequence = 3;
    completed.type = HandoffEventType::Completed;
    completed.review = {{QStringLiteral("summary"), QStringLiteral("Done")}};
    QVERIFY(restored.applyHandoffEvent(completed, &error));
    QVERIFY(!restored.applyHandoffEvent(progressEvent(QStringLiteral("late"), 4, QStringLiteral("late")), &error));
    restored.undo();
    QVERIFY(restored.applyHandoffEvent(progressEvent(QStringLiteral("after-undo"), 4, QStringLiteral("accepted after undo")), &error));
}

void CodingSessionTest::addingSessionPreservesManualNodeGeometry()
{
    Engine engine(nullptr, Engine::InitialContent::Blank);
    engine.addChild();
    const int existingId = engine.selectedId();
    engine.setManual(true);
    engine.moveManual(existingId, 117, 83);
    QHash<int, QRectF> before;
    for (auto it = engine.nodes().cbegin(); it != engine.nodes().cend(); ++it)
        before.insert(it.key(), it->rect);
    QString error;
    QVERIFY2(engine.applyHandoffEvent(startEvent(), &error), qPrintable(error));
    for (auto it = before.cbegin(); it != before.cend(); ++it)
        QCOMPARE(engine.nodes().value(it.key()).rect, it.value());
}

void CodingSessionTest::progressBatchMayArriveChildBeforeParent()
{
    Engine engine(nullptr, Engine::InitialContent::Blank);
    QString error;
    QVERIFY(engine.applyHandoffEvent(startEvent(), &error));
    HandoffEvent batch;
    batch.sessionId = QStringLiteral("s1");
    batch.eventId = QStringLiteral("progress-2");
    batch.sequence = 2;
    batch.type = HandoffEventType::Progress;
    batch.nodes = {
        {QStringLiteral("progress.child"), QStringLiteral("progress.parent"), QStringLiteral("Child"), {}},
        {QStringLiteral("progress.parent"), QStringLiteral("section.progress"), QStringLiteral("Parent"), {}}
    };
    QVERIFY2(engine.applyHandoffEvent(batch, &error), qPrintable(error));
    const int parentId = engine.handoffNodeId(QStringLiteral("s1"), QStringLiteral("progress.parent"));
    const int childId = engine.handoffNodeId(QStringLiteral("s1"), QStringLiteral("progress.child"));
    QVERIFY(parentId > 0);
    QVERIFY(childId > 0);
    QCOMPARE(engine.nodes().value(childId).parent, parentId);
}

void CodingSessionTest::deletingSessionBranchKeepsDocumentReadableAndRejectsFurtherWrites()
{
    Engine engine(nullptr, Engine::InitialContent::Blank);
    QString error;
    QVERIFY(engine.applyHandoffEvent(startEvent(), &error));
    const int rootId = engine.handoffSessionRoot(QStringLiteral("s1"));
    engine.select(rootId);
    engine.removeSelected();
    Engine reopened(nullptr, Engine::InitialContent::Blank);
    QVERIFY2(reopened.loadDocumentBytes(engine.documentBytes(), {}), qPrintable(reopened.error()));
    QVERIFY(!reopened.applyHandoffEvent(progressEvent(QStringLiteral("late-after-delete"), 2, QStringLiteral("Must not return")), &error));
    QCOMPARE(reopened.nodeCount(), 2); // map root and the Coding Sessions collection
}

void CodingSessionTest::visualStateIsTransientAndTracksCompletion()
{
    Engine engine(nullptr, Engine::InitialContent::Blank);
    const auto started = startEvent();
    QString error;
    QVERIFY2(engine.applyHandoffEvent(started, &error), qPrintable(error));
    const int root = engine.handoffSessionRoot(started.sessionId);
    QCOMPARE(engine.codingSessionVisualState(root), Engine::CodingSessionVisualState::Running);

    Engine reopened(nullptr, Engine::InitialContent::Blank);
    QVERIFY2(reopened.loadDocumentBytes(engine.documentBytes(), {}), qPrintable(reopened.error()));
    const int reopenedRoot = reopened.handoffSessionRoot(started.sessionId);
    QVERIFY(reopenedRoot > 0);
    QCOMPARE(reopened.codingSessionVisualState(reopenedRoot), Engine::CodingSessionVisualState::None);

    HandoffEvent completed;
    completed.sessionId = started.sessionId;
    completed.eventId = QStringLiteral("complete-2");
    completed.sequence = 2;
    completed.type = HandoffEventType::Completed;
    completed.review = {{QStringLiteral("summary"), QStringLiteral("Finished")}};
    QVERIFY2(engine.applyHandoffEvent(completed, &error), qPrintable(error));
    QCOMPARE(engine.codingSessionVisualState(root), Engine::CodingSessionVisualState::Completed);

    Engine reopenedCompleted(nullptr, Engine::InitialContent::Blank);
    QVERIFY2(reopenedCompleted.loadDocumentBytes(engine.documentBytes(), {}), qPrintable(reopenedCompleted.error()));
    QCOMPARE(reopenedCompleted.codingSessionVisualState(root), Engine::CodingSessionVisualState::None);
}

void CodingSessionTest::updatesToRestoredSessionsDoNotRestoreVisualState()
{
    Engine original(nullptr, Engine::InitialContent::Blank);
    QString error;
    QVERIFY(original.applyHandoffEvent(startEvent(), &error));
    Engine reopened(nullptr, Engine::InitialContent::Blank);
    QVERIFY2(reopened.loadDocumentBytes(original.documentBytes(), {}), qPrintable(reopened.error()));

    const auto update = progressEvent(QStringLiteral("progress-after-reopen"), 2, QStringLiteral("New update"));
    QVERIFY2(reopened.applyHandoffEvent(update, &error), qPrintable(error));
    const int root = reopened.handoffSessionRoot(QStringLiteral("s1"));
    QCOMPARE(reopened.codingSessionVisualState(root), Engine::CodingSessionVisualState::None);
}

QTEST_MAIN(CodingSessionTest)
#include "codingsession_test.moc"
