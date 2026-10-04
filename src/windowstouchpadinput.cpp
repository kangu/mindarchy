#include "windowstouchpadinput.h"
#ifdef _WIN32
#include <QCoreApplication>
#include <QGuiApplication>
#include <QScreen>
#include <algorithm>
#include <cmath>

namespace {
// The precision-touchpad APIs were added to the Windows SDK after the
// Interaction Context APIs. Resolve the documented exports dynamically so
// builds using an older (but otherwise supported) Windows SDK still compile.
// Windows documents these APIs as ordinal exports.
template <typename Function>
Function user32Ordinal(WORD ordinal) {
    const HMODULE user32 = GetModuleHandleW(L"user32.dll");
    return user32 ? reinterpret_cast<Function>(GetProcAddress(user32, MAKEINTRESOURCEA(ordinal))) : nullptr;
}

template <typename Function>
Function ninputOrdinal(WORD ordinal) {
    const HMODULE ninput = GetModuleHandleW(L"ninput.dll");
    return ninput ? reinterpret_cast<Function>(GetProcAddress(ninput, MAKEINTRESOURCEA(ordinal))) : nullptr;
}

class SystemWindowsTouchpadApi final : public WindowsTouchpadNativeApi {
  public:
    bool registerWindow(HWND hwnd, bool enabled) override {
        using RegisterTouchpadWindow = BOOL(WINAPI *)(HWND, BOOL);
        const auto registerTouchpadWindow = user32Ordinal<RegisterTouchpadWindow>(2689);
        return registerTouchpadWindow && registerTouchpadWindow(hwnd, enabled ? TRUE : FALSE) != FALSE;
    }
    HRESULT createContext(HINTERACTIONCONTEXT *context) override { return CreateInteractionContext(context); }
    HRESULT configureContext(HINTERACTIONCONTEXT context, INTERACTION_CONTEXT_OUTPUT_CALLBACK callback,
                             PVOID userData) override {
        HRESULT hr = RegisterOutputCallbackInteractionContext(context, callback, userData);
        if (FAILED(hr)) return hr;
        const INTERACTION_CONTEXT_CONFIGURATION config[] = {{INTERACTION_ID_MANIPULATION,
            INTERACTION_CONFIGURATION_FLAG_MANIPULATION |
            INTERACTION_CONFIGURATION_FLAG_MANIPULATION_TRANSLATION_X |
            INTERACTION_CONFIGURATION_FLAG_MANIPULATION_TRANSLATION_Y |
            INTERACTION_CONFIGURATION_FLAG_MANIPULATION_SCALING}};
        hr = SetInteractionConfigurationInteractionContext(context, ARRAYSIZE(config), config);
        if (FAILED(hr)) return hr;
        // The property values are documented as SCREEN=1 and FILTERS_OFF=0.
        // Older SDKs expose the property identifiers but not these value names.
        hr = SetPropertyInteractionContext(context, INTERACTION_CONTEXT_PROPERTY_MEASUREMENT_UNITS, 1);
        if (FAILED(hr)) return hr;
        return SetPropertyInteractionContext(context, INTERACTION_CONTEXT_PROPERTY_FILTER_POINTERS, 0);
    }
    void destroyContext(HINTERACTIONCONTEXT context) override { if (context) DestroyInteractionContext(context); }
    bool pointerInfo(UINT32 id, POINTER_INFO *info) override { return GetPointerInfo(id, info) != FALSE; }
    bool touchpadFrameHistory(UINT32 id, UINT32 &frameCount, UINT32 &pointerCount,
                              std::vector<POINTER_TYPE_INFO> &frames) override {
        using GetTouchpadFrameHistory = BOOL(WINAPI *)(UINT32, UINT32 *, UINT32 *, POINTER_TOUCH_INFO *);
        const auto getFrameHistory = user32Ordinal<GetTouchpadFrameHistory>(2694);
        if (!getFrameHistory) return false;
        frameCount = pointerCount = 0;
        if (!getFrameHistory(id, &frameCount, &pointerCount, nullptr) || !frameCount || !pointerCount)
            return false;
        std::vector<POINTER_TOUCH_INFO> touch(frameCount * pointerCount);
        if (!getFrameHistory(id, &frameCount, &pointerCount, touch.data())) return false;
        frames.resize(frameCount * pointerCount);
        for (size_t i = 0; i < frames.size(); ++i) {
            frames[i] = {};
            frames[i].type = touch[i].pointerInfo.pointerType;
            frames[i].touchInfo = touch[i];
        }
        return true;
    }
    HRESULT processFrames(HINTERACTIONCONTEXT context, UINT32 frameCount, UINT32 pointerCount,
                          POINTER_TYPE_INFO *frames) override {
        using ProcessTouchpadFrames = HRESULT(WINAPI *)(HINTERACTIONCONTEXT, UINT32, UINT32,
                                                       const POINTER_TYPE_INFO *);
        const auto processTouchpadFrames = ninputOrdinal<ProcessTouchpadFrames>(2507);
        return processTouchpadFrames
            ? processTouchpadFrames(context, frameCount, pointerCount, frames)
            : HRESULT_FROM_WIN32(ERROR_PROC_NOT_FOUND);
    }
    bool skipFrameMessages(UINT32 id) override { return SkipPointerFrameMessages(id) != FALSE; }
};

QPointF qtGlobalFromNativeScreenPoint(QQuickWindow *window, QPointF point) {
    if (!window || !window->screen()) return point;
    POINT nativePoint{LONG(std::lround(point.x())), LONG(std::lround(point.y()))};
    const HMONITOR monitor = MonitorFromPoint(nativePoint, MONITOR_DEFAULTTONEAREST);
    MONITORINFOEXW info{}; info.cbSize = sizeof(info);
    QScreen *screen = window->screen();
    if (monitor && GetMonitorInfoW(monitor, &info)) {
        const QString nativeName = QString::fromWCharArray(info.szDevice);
        for (QScreen *candidate : QGuiApplication::screens()) {
            if (candidate->name().compare(nativeName, Qt::CaseInsensitive) == 0) {
                screen = candidate;
                break;
            }
        }
        const qreal dpr = std::max<qreal>(1.0, screen->devicePixelRatio());
        const QPointF logicalOrigin(screen->geometry().topLeft());
        const QPointF monitorOrigin(info.rcMonitor.left, info.rcMonitor.top);
        return logicalOrigin + (point - monitorOrigin) / dpr;
    }
    const qreal dpr = std::max<qreal>(1.0, screen->devicePixelRatio());
    return point / dpr;
}
}

