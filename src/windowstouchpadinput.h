#pragma once

#ifdef _WIN32
#include <QAbstractNativeEventFilter>
#include <QPointF>
#include <QQuickWindow>
#include <functional>
#include <memory>
#include <vector>
#ifndef NOMINMAX
#define NOMINMAX
#endif
#include <windows.h>
#include <interactioncontext.h>

class WindowsTouchpadNativeApi {
  public:
    virtual ~WindowsTouchpadNativeApi() = default;
    virtual bool registerWindow(HWND, bool) = 0;
    virtual HRESULT createContext(HINTERACTIONCONTEXT *) = 0;
    virtual HRESULT configureContext(HINTERACTIONCONTEXT, INTERACTION_CONTEXT_OUTPUT_CALLBACK, PVOID) = 0;
    virtual void destroyContext(HINTERACTIONCONTEXT) = 0;
    virtual bool pointerInfo(UINT32, POINTER_INFO *) = 0;
    virtual bool touchpadFrameHistory(UINT32, UINT32 &, UINT32 &, std::vector<POINTER_TYPE_INFO> &) = 0;
    virtual HRESULT processFrames(HINTERACTIONCONTEXT, UINT32, UINT32, POINTER_TYPE_INFO *) = 0;
    virtual bool skipFrameMessages(UINT32) = 0;
};

class WindowsTouchpadInput final : public QAbstractNativeEventFilter {
  public:
    using UpdateCallback = std::function<void(QPointF screenFocal, qreal zoomFactor, QPointF screenPanDelta)>;
    explicit WindowsTouchpadInput(std::shared_ptr<WindowsTouchpadNativeApi> api = {});
    ~WindowsTouchpadInput() override;
    bool attach(QQuickWindow *, UpdateCallback);
    void detach();
    bool nativeEventFilter(const QByteArray &, void *, qintptr *) override;
  private:
    enum class GestureMode { Undecided, Pan, Zoom };
    static void CALLBACK outputCallback(PVOID, const INTERACTION_CONTEXT_OUTPUT *);
    void handleOutput(const INTERACTION_CONTEXT_OUTPUT *);
    std::shared_ptr<WindowsTouchpadNativeApi> m_api;
    QQuickWindow *m_window = nullptr;
    HWND m_hwnd = nullptr;
    HINTERACTIONCONTEXT m_context = nullptr;
    UpdateCallback m_callback;
    QPointF m_gestureFocal;
    QPointF m_pendingTranslation;
    qreal m_pendingScale = 1.0;
    GestureMode m_gestureMode = GestureMode::Undecided;
    bool m_hasGestureFocal = false;
    bool m_registered = false;
    bool m_filterInstalled = false;
};
#endif
