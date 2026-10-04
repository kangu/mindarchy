#include "windowstouchpadinput.h"
#include <QLineF>
#include <QQuickWindow>
#include <QtTest>
#include <cmath>

class FakeTouchpadApi final : public WindowsTouchpadNativeApi {
  public:
    bool registrationSucceeds = true;
    int registrations = 0;
    bool destroyed = false;
    INTERACTION_CONTEXT_OUTPUT_CALLBACK callback = nullptr;
    PVOID callbackContext = nullptr;
    std::vector<INTERACTION_CONTEXT_OUTPUT> outputs;

    bool registerWindow(HWND, bool enabled) override {
        if (!enabled) { --registrations; return true; }
        if (!registrationSucceeds) return false;
        ++registrations; return true;
    }
    HRESULT createContext(HINTERACTIONCONTEXT *context) override {
        *context = reinterpret_cast<HINTERACTIONCONTEXT>(quintptr(1)); return S_OK;
    }
    HRESULT configureContext(HINTERACTIONCONTEXT, INTERACTION_CONTEXT_OUTPUT_CALLBACK cb, PVOID data) override {
        callback = cb; callbackContext = data; return S_OK;
    }
    void destroyContext(HINTERACTIONCONTEXT) override { destroyed = true; }
    bool pointerInfo(UINT32, POINTER_INFO *info) override {
        info->pointerType = PT_TOUCHPAD; return true;
    }
    bool touchpadFrameHistory(UINT32, UINT32 &frameCount, UINT32 &pointerCount,
                              std::vector<POINTER_TYPE_INFO> &frames) override {
        frameCount = 1; pointerCount = 1;
        POINTER_TYPE_INFO pointer{}; pointer.type = PT_TOUCHPAD; frames = {pointer}; return true;
    }
    HRESULT processFrames(HINTERACTIONCONTEXT, UINT32, UINT32, POINTER_TYPE_INFO *) override {
        for (const auto &output : outputs) callback(callbackContext, &output);
        outputs.clear();
        return S_OK;
    }
    bool skipFrameMessages(UINT32) override { return true; }
    INTERACTION_CONTEXT_OUTPUT manipulation(INTERACTION_FLAGS flags, float x, float y,
                                            float scale, float dx = 0, float dy = 0) {
        INTERACTION_CONTEXT_OUTPUT result{};
        result.interactionId = INTERACTION_ID_MANIPULATION;
        result.interactionFlags = flags;
        result.x = x; result.y = y;
        result.arguments.manipulation.delta.scale = scale;
        result.arguments.manipulation.delta.translationX = dx;
        result.arguments.manipulation.delta.translationY = dy;
        return result;
    }
};