WindowsTouchpadInput::WindowsTouchpadInput(std::shared_ptr<WindowsTouchpadNativeApi> api)
    : m_api(api ? std::move(api) : std::make_shared<SystemWindowsTouchpadApi>()) {}
WindowsTouchpadInput::~WindowsTouchpadInput() { detach(); }

bool WindowsTouchpadInput::attach(QQuickWindow *window, UpdateCallback callback) {
    detach();
    if (!window || !callback) return false;
    const HWND hwnd = reinterpret_cast<HWND>(window->winId());
    if (!hwnd || !m_api->registerWindow(hwnd, true)) return false;
    m_registered = true;
    HINTERACTIONCONTEXT context = nullptr;
    if (FAILED(m_api->createContext(&context)) || !context ||
        FAILED(m_api->configureContext(context, &WindowsTouchpadInput::outputCallback, this))) {
        if (context) m_api->destroyContext(context);
        m_api->registerWindow(hwnd, false);
        m_registered = false;
        return false;
    }
    m_window = window; m_hwnd = hwnd; m_context = context; m_callback = std::move(callback);
    if (auto *app = QCoreApplication::instance()) {
        app->installNativeEventFilter(this); m_filterInstalled = true;
        return true;
    }
    detach();
    return false;
}

void WindowsTouchpadInput::detach() {
    if (m_filterInstalled) {
        if (auto *app = QCoreApplication::instance()) app->removeNativeEventFilter(this);
        m_filterInstalled = false;
    }
    if (m_context) m_api->destroyContext(m_context);
    m_context = nullptr;
    if (m_registered && m_hwnd) m_api->registerWindow(m_hwnd, false);
    m_registered = false; m_hwnd = nullptr; m_window = nullptr; m_callback = {};
    m_hasGestureFocal = false;
    m_gestureMode = GestureMode::Undecided;
    m_pendingTranslation = {};
    m_pendingScale = 1.0;
}

