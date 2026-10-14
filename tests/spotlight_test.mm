#import "spotlighttext.h"
#include <QtTest>

class SpotlightTest : public QObject {
    Q_OBJECT
private slots:
    void indexesVisibleDocumentText();
    void rejectsOtherJson();
};

static OMMSpotlightText parse(const char *json) {
    NSData *data = [NSData dataWithBytes:json length:strlen(json)];
    return ommSpotlightText(data);
}

void SpotlightTest::indexesVisibleDocumentText() {
    const char *json = R"({
        "format": "mindarchy", "version": 1,
        "nodes": [
            {"id": 1, "parent": -1, "text": "<html><body><p>Launch &amp; review</p></body></html>", "notes": "Bring the brief",
             "style": {"fill": "#112233"}, "resources": [{"kind": "url", "name": "Brief", "target": "https://example.com/secret-path"}]},
            {"id": 2, "parent": 1, "text": "Calendar", "kind": "date",
             "calendar": {"entries": {"2026-10-01": "Ship the importer"}},
             "image": {"bytes": "not-searchable-image-payload"}}
        ]
    })";
    const auto extracted = parse(json);
    QVERIFY(extracted.ok);
    QCOMPARE(QString::fromNSString(extracted.title), QString("Launch & review"));
    const auto text = QString::fromNSString(extracted.text);
    QVERIFY(text.contains("Launch & review"));
    QVERIFY(text.contains("Bring the brief"));
    QVERIFY(text.contains("Ship the importer"));
    QVERIFY(text.contains("Brief"));
    QVERIFY(!text.contains("112233"));
    QVERIFY(!text.contains("secret-path"));
    QVERIFY(!text.contains("not-searchable"));
    QVERIFY(!text.contains("<p>"));
}

void SpotlightTest::rejectsOtherJson() {
    QVERIFY(!parse(R"({"format":"mindarchy","version":2,"nodes":[]})").ok);
    QVERIFY(!parse(R"({"format":"other","version":1,"nodes":[{"text":"Hidden"}]})").ok);
    QVERIFY(!parse("[]").ok);
    const auto empty = parse(R"({"format":"mindarchy","version":1,"nodes":[]})");
    QVERIFY(empty.ok);
    QVERIFY(empty.title == nil);
    QCOMPARE(QString::fromNSString(empty.text), QString());
}

QTEST_MAIN(SpotlightTest)
#include "spotlight_test.moc"
