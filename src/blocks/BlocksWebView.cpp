#include "BlocksWebView.h"
#include "../app/Localization.h"
#include <QCoreApplication>
#include <QDebug>
#include <QDir>
#include <QFileInfo>
#include <QHideEvent>
#include <QJsonDocument>
#include <QLibrary>
#include <QMoveEvent>
#include <QPointer>
#include <QResizeEvent>
#include <QShowEvent>
#include <QStandardPaths>
#include <QTimer>
#include <QVBoxLayout>

#ifdef Q_OS_WIN
#include "app/OwnershipNotice.h"
#ifndef NOMINMAX
#define NOMINMAX
#endif
#include <windows.h>
#include <objbase.h>
#include <aclapi.h>
#include <sddl.h>
#include "vendor/webview2/WebView2.h"
#include <atomic>
#include <functional>
#endif

#ifdef ROBOMOST_WEBENGINE
#include <QWebChannel>
#include <QWebEnginePage>
#include <QWebEngineProfile>
#include <QWebEngineSettings>
#include <QWebEngineUrlRequestInfo>
#include <QWebEngineUrlRequestInterceptor>
#include <QWebEngineView>
#endif

namespace studio {
BlocksMessageBridge::BlocksMessageBridge(QObject *parent, int messageLimit)
    : QObject(parent), m_messageLimit(messageLimit) {}

void BlocksMessageBridge::postMessage(const QString &json) {
    if (json.size() > m_messageLimit) return;
    const auto document = QJsonDocument::fromJson(json.toUtf8());
    if (document.isObject()) emit messageReceived(document.object());
}

namespace {
bool isAllowedDocument(const QUrl &url, const QUrl &document) {
    if (url == QUrl("about:blank")) return true;
    if (!url.isLocalFile()) return false;
    if (url.query() != document.query()) return false;
#ifdef Q_OS_WIN
    return QFileInfo(url.toLocalFile()).absoluteFilePath().compare(
        QFileInfo(document.toLocalFile()).absoluteFilePath(), Qt::CaseInsensitive) == 0;
#else
    return QFileInfo(url.toLocalFile()).absoluteFilePath() ==
           QFileInfo(document.toLocalFile()).absoluteFilePath();
#endif
}
#ifdef Q_OS_WIN
template <class T> struct ComPtr {
    T *p = nullptr;
    ~ComPtr() { if (p) p->Release(); }
    T **address() { if (p) { p->Release(); p = nullptr; } return &p; }
    T *operator->() const { return p; }
    explicit operator bool() const { return p != nullptr; }
    void reset(T *value = nullptr) { if (value) value->AddRef(); if (p) p->Release(); p = value; }
};

template <class Interface, class... Args> class Callback final : public Interface {
public:
    using Function = std::function<HRESULT(Args...)>;
    Callback(const IID &iid, Function function) : iid_(iid), function_(std::move(function)) {}
    HRESULT STDMETHODCALLTYPE QueryInterface(REFIID iid, void **out) override {
        if (!out) return E_POINTER;
        *out = nullptr;
        static constexpr IID unknown{0x00000000,0x0000,0x0000,{0xc0,0x00,0x00,0x00,0x00,0x00,0x00,0x46}};
        if (IsEqualIID(iid, unknown) || IsEqualIID(iid, iid_)) {
            *out = static_cast<Interface *>(this); AddRef(); return S_OK;
        }
        return E_NOINTERFACE;
    }
    ULONG STDMETHODCALLTYPE AddRef() override { return ++refs_; }
    ULONG STDMETHODCALLTYPE Release() override { const auto value = --refs_; if (!value) delete this; return value; }
    HRESULT STDMETHODCALLTYPE Invoke(Args... args) override { return function_(args...); }
private:
    std::atomic<ULONG> refs_{1};
    IID iid_;
    Function function_;
};
// Explicit IID values keep the host portable to MinGW without compiler-specific
// __uuidof extensions or an additional SDK import library.
constexpr IID environmentCallbackId{0x4e8a3389,0xc9d8,0x4bd2,{0xb6,0xb5,0x12,0x4f,0xee,0x6c,0xc1,0x4d}};
constexpr IID controllerCallbackId{0x6c4819f3,0xc9b7,0x4260,{0x81,0x27,0xc9,0xf5,0xbd,0xe7,0xf6,0x8c}};
constexpr IID acceleratorCallbackId{0xb29c7e28,0xfa79,0x41a8,{0x8e,0x44,0x65,0x81,0x1c,0x76,0xdc,0xb2}};
constexpr IID messageCallbackId{0x57213f19,0x00e6,0x49fa,{0x8e,0x07,0x89,0x8e,0xa0,0x1e,0xcb,0xd2}};
constexpr IID navigationCallbackId{0x9adbe429,0xf36d,0x432b,{0x9d,0xdc,0xf8,0x88,0x1f,0xbd,0x76,0xe3}};
constexpr IID navigationCompletedCallbackId{0xd33a35bf,0x1c49,0x4f98,{0x93,0xab,0x00,0x6e,0x05,0x33,0xfe,0x1c}};
constexpr IID newWindowCallbackId{0xd4c185fe,0xc81c,0x4989,{0x97,0xaf,0x2d,0x3f,0xa7,0xab,0x56,0x51}};
constexpr IID permissionCallbackId{0x15e1c6a3,0xc72a,0x4df3,{0x91,0xd7,0xd0,0x97,0xfb,0xec,0x6b,0xfd}};
QString resultText(HRESULT result) {
    return QString("0x%1").arg(static_cast<quint32>(result),8,16,QLatin1Char('0'));
}
QString fixedRuntimeDirectory() {
    const QDir root(QCoreApplication::applicationDirPath() + "/web-runtime");
    if (QFileInfo::exists(root.filePath("msedgewebview2.exe"))) return root.absolutePath();
    for (const auto &folder : root.entryList(QDir::Dirs | QDir::NoDotAndDotDot))
        if (QFileInfo::exists(root.filePath(folder + "/msedgewebview2.exe")))
            return root.filePath(folder);
    return {};
}
// Microsoft requires read/execute access for these AppContainer SIDs when an
// unpackaged Win32 app uses Fixed Runtime 120+ on Windows 10. Apply it only to
// our bundled runtime folder, preserving its existing ACL and sandbox.
void allowRuntimeAppContainers(const QString &directory) {
    if (directory.isEmpty()) return;
    const auto nativePath = QDir::toNativeSeparators(directory).toStdWString();
    PACL oldAcl = nullptr, newAcl = nullptr;
    PSECURITY_DESCRIPTOR security = nullptr;
    const auto readResult = GetNamedSecurityInfoW(const_cast<LPWSTR>(nativePath.c_str()),
        SE_FILE_OBJECT, DACL_SECURITY_INFORMATION, nullptr, nullptr, &oldAcl, nullptr, &security);
    if (readResult != ERROR_SUCCESS) return;
    PSID packages = nullptr, restrictedPackages = nullptr;
    if (ConvertStringSidToSidW(L"S-1-15-2-1", &packages) &&
        ConvertStringSidToSidW(L"S-1-15-2-2", &restrictedPackages)) {
        EXPLICIT_ACCESSW access[2]{};
        for (int i = 0; i < 2; ++i) {
            access[i].grfAccessPermissions = FILE_GENERIC_READ | FILE_GENERIC_EXECUTE;
            access[i].grfAccessMode = SET_ACCESS;
            access[i].grfInheritance = SUB_CONTAINERS_AND_OBJECTS_INHERIT;
            access[i].Trustee.TrusteeForm = TRUSTEE_IS_SID;
            access[i].Trustee.TrusteeType = TRUSTEE_IS_WELL_KNOWN_GROUP;
            access[i].Trustee.ptstrName = reinterpret_cast<LPWSTR>(i ? restrictedPackages : packages);
        }
        if (SetEntriesInAclW(2, access, oldAcl, &newAcl) == ERROR_SUCCESS) {
            const auto result = SetNamedSecurityInfoW(const_cast<LPWSTR>(nativePath.c_str()),
                SE_FILE_OBJECT, DACL_SECURITY_INFORMATION, nullptr, nullptr, newAcl, nullptr);
            if (result != ERROR_SUCCESS) qWarning() << "Bundled Web Runtime permissions:" << result;
        }
    }
    if (newAcl) LocalFree(newAcl);
    if (packages) LocalFree(packages);
    if (restrictedPackages) LocalFree(restrictedPackages);
    LocalFree(security);
}
#endif

#ifdef ROBOMOST_WEBENGINE
class LocalOnlyRequests final : public QWebEngineUrlRequestInterceptor {
public:
    LocalOnlyRequests(const QString &directory, QObject *parent)
        : QWebEngineUrlRequestInterceptor(parent), directory_(QDir(directory).canonicalPath() + '/') {}
    void interceptRequest(QWebEngineUrlRequestInfo &request) override {
        const auto url = request.requestUrl();
        if (url.scheme() == "qrc" || url.scheme() == "data" || url.scheme() == "blob" ||
            url == QUrl("about:blank")) return;
        const auto path = QFileInfo(url.toLocalFile()).canonicalFilePath();
        const auto localization = QFileInfo(directory_ + QStringLiteral("../i18n/")
            + QFileInfo(path).fileName()).canonicalFilePath();
        const auto name = QFileInfo(path).fileName();
        const bool packagedTranslation = !path.isEmpty() && path == localization &&
            (name == QStringLiteral("web.js") || name == QStringLiteral("web-catalog.js"));
        if (!url.isLocalFile() || (!path.startsWith(directory_) && !packagedTranslation)) request.block(true);
    }
private:
    QString directory_;
};
class LocalOnlyPage final : public QWebEnginePage {
public:
    LocalOnlyPage(QWebEngineProfile *profile, QUrl document, QObject *parent)
        : QWebEnginePage(profile, parent), document_(std::move(document)) {}
    void setDocument(const QUrl &document) { document_ = document; }
protected:
    bool acceptNavigationRequest(const QUrl &url, NavigationType, bool mainFrame) override {
        return !mainFrame || isAllowedDocument(url, document_);
    }
    QWebEnginePage *createWindow(WebWindowType) override { return nullptr; }
private:
    QUrl document_;
};
#endif
}

struct BlocksWebView::Private {
    BlocksWebView *owner;
    QUrl document;
    bool available = false;
#ifdef Q_OS_WIN
    using CreateEnvironment = HRESULT(STDMETHODCALLTYPE *)(PCWSTR, PCWSTR, ICoreWebView2EnvironmentOptions *,
                                                           ICoreWebView2CreateCoreWebView2EnvironmentCompletedHandler *);
    QLibrary loader;
    ComPtr<ICoreWebView2Environment> environment;
    ComPtr<ICoreWebView2Controller> controller;
    ComPtr<ICoreWebView2> webview;
    bool initializedCom = false, creating = false;
    bool fitQueued = false;
    QPointer<QWidget> watchedWindow;
    int generation = 0;
    UINT64 navigationId = 0;
    void watchWindow() {
        auto *window = owner->window();
        if (watchedWindow == window) return;
        if (watchedWindow) watchedWindow->removeEventFilter(owner);
        watchedWindow = window;
        if (window != owner) window->installEventFilter(owner);
    }
    void scheduleFit() {
        if (fitQueued) return;
        fitQueued = true;
        // QWidget sends Show/Resize before a hidden native child necessarily
        // receives its final HWND size. Run after Qt has committed that layout,
        // including when the controller completes behind the loading page.
        QTimer::singleShot(0, owner, [this] {
            fitQueued = false;
            watchWindow();
            fit();
        });
    }
    void fit() {
        if (!controller) return;
        const auto handle = reinterpret_cast<HWND>(owner->winId());
        if (!IsWindow(handle)) return;
        RECT bounds{};
        if (!GetClientRect(handle, &bounds)) return;
        const auto scale = owner->devicePixelRatioF();
        const int width = qRound(owner->width() * scale);
        const int height = qRound(owner->height() * scale);
        // A native widget created while hidden starts at the platform default
        // (often 100x30). Match its client area to the *current* Qt layout instead
        // of feeding that stale default straight back to WebView2. QWidget owns
        // position/z-order; only repair the client size, without activating it.
        if (bounds.right != width || bounds.bottom != height) {
            SetWindowPos(handle, nullptr, 0, 0, width, height,
                         SWP_NOMOVE | SWP_NOZORDER | SWP_NOACTIVATE);
            if (!GetClientRect(handle, &bounds)) return;
        }
        controller->put_Bounds(bounds);
        controller->put_IsVisible(owner->isVisible() ? TRUE : FALSE);
        controller->NotifyParentWindowPositionChanged();
    }
    void fail(const QString &message) { creating = false; available = false; emit owner->failed(message); }
    void create() {
        if (creating || webview) return;
        const auto path = QCoreApplication::applicationDirPath() + "/WebView2Loader.dll";
        loader.setFileName(path);
        loader.setLoadHints(QLibrary::PreventUnloadHint);
        if (!loader.load()) {
            fail("Не найден компонент блочного редактора WebView2Loader.dll. Распакуй обновление целиком рядом с программой.");
            return;
        }
        const auto createEnvironment = reinterpret_cast<CreateEnvironment>(loader.resolve("CreateCoreWebView2EnvironmentWithOptions"));
        if (!createEnvironment) { fail("Не удалось открыть компонент блочного редактора."); return; }
        if (!initializedCom) {
            const auto comResult = CoInitializeEx(nullptr, COINIT_APARTMENTTHREADED);
            initializedCom = SUCCEEDED(comResult);
            if (FAILED(comResult) && comResult != RPC_E_CHANGED_MODE) {
                fail("Не удалось подготовить блочный редактор: " + resultText(comResult)); return;
            }
        }
        creating = true;
        const auto currentGeneration = ++generation;
        const QPointer<BlocksWebView> guard(owner);
        auto *callback = new Callback<ICoreWebView2CreateCoreWebView2EnvironmentCompletedHandler,
                                     HRESULT, ICoreWebView2Environment *>(environmentCallbackId,
            [guard, currentGeneration](HRESULT result, ICoreWebView2Environment *environment) -> HRESULT {
                if (!guard || guard->d->generation != currentGeneration) return S_OK;
                auto &self = *guard->d;
                if (FAILED(result) || !environment) {
                    self.fail("Для блочного редактора нужен компонент Web Runtime. Распакуй одноразовый пакет RoboMost Web Runtime в папку программы.\n" + resultText(result));
                    return S_OK;
                }
                self.environment.reset(environment);
                auto *completed = new Callback<ICoreWebView2CreateCoreWebView2ControllerCompletedHandler,
                                               HRESULT, ICoreWebView2Controller *>(controllerCallbackId,
                    [guard, currentGeneration](HRESULT controllerResult, ICoreWebView2Controller *controller) -> HRESULT {
                        if (!guard || guard->d->generation != currentGeneration) return S_OK;
                        auto &self = *guard->d;
                        if (FAILED(controllerResult) || !controller) {
                            self.fail("Не удалось открыть блочный редактор: " + resultText(controllerResult)); return S_OK;
                        }
                        self.creating = false;
                        self.controller.reset(controller);
                        const auto webResult = controller->get_CoreWebView2(self.webview.address());
                        if (FAILED(webResult) || !self.webview) {
                            self.fail("Не удалось получить окно блочного редактора: " + resultText(webResult)); return S_OK;
                        }
                        ComPtr<ICoreWebView2Settings> settings;
                        if (SUCCEEDED(self.webview->get_Settings(settings.address())) && settings) {
                            settings->put_IsScriptEnabled(TRUE);
                            settings->put_IsWebMessageEnabled(TRUE);
                            settings->put_AreDefaultContextMenusEnabled(FALSE);
                            settings->put_AreDevToolsEnabled(FALSE);
                            settings->put_IsStatusBarEnabled(FALSE);
                        }
                        self.installHandlers();
                        self.available = true;
                        self.scheduleFit();
                        const auto uri = self.document.toString(QUrl::FullyEncoded).toStdWString();
                        self.webview->Navigate(uri.c_str());
                        return S_OK;
                    });
                const auto controllerResult = environment->CreateCoreWebView2Controller(
                    reinterpret_cast<HWND>(guard->winId()), completed);
                completed->Release();
                if (FAILED(controllerResult)) self.fail("Не удалось создать окно блоков: " + resultText(controllerResult));
                return S_OK;
            });
        const auto runtimeDirectory = fixedRuntimeDirectory();
        allowRuntimeAppContainers(runtimeDirectory);
        const auto runtime = runtimeDirectory.toStdWString();
        const auto storage = QStandardPaths::writableLocation(QStandardPaths::AppLocalDataLocation) + "/blocks-webview";
        QDir().mkpath(storage);
        const auto userData = QDir::toNativeSeparators(storage).toStdWString();
        const auto result = createEnvironment(runtime.empty() ? nullptr : runtime.c_str(), userData.c_str(), nullptr, callback);
        callback->Release();
        if (FAILED(result)) fail("Не удалось подготовить компонент блоков: " + resultText(result));
    }
    void installHandlers() {
        const QPointer<BlocksWebView> guard(owner);
        EventRegistrationToken token{};
        auto *keys = new Callback<ICoreWebView2AcceleratorKeyPressedEventHandler, ICoreWebView2Controller *,
                                  ICoreWebView2AcceleratorKeyPressedEventArgs *>(acceleratorCallbackId,
            [guard](ICoreWebView2Controller *, ICoreWebView2AcceleratorKeyPressedEventArgs *args) -> HRESULT {
                if (!guard || !args) return S_OK;
                COREWEBVIEW2_PHYSICAL_KEY_STATUS status{};
                if (FAILED(args->get_PhysicalKeyStatus(&status))) return S_OK;
                Qt::KeyboardModifiers modifiers;
                const auto held = [](int key) { return (GetKeyState(key) & 0x8000) != 0; };
                if (held(VK_CONTROL)) modifiers |= Qt::ControlModifier;
                if (held(VK_SHIFT)) modifiers |= Qt::ShiftModifier;
                if (status.IsMenuKeyDown || held(VK_MENU)) modifiers |= Qt::AltModifier;
                if (held(VK_LWIN) || held(VK_RWIN)) modifiers |= Qt::MetaModifier;
                UINT virtualKey = 0;
                args->get_VirtualKey(&virtualKey);
                const bool modifierReleased = status.IsKeyReleased &&
                    (virtualKey == VK_CONTROL || virtualKey == VK_LCONTROL || virtualKey == VK_RCONTROL ||
                     virtualKey == VK_SHIFT || virtualKey == VK_LSHIFT || virtualKey == VK_RSHIFT);
                EmbeddedKeyEvent event(status.IsExtendedKey ? 0 : status.ScanCode,
                    modifierReleased ? Qt::NoModifier : modifiers, status.IsKeyReleased, status.WasKeyDown);
                event.ignore();
                QCoreApplication::sendEvent(guard, &event);
                if (event.isAccepted()) args->put_Handled(TRUE);
                return S_OK;
            });
        controller->add_AcceleratorKeyPressed(keys, &token);
        keys->Release();
        auto *messages = new Callback<ICoreWebView2WebMessageReceivedEventHandler,
                                      ICoreWebView2 *, ICoreWebView2WebMessageReceivedEventArgs *>(messageCallbackId,
            [guard](ICoreWebView2 *, ICoreWebView2WebMessageReceivedEventArgs *args) -> HRESULT {
                if (!guard || !args) return S_OK;
                LPWSTR raw = nullptr, source = nullptr;
                if (FAILED(args->get_Source(&source)) || !source) return S_OK;
                const auto allowed = isAllowedDocument(QUrl(QString::fromWCharArray(source)), guard->d->document);
                CoTaskMemFree(source);
                if (!allowed) return S_OK;
                if (SUCCEEDED(args->get_WebMessageAsJson(&raw)) && raw) {
                    const auto text = QString::fromWCharArray(raw);
                    CoTaskMemFree(raw);
                    if (text.size() <= guard->d->messageLimit) {
                        const auto json = QJsonDocument::fromJson(text.toUtf8());
                        if (json.isObject()) emit guard->messageReceived(json.object());
                    }
                }
                return S_OK;
            });
        webview->add_WebMessageReceived(messages, &token); messages->Release();
        auto *navigation = new Callback<ICoreWebView2NavigationStartingEventHandler,
                                       ICoreWebView2 *, ICoreWebView2NavigationStartingEventArgs *>(navigationCallbackId,
            [guard](ICoreWebView2 *, ICoreWebView2NavigationStartingEventArgs *args) -> HRESULT {
                if (!guard || !args) return S_OK;
                LPWSTR raw = nullptr;
                if (SUCCEEDED(args->get_Uri(&raw)) && raw) {
                    const auto url = QUrl(QString::fromWCharArray(raw));
                    if (!isAllowedDocument(url, guard->d->document)) args->put_Cancel(TRUE);
                    else if (url.isLocalFile()) args->get_NavigationId(&guard->d->navigationId);
                    CoTaskMemFree(raw);
                }
                return S_OK;
            });
        webview->add_NavigationStarting(navigation, &token); navigation->Release();
        auto *completed = new Callback<ICoreWebView2NavigationCompletedEventHandler,
                                      ICoreWebView2 *, ICoreWebView2NavigationCompletedEventArgs *>(navigationCompletedCallbackId,
            [guard](ICoreWebView2 *, ICoreWebView2NavigationCompletedEventArgs *args) -> HRESULT {
                if (!guard || !args) return S_OK;
                UINT64 navigationId = 0;
                if (FAILED(args->get_NavigationId(&navigationId)) || navigationId != guard->d->navigationId) return S_OK;
                BOOL success = FALSE; args->get_IsSuccess(&success);
                if (success) {
                    guard->d->scheduleFit();
                    emit guard->documentLoaded();
                }
                else guard->d->fail("Не удалось загрузить файлы блочного редактора.");
                return S_OK;
            });
        webview->add_NavigationCompleted(completed, &token); completed->Release();
        auto *newWindow = new Callback<ICoreWebView2NewWindowRequestedEventHandler,
                                      ICoreWebView2 *, ICoreWebView2NewWindowRequestedEventArgs *>(newWindowCallbackId,
            [](ICoreWebView2 *, ICoreWebView2NewWindowRequestedEventArgs *args) -> HRESULT {
                if (args) args->put_Handled(TRUE);
                return S_OK;
            });
        webview->add_NewWindowRequested(newWindow, &token); newWindow->Release();
        auto *permission = new Callback<ICoreWebView2PermissionRequestedEventHandler,
                                       ICoreWebView2 *, ICoreWebView2PermissionRequestedEventArgs *>(permissionCallbackId,
            [](ICoreWebView2 *, ICoreWebView2PermissionRequestedEventArgs *args) -> HRESULT {
                if (args) args->put_State(COREWEBVIEW2_PERMISSION_STATE_DENY);
                return S_OK;
            });
        webview->add_PermissionRequested(permission, &token); permission->Release();
    }
#endif
#ifdef ROBOMOST_WEBENGINE
    QWebEngineView *view = nullptr;
    LocalOnlyPage *page = nullptr;
    QWebEngineProfile *profile = nullptr;
    QWebChannel *channel = nullptr;
    BlocksMessageBridge *bridge = nullptr;
#endif
    int messageLimit;
    explicit Private(BlocksWebView *widget, int limit) : owner(widget), messageLimit(limit) {}
    ~Private() {
#ifdef Q_OS_WIN
        ++generation;
        if (controller) controller->Close();
        webview.reset(); controller.reset(); environment.reset();
        if (initializedCom) CoUninitialize();
#endif
    }
};

BlocksWebView::BlocksWebView(QWidget *parent, int messageLimit)
    : QWidget(parent), d(new Private(this, messageLimit)) {
#ifdef Q_OS_WIN
    setAttribute(Qt::WA_NativeWindow);
#endif
}
BlocksWebView::~BlocksWebView() = default;
void BlocksWebView::load(const QUrl &source) {
    const auto document = Localization::pageUrl(source);
    if (!document.isLocalFile() || !QFileInfo(document.toLocalFile()).isFile()) {
        emit failed("Не найден локальный файл блочного редактора."); return;
    }
    d->document = document;
#ifdef Q_OS_WIN
    // Ignore completion/cancellation from the document being replaced, even if
    // it arrives before NavigationStarting for the next document.
    d->navigationId = 0;
    if (d->webview) {
        const auto uri = document.toString(QUrl::FullyEncoded).toStdWString();
        d->webview->Navigate(uri.c_str());
    } else d->create();
#elif defined(ROBOMOST_WEBENGINE)
    if (!d->view) {
        auto *layout = new QVBoxLayout(this); layout->setContentsMargins(0,0,0,0);
        d->view = new QWebEngineView(this);
        d->profile = new QWebEngineProfile(this);
        d->profile->setUrlRequestInterceptor(new LocalOnlyRequests(QFileInfo(document.toLocalFile()).absolutePath(), d->profile));
        d->view->setContextMenuPolicy(Qt::NoContextMenu);
        layout->addWidget(d->view);
    }
    // Keep the visible widget/profile, but give each document its own page and
    // channel. A cancelled old navigation cannot fail the next project's load.
    const QPointer<LocalOnlyPage> previousPage = d->page;
    auto *page = new LocalOnlyPage(d->profile, document, d->view);
    d->page = page;
    d->view->setPage(page);
    if (previousPage) previousPage->deleteLater();
    auto *settings = page->settings();
    settings->setAttribute(QWebEngineSettings::JavascriptEnabled, true);
    settings->setAttribute(QWebEngineSettings::JavascriptCanOpenWindows, false);
    settings->setAttribute(QWebEngineSettings::LocalContentCanAccessRemoteUrls, false);
    settings->setAttribute(QWebEngineSettings::LocalContentCanAccessFileUrls, true);
    d->channel = new QWebChannel(page);
    d->bridge = new BlocksMessageBridge(d->channel, d->messageLimit);
    d->channel->registerObject("robomostBridge", d->bridge);
    page->setWebChannel(d->channel);
    connect(d->bridge, &BlocksMessageBridge::messageReceived, this, &BlocksWebView::messageReceived);
    connect(page, &QWebEnginePage::loadFinished, this, [this, page](bool ok) {
        if (d->page != page) return;
        d->available = ok;
        if (ok) emit documentLoaded(); else emit failed("Не удалось открыть блочный редактор.");
    });
    page->load(document);
#else
    QTimer::singleShot(0, this, [this] {
        emit failed("Этот комплект Qt не содержит встроенного веб-компонента. Для блочного редактора собери приложение с Qt WebEngine или используй готовую Windows-поставку RoboMost.");
    });
#endif
}
void BlocksWebView::send(const QJsonObject &message) {
    const auto json = QJsonDocument(message).toJson(QJsonDocument::Compact);
#ifdef Q_OS_WIN
    if (d->webview) {
        const auto wide = QString::fromUtf8(json).toStdWString();
        d->webview->PostWebMessageAsJson(wide.c_str());
    }
#elif defined(ROBOMOST_WEBENGINE)
    if (d->view) d->view->page()->runJavaScript(
        "window.RoboMostNative && window.RoboMostNative.receive(" + QString::fromUtf8(json) + ");");
#else
    Q_UNUSED(json)
#endif
}
bool BlocksWebView::isAvailable() const { return d->available; }
bool BlocksWebView::event(QEvent *event) {
    const bool result = QWidget::event(event);
#ifdef Q_OS_WIN
    switch (event->type()) {
    case QEvent::ParentChange:
    case QEvent::WinIdChange:
    case QEvent::LayoutRequest:
    case QEvent::ScreenChangeInternal:
    case QEvent::WindowStateChange:
        if (d) d->scheduleFit();
        break;
    default: break;
    }
#endif
    return result;
}
bool BlocksWebView::eventFilter(QObject *watched, QEvent *event) {
#ifdef Q_OS_WIN
    if (watched == d->watchedWindow &&
        (event->type() == QEvent::Move || event->type() == QEvent::Resize ||
         event->type() == QEvent::ScreenChangeInternal || event->type() == QEvent::WindowStateChange))
        d->scheduleFit();
#endif
    return QWidget::eventFilter(watched, event);
}
void BlocksWebView::resizeEvent(QResizeEvent *event) {
    QWidget::resizeEvent(event);
#ifdef Q_OS_WIN
    d->scheduleFit();
#endif
}
void BlocksWebView::showEvent(QShowEvent *event) {
    QWidget::showEvent(event);
#ifdef Q_OS_WIN
    d->scheduleFit();
#endif
}
void BlocksWebView::hideEvent(QHideEvent *event) {
    QWidget::hideEvent(event);
#ifdef Q_OS_WIN
    // Hide immediately; the layout repair itself is always queued.
    if (d->controller) d->controller->put_IsVisible(FALSE);
#endif
}
void BlocksWebView::moveEvent(QMoveEvent *event) {
    QWidget::moveEvent(event);
#ifdef Q_OS_WIN
    d->scheduleFit();
#endif
}

} // namespace studio
