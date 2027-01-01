#include "omarchyupdates.h"
#include <QtTest>

class OmarchyUpdatesTest : public QObject {
    Q_OBJECT
private slots:
    void packageSelection() {
        QCOMPARE(OmarchyUpdates::pendingVersion("extra qt6-base 6.12.2-1\nomarchy mindarchy 0.1.17-3\n"
                                              "omarchy other 9.0-1\n"), QString("0.1.17-3"));
        QCOMPARE(OmarchyUpdates::pendingVersion("omarchy mindarchy 1:0.2.0-1.1"), QString("1:0.2.0-1.1"));
        for (const auto *line : {"", "extra mindarchy 0.1.18-1", "omarchy mindarchy-git 1.0-1",
                                 "omarchy mindarchy <b>0.1.17</b>", "omarchy mindarchy 1.0-1 ignored",
                                 "omarchy other mindarchy 1.0-1", "omarchy mindarchy "})
            QVERIFY2(OmarchyUpdates::pendingVersion(line).isEmpty(), line);
    }
    void noUpdateCannotLaunch() {
        OmarchyUpdates updates;
        QVERIFY(updates.version().isEmpty());
        QVERIFY(!updates.openSystemUpdate());
    }
};

QTEST_MAIN(OmarchyUpdatesTest)
#include "omarchyupdates_test.moc"