class WindowsTouchpadInputTest final : public QObject {
    Q_OBJECT
  private slots:
    void registerFailurePassesThroughMessages() {
        auto api = std::make_shared<FakeTouchpadApi>(); api->registrationSucceeds = false;
        QQuickWindow window;
        WindowsTouchpadInput input(api);
        QVERIFY(!input.attach(&window, [](QPointF, qreal, QPointF) {}));
        MSG message{}; message.hwnd = reinterpret_cast<HWND>(window.winId()); message.message = WM_POINTERUPDATE;
        message.wParam = MAKEWPARAM(7, 0);
        qintptr result = 0;
        QVERIFY(!input.nativeEventFilter("windows_generic_MSG", &message, &result));
        QCOMPARE(api->registrations, 0);
    }
    void translationWinsWhenWindowsReportsPanAndScaleTogether() {
        auto api = std::make_shared<FakeTouchpadApi>();
        QQuickWindow window;
        WindowsTouchpadInput input(api);
        QVector<QVariantList> updates;
        QVERIFY(input.attach(&window, [&](QPointF focal, qreal factor, QPointF pan) {
            updates.append({focal, factor, pan});
        }));
        api->outputs = {api->manipulation(INTERACTION_FLAG_BEGIN, 140, 90, 1.0f),
                        api->manipulation(INTERACTION_FLAG_NONE, 140, 90, 1.25f, 12, -5)};
        MSG message{}; message.hwnd = reinterpret_cast<HWND>(window.winId()); message.message = WM_POINTERUPDATE;
        message.wParam = MAKEWPARAM(7, 0);
        qintptr result = 0;
        QVERIFY(input.nativeEventFilter("windows_generic_MSG", &message, &result));
        QCOMPARE(updates.size(), 1);
        QCOMPARE(updates[0][0].toPointF(), QPointF(140, 90));
        QCOMPARE(updates[0][1].toReal(), qreal(1.0));
        QCOMPARE(updates[0][2].toPointF(), QPointF(12, -5));
    }
    void purePinchStillEmitsZoom() {
        auto api = std::make_shared<FakeTouchpadApi>();
        QQuickWindow window;
        WindowsTouchpadInput input(api);
        QVector<QVariantList> updates;
        QVERIFY(input.attach(&window, [&](QPointF focal, qreal factor, QPointF pan) {
            updates.append({focal, factor, pan});
        }));
        api->outputs = {api->manipulation(INTERACTION_FLAG_BEGIN, 140, 90, 1.0f),
                        api->manipulation(INTERACTION_FLAG_NONE, 140, 90, 1.04f)};
        MSG message{}; message.hwnd = reinterpret_cast<HWND>(window.winId()); message.message = WM_POINTERUPDATE;
        message.wParam = MAKEWPARAM(7, 0);
        qintptr result = 0;
        QVERIFY(input.nativeEventFilter("windows_generic_MSG", &message, &result));
        QCOMPARE(updates.size(), 1);
        QVERIFY(std::abs(updates[0][1].toReal() - qreal(1.04)) < 1e-5);
        QVERIFY(updates[0][2].toPointF().isNull());
    }
    void panIntentSuppressesLaterScaleNoiseForTheWholeGesture() {
        auto api = std::make_shared<FakeTouchpadApi>();
        QQuickWindow window;
        WindowsTouchpadInput input(api);
        QVector<QVariantList> updates;
        QVERIFY(input.attach(&window, [&](QPointF focal, qreal factor, QPointF pan) {
            updates.append({focal, factor, pan});
        }));
        api->outputs = {api->manipulation(INTERACTION_FLAG_BEGIN, 140, 90, 1.0f),
                        api->manipulation(INTERACTION_FLAG_NONE, 140, 90, 1.01f, 0.4f, 0),
                        api->manipulation(INTERACTION_FLAG_NONE, 140, 90, 1.01f, 0.4f, 0),
                        api->manipulation(INTERACTION_FLAG_NONE, 140, 90, 1.2f)};
        MSG message{}; message.hwnd = reinterpret_cast<HWND>(window.winId()); message.message = WM_POINTERUPDATE;
        message.wParam = MAKEWPARAM(7, 0);
        qintptr result = 0;
        QVERIFY(input.nativeEventFilter("windows_generic_MSG", &message, &result));
        QCOMPARE(updates.size(), 1);
        QCOMPARE(updates[0][1].toReal(), qreal(1.0));
        QVERIFY(QLineF(updates[0][2].toPointF(), QPointF(0.8, 0)).length() < 1e-5);
    }
    void cancelResetsPointerHistory() {
        auto api = std::make_shared<FakeTouchpadApi>();
        QQuickWindow window;
        WindowsTouchpadInput input(api);
        QVector<QPointF> focals;
        QVERIFY(input.attach(&window, [&](QPointF focal, qreal, QPointF) { focals.append(focal); }));
        api->outputs = {api->manipulation(INTERACTION_FLAG_BEGIN, 100, 100, 1.0f),
                        api->manipulation(INTERACTION_FLAG_CANCEL, 100, 100, 1.4f, 10, 10),
                        api->manipulation(INTERACTION_FLAG_NONE, 250, 210, 1.0f, 6, 4)};
        MSG message{}; message.hwnd = reinterpret_cast<HWND>(window.winId()); message.message = WM_POINTERUPDATE;
        message.wParam = MAKEWPARAM(7, 0);
        qintptr result = 0;
        QVERIFY(input.nativeEventFilter("windows_generic_MSG", &message, &result));
        QCOMPARE(focals.size(), 1);
        QCOMPARE(focals.front(), QPointF(250, 210));
    }
    void windowTeardownUnregistersTouchpadInput() {
        auto api = std::make_shared<FakeTouchpadApi>();
        QQuickWindow window;
        WindowsTouchpadInput input(api);
        QVERIFY(input.attach(&window, [](QPointF, qreal, QPointF) {}));
        input.detach();
        QCOMPARE(api->registrations, 0);
        QVERIFY(api->destroyed);
    }
};
QTEST_MAIN(WindowsTouchpadInputTest)
#include "windowstouchpadinput_test.moc"