bool WindowsTouchpadInput::nativeEventFilter(const QByteArray &, void *message, qintptr *) {
    if (!m_context || !m_hwnd || !message) return false;
    const auto *msg = static_cast<const MSG *>(message);
    if (msg->hwnd != m_hwnd || (msg->message != WM_POINTERDOWN && msg->message != WM_POINTERUPDATE &&
                                msg->message != WM_POINTERUP)) return false;
    const UINT32 id = GET_POINTERID_WPARAM(msg->wParam);
    POINTER_INFO info{};
    if (!m_api->pointerInfo(id, &info) || info.pointerType != PT_TOUCHPAD) return false;
    UINT32 frameCount = 0, pointerCount = 0;
    std::vector<POINTER_TYPE_INFO> frames;
    if (!m_api->touchpadFrameHistory(id, frameCount, pointerCount, frames) || !frameCount || !pointerCount ||
        frames.size() != static_cast<size_t>(frameCount) * pointerCount) {
        detach();
        return false;
    }
    if (FAILED(m_api->processFrames(m_context, frameCount, pointerCount, frames.data()))) {
        detach();
        return false;
    }
    // Consumed frames must not also flow through Qt or Windows' synthesized wheel path.
    if (!m_api->skipFrameMessages(id)) detach();
    return true;
}

void CALLBACK WindowsTouchpadInput::outputCallback(PVOID context, const INTERACTION_CONTEXT_OUTPUT *output) {
    static_cast<WindowsTouchpadInput *>(context)->handleOutput(output);
}
void WindowsTouchpadInput::handleOutput(const INTERACTION_CONTEXT_OUTPUT *output) {
    if (!output || output->interactionId != INTERACTION_ID_MANIPULATION) return;
    const auto flags = output->interactionFlags;
    if (flags & INTERACTION_FLAG_CANCEL) {
        m_hasGestureFocal = false;
        m_gestureMode = GestureMode::Undecided;
        m_pendingTranslation = {};
        m_pendingScale = 1.0;
        return;
    }
    if ((flags & INTERACTION_FLAG_BEGIN) || !m_hasGestureFocal) {
        m_gestureFocal = QPointF(output->x, output->y);
        m_hasGestureFocal = true;
        m_gestureMode = GestureMode::Undecided;
        m_pendingTranslation = {};
        m_pendingScale = 1.0;
    }
    const auto &delta = output->arguments.manipulation.delta;
    const qreal factor = delta.scale;
    const QPointF translation(delta.translationX, delta.translationY);
    const auto sendUpdate = [this](qreal zoomFactor, QPointF nativePan) {
        const QPointF logicalGlobal = qtGlobalFromNativeScreenPoint(m_window, m_gestureFocal);
        const qreal dpr = m_window && m_window->screen()
            ? std::max<qreal>(1.0, m_window->screen()->devicePixelRatio()) : 1.0;
        m_callback(logicalGlobal, zoomFactor, nativePan / dpr);
    };
    if (m_callback && std::isfinite(factor) && factor > 0 &&
        (std::abs(factor - 1.0) > 1e-6 || !translation.isNull())) {
        // Windows reports manipulation scale and translation in the same
        // stream. A normal two-finger pan can contain small scale noise, so
        // classify intent before applying either axis. Translation reaching
        // two device pixels wins even when that same update also scales; the
        // chosen mode remains fixed until the gesture ends.
        constexpr qreal panIntentPixels = 2.0;
        constexpr qreal panNoiseFloorPixels = 0.5;
        constexpr qreal zoomIntentLogScale = 0.015;
        if (m_gestureMode == GestureMode::Undecided) {
            m_pendingTranslation += translation;
            m_pendingScale *= factor;
            const qreal translated = std::hypot(m_pendingTranslation.x(), m_pendingTranslation.y());
            const bool panIntent = translated >= panIntentPixels ||
                (translated >= panNoiseFloorPixels && std::abs(std::log(m_pendingScale)) >= zoomIntentLogScale);
            if (panIntent) {
                m_gestureMode = GestureMode::Pan;
                if (!m_pendingTranslation.isNull()) sendUpdate(1.0, m_pendingTranslation);
                m_pendingTranslation = {};
                m_pendingScale = 1.0;
            } else if (translated < panNoiseFloorPixels &&
                       std::abs(std::log(m_pendingScale)) >= zoomIntentLogScale) {
                m_gestureMode = GestureMode::Zoom;
                sendUpdate(m_pendingScale, {});
                m_pendingTranslation = {};
                m_pendingScale = 1.0;
            }
        } else if (m_gestureMode == GestureMode::Pan) {
            if (!translation.isNull()) sendUpdate(1.0, translation);
        } else if (std::abs(factor - 1.0) > 1e-6) {
            sendUpdate(factor, {});
        }
    }
    if (flags & INTERACTION_FLAG_END) {
        if (m_gestureMode == GestureMode::Undecided && !m_pendingTranslation.isNull()) {
            sendUpdate(1.0, m_pendingTranslation);
        }
        m_hasGestureFocal = false;
        m_gestureMode = GestureMode::Undecided;
        m_pendingTranslation = {};
        m_pendingScale = 1.0;
    }
}
#endif
