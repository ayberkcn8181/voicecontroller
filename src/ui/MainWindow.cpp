#include "MainWindow.h"

#include "BlueprintView.h"
#include "I18n.h"
#include "ListView.h"
#include "SettingsDialog.h"
#include "StripView.h"
#include "ThemeManager.h"
#include "TitleBar.h"
#include "VirtualDeviceDialog.h"
#include "core/AppSettings.h"
#include "core/AudioBackend.h"
#include "core/BackendFactory.h"
#include "core/RouteManager.h"

#include <QAction>
#include <QActionGroup>
#include <QApplication>
#include <QCloseEvent>
#include <QLabel>
#include <QMenuBar>
#include <QMessageBox>
#include <QMouseEvent>
#include <QPainter>
#include <QPainterPath>
#include <QStackedWidget>
#include <QStatusBar>
#include <QToolBar>
#include <QVBoxLayout>
#include <QWindow>

// Invisible handle along the border of the frameless window that starts a
// compositor driven resize (works on Wayland and X11).
class EdgeGrip : public QWidget
{
public:
    EdgeGrip(Qt::Edges edges, QWidget *parent)
        : QWidget(parent)
        , m_edges(edges)
    {
        if (edges == (Qt::TopEdge | Qt::LeftEdge) || edges == (Qt::BottomEdge | Qt::RightEdge))
            setCursor(Qt::SizeFDiagCursor);
        else if (edges == (Qt::TopEdge | Qt::RightEdge) || edges == (Qt::BottomEdge | Qt::LeftEdge))
            setCursor(Qt::SizeBDiagCursor);
        else if (edges & (Qt::LeftEdge | Qt::RightEdge))
            setCursor(Qt::SizeHorCursor);
        else
            setCursor(Qt::SizeVerCursor);
    }
    Qt::Edges edges() const { return m_edges; }

protected:
    void mousePressEvent(QMouseEvent *e) override
    {
        if (e->button() == Qt::LeftButton && window()->windowHandle())
            window()->windowHandle()->startSystemResize(m_edges);
    }

private:
    Qt::Edges m_edges;
};

MainWindow::MainWindow(QWidget *parent)
    : QMainWindow(parent)
{
    setObjectName(QStringLiteral("MainWindow"));
    setWindowTitle(QStringLiteral("VoiceController"));
    setWindowIcon(QIcon(QStringLiteral(":/icons/voicecontroller.svg")));
    resize(1180, 640);
    setMinimumSize(560, 420);

    m_routes = new RouteManager(this);
    m_ctx.routes = m_routes;

    const Qt::Edges allEdges[] = {Qt::LeftEdge,
                                  Qt::RightEdge,
                                  Qt::TopEdge,
                                  Qt::BottomEdge,
                                  Qt::TopEdge | Qt::LeftEdge,
                                  Qt::TopEdge | Qt::RightEdge,
                                  Qt::BottomEdge | Qt::LeftEdge,
                                  Qt::BottomEdge | Qt::RightEdge};
    for (Qt::Edges e : allEdges)
        m_grips.append(new EdgeGrip(e, this));

    m_stack = new QStackedWidget(this);
    m_stack->setObjectName(QStringLiteral("CentralStack"));
    m_overlay = new QLabel(m_stack);
    m_overlay->setObjectName(QStringLiteral("OverlayLabel"));
    m_overlay->setAlignment(Qt::AlignCenter);
    m_stack->addWidget(m_overlay);
    setCentralWidget(m_stack);

    m_statusText = new QLabel(this);
    m_statusBackend = new QLabel(this);
    m_statusBackend->setObjectName(QStringLiteral("StatusBackend"));
    statusBar()->addWidget(m_statusText, 1);
    statusBar()->addPermanentWidget(m_statusBackend);

    m_meterTimer.setInterval(33);
    connect(&m_meterTimer, &QTimer::timeout, this, [this] {
        if (m_strips && m_stack->currentWidget() == m_strips)
            m_strips->tickMeters();
        else if (m_list && m_stack->currentWidget() == m_list)
            m_list->tickMeters();
        else if (m_blueprint && m_stack->currentWidget() == m_blueprint)
            m_blueprint->tickMeters();
    });

    m_retryTimer.setSingleShot(true);
    m_retryTimer.setInterval(3000);
    connect(&m_retryTimer, &QTimer::timeout, this, [this] {
        startBackend(m_triedFallback ? QStringLiteral("pulse") : AppSettings::instance()->backend());
    });

    connect(AppSettings::instance(), &AppSettings::changed, this, &MainWindow::onSettingChanged);
    connect(ThemeManager::instance(), &ThemeManager::themeChanged, this, [this] {
        const auto look = ThemeManager::instance()->frameLook();
        if (windowFlags() & Qt::FramelessWindowHint)
            setContentsMargins(isMaximized() ? 0 : look.width, isMaximized() ? 0 : look.width,
                               isMaximized() ? 0 : look.width, isMaximized() ? 0 : look.width);
        updateGrips();
        update();
    });

    buildChrome();
    applyFrameless();
    const QByteArray geo = AppSettings::instance()->windowGeometry();
    if (!geo.isEmpty())
        restoreGeometry(geo);

    startBackend(AppSettings::instance()->backend());
    m_meterTimer.start();
}

MainWindow::~MainWindow()
{
    stopBackend();
}

// ---- backend -----------------------------------------------------------------

void MainWindow::startBackend(const QString &preference)
{
    stopBackend();
    m_backend = BackendFactory::create(preference, this);
    m_ctx.backend = m_backend;
    connect(m_backend, &AudioBackend::stateChanged, this, &MainWindow::onBackendState);
    connect(m_backend, &AudioBackend::ready, this, &MainWindow::updateStatus);
    m_backend->setMetersEnabled(AppSettings::instance()->metersEnabled());
    m_routes->setBackend(m_backend);
    buildViews();
    m_backend->start();
    updateStatus();
}

void MainWindow::stopBackend()
{
    if (!m_backend)
        return;
    destroyViews();
    m_routes->setBackend(nullptr);
    disconnect(m_backend, nullptr, this, nullptr);
    m_backend->stop();
    m_backend->deleteLater();
    m_backend = nullptr;
    m_ctx.backend = nullptr;
}

void MainWindow::onBackendState()
{
    if (!m_backend)
        return;
    updateStatus();
    if (m_backend->state() != AudioBackend::State::Failed)
        return;
    if (!m_triedFallback && BackendFactory::createFallback(m_backend, nullptr)) {
        // Native PipeWire failed: fall back to the PulseAudio protocol which
        // pipewire-pulse also provides.
        m_triedFallback = true;
        QTimer::singleShot(0, this, [this] { startBackend(QStringLiteral("pulse")); });
        return;
    }
    m_retryTimer.start();
}

void MainWindow::updateStatus()
{
    if (!m_backend) {
        m_statusText->clear();
        m_statusBackend->clear();
        return;
    }
    const auto state = m_backend->state();
    QString text;
    switch (state) {
    case AudioBackend::State::Disconnected: text = tr("Disconnected"); break;
    case AudioBackend::State::Connecting: text = tr("Connecting to the audio server..."); break;
    case AudioBackend::State::Ready: text = tr("Connected"); break;
    case AudioBackend::State::Failed: text = tr("Connection failed, retrying..."); break;
    }
    m_statusText->setText(text);
    QString backendText = tr("Backend: %1").arg(m_backend->name());
    if (!m_backend->serverInfo().isEmpty())
        backendText += QStringLiteral("  •  ") + m_backend->serverInfo();
    m_statusBackend->setText(backendText);

    m_overlay->setText(state == AudioBackend::State::Failed ? tr("Could not connect to the audio server.\nRetrying...")
                                                            : tr("Connecting to the audio server..."));
    applyLayoutMode();
}

// ---- UI construction --------------------------------------------------------------

void MainWindow::buildChrome()
{
    if (m_toolBar) {
        removeToolBar(m_toolBar);
        m_toolBar->deleteLater();
    }
    auto *settings = AppSettings::instance();

    m_menuHost = new QWidget(this);
    m_menuHost->setObjectName(QStringLiteral("MenuHost"));
    auto *mhLayout = new QVBoxLayout(m_menuHost);
    mhLayout->setContentsMargins(0, 0, 0, 0);
    mhLayout->setSpacing(0);
    m_titleBar = new TitleBar(this, m_menuHost);
    m_titleBar->setTitle(windowTitle());
    mhLayout->addWidget(m_titleBar);
    auto *menuBar = new QMenuBar(m_menuHost);
    mhLayout->addWidget(menuBar);
    setMenuWidget(m_menuHost); // deletes the previous host

    // Actions -------------------------------------------------------------
    auto *newDevice = new QAction(QIcon::fromTheme(QStringLiteral("list-add")), tr("&New virtual device..."), m_menuHost);
    newDevice->setShortcut(QKeySequence::New);
    connect(newDevice, &QAction::triggered, this, [this] { VirtualDeviceDialog::run(m_ctx, this); });

    auto *manage = new QAction(QIcon::fromTheme(QStringLiteral("configure"),
                                                QIcon::fromTheme(QStringLiteral("preferences-system"))),
                               tr("&Virtual devices..."), m_menuHost);
    connect(manage, &QAction::triggered, this, [this] {
        VirtualDevicesDialog dlg(m_ctx, this);
        dlg.exec();
    });

    auto *mergeOut = new QAction(QIcon::fromTheme(QStringLiteral("audio-speakers")), tr("Merge outputs..."), m_menuHost);
    connect(mergeOut, &QAction::triggered, this,
            [this] { VirtualDeviceDialog::run(m_ctx, this, VirtualType::MergeOutputs); });
    auto *mergeIn = new QAction(QIcon::fromTheme(QStringLiteral("audio-input-microphone")), tr("Merge inputs..."), m_menuHost);
    connect(mergeIn, &QAction::triggered, this,
            [this] { VirtualDeviceDialog::run(m_ctx, this, VirtualType::MergeInputs); });
    auto *cloneOut = new QAction(tr("Clone an output..."), m_menuHost);
    connect(cloneOut, &QAction::triggered, this,
            [this] { VirtualDeviceDialog::run(m_ctx, this, VirtualType::CloneOutput); });
    auto *cloneIn = new QAction(tr("Clone an input..."), m_menuHost);
    connect(cloneIn, &QAction::triggered, this,
            [this] { VirtualDeviceDialog::run(m_ctx, this, VirtualType::CloneInput); });

    auto *settingsAction = new QAction(QIcon::fromTheme(QStringLiteral("preferences-system")), tr("&Settings..."), m_menuHost);
    settingsAction->setShortcut(QKeySequence::Preferences);
    connect(settingsAction, &QAction::triggered, this, &MainWindow::openSettings);

    auto *quit = new QAction(QIcon::fromTheme(QStringLiteral("application-exit")), tr("&Quit"), m_menuHost);
    quit->setShortcut(QKeySequence::Quit);
    connect(quit, &QAction::triggered, this, &QWidget::close);

    auto *layoutGroup = new QActionGroup(m_menuHost);
    auto *stripsAction = new QAction(QIcon::fromTheme(QStringLiteral("view-split-left-right"),
                                                      QIcon::fromTheme(QStringLiteral("view-grid"))),
                                     tr("&Mixer strips"), layoutGroup);
    stripsAction->setCheckable(true);
    stripsAction->setShortcut(QKeySequence(Qt::CTRL | Qt::Key_1));
    auto *listAction = new QAction(QIcon::fromTheme(QStringLiteral("view-list-details"),
                                                    QIcon::fromTheme(QStringLiteral("view-list-text"))),
                                   tr("&List"), layoutGroup);
    listAction->setCheckable(true);
    listAction->setShortcut(QKeySequence(Qt::CTRL | Qt::Key_2));
    auto *blueprintAction = new QAction(QIcon::fromTheme(QStringLiteral("distribute-graph"),
                                                         QIcon::fromTheme(QStringLiteral("network-workgroup"))),
                                        tr("&Blueprint"), layoutGroup);
    blueprintAction->setCheckable(true);
    blueprintAction->setShortcut(QKeySequence(Qt::CTRL | Qt::Key_3));
    blueprintAction->setToolTip(tr("Node editor: connect devices and applications with wires"));
    if (settings->layout() == QLatin1String("list"))
        listAction->setChecked(true);
    else if (settings->layout() == QLatin1String("blueprint"))
        blueprintAction->setChecked(true);
    else
        stripsAction->setChecked(true);
    connect(blueprintAction, &QAction::triggered, this,
            [] { AppSettings::instance()->setLayout(QStringLiteral("blueprint")); });
    connect(stripsAction, &QAction::triggered, this, [] { AppSettings::instance()->setLayout(QStringLiteral("strips")); });
    connect(listAction, &QAction::triggered, this, [] { AppSettings::instance()->setLayout(QStringLiteral("list")); });

    // Menus ---------------------------------------------------------------
    QMenu *file = menuBar->addMenu(tr("&File"));
    file->addAction(newDevice);
    file->addAction(manage);
    file->addSeparator();
    file->addAction(settingsAction);
    file->addSeparator();
    file->addAction(quit);

    QMenu *devices = menuBar->addMenu(tr("&Devices"));
    devices->addAction(newDevice);
    devices->addSeparator();
    devices->addAction(mergeOut);
    devices->addAction(mergeIn);
    devices->addAction(cloneOut);
    devices->addAction(cloneIn);
    devices->addSeparator();
    devices->addAction(manage);

    QMenu *view = menuBar->addMenu(tr("&View"));
    view->addAction(stripsAction);
    view->addAction(listAction);
    view->addAction(blueprintAction);
    view->addSeparator();
    QMenu *themeMenu = view->addMenu(tr("&Theme"));
    auto *themeGroup = new QActionGroup(themeMenu);
    for (const QString &id : ThemeManager::themeIds()) {
        QAction *a = themeMenu->addAction(ThemeManager::displayName(id));
        a->setCheckable(true);
        a->setChecked(settings->theme() == id);
        themeGroup->addAction(a);
        connect(a, &QAction::triggered, this, [id] { AppSettings::instance()->setTheme(id); });
    }
    QMenu *langMenu = view->addMenu(tr("&Language"));
    auto *langGroup = new QActionGroup(langMenu);
    const QList<QPair<QString, QString>> langs = {{QStringLiteral("system"), tr("System language")},
                                                  {QStringLiteral("tr"), QStringLiteral("Türkçe")},
                                                  {QStringLiteral("en"), QStringLiteral("English")}};
    for (const auto &l : langs) {
        QAction *a = langMenu->addAction(l.second);
        a->setCheckable(true);
        a->setChecked(settings->language() == l.first);
        langGroup->addAction(a);
        connect(a, &QAction::triggered, this, [code = l.first] { AppSettings::instance()->setLanguage(code); });
    }
    view->addSeparator();
    QAction *meters = view->addAction(tr("Level &meters"));
    meters->setCheckable(true);
    meters->setChecked(settings->metersEnabled());
    connect(meters, &QAction::toggled, this, [](bool on) { AppSettings::instance()->setMetersEnabled(on); });

    QMenu *help = menuBar->addMenu(tr("&Help"));
    QAction *about = help->addAction(QIcon::fromTheme(QStringLiteral("help-about")), tr("&About VoiceController"));
    connect(about, &QAction::triggered, this, &MainWindow::showAbout);

    // Toolbar -------------------------------------------------------------
    m_toolBar = new QToolBar(tr("Main toolbar"), this);
    m_toolBar->setObjectName(QStringLiteral("MainToolBar"));
    m_toolBar->setMovable(false);
    m_toolBar->setIconSize(QSize(18, 18));
    m_toolBar->setToolButtonStyle(Qt::ToolButtonTextBesideIcon);
    m_toolBar->addAction(newDevice);
    m_toolBar->addAction(mergeOut);
    m_toolBar->addAction(mergeIn);
    m_toolBar->addAction(manage);
    m_toolBar->addSeparator();
    m_toolBar->addAction(stripsAction);
    m_toolBar->addAction(listAction);
    m_toolBar->addAction(blueprintAction);
    m_toolBar->addSeparator();
    m_toolBar->addAction(settingsAction);
    addToolBar(Qt::TopToolBarArea, m_toolBar);
}

void MainWindow::buildViews()
{
    destroyViews();
    m_strips = new StripView(m_ctx, m_stack);
    m_list = new ListView(m_ctx, m_stack);
    m_blueprint = new BlueprintView(m_ctx, m_stack);
    m_stack->addWidget(m_strips);
    m_stack->addWidget(m_list);
    m_stack->addWidget(m_blueprint);
    applyLayoutMode();
}

void MainWindow::destroyViews()
{
    if (m_strips) {
        m_stack->removeWidget(m_strips);
        delete m_strips;
        m_strips = nullptr;
    }
    if (m_list) {
        m_stack->removeWidget(m_list);
        delete m_list;
        m_list = nullptr;
    }
    if (m_blueprint) {
        m_stack->removeWidget(m_blueprint);
        delete m_blueprint;
        m_blueprint = nullptr;
    }
}

void MainWindow::applyLayoutMode()
{
    if (!m_backend || m_backend->state() != AudioBackend::State::Ready || !m_strips || !m_list || !m_blueprint) {
        m_stack->setCurrentWidget(m_overlay);
        return;
    }
    const QString layout = AppSettings::instance()->layout();
    if (layout == QLatin1String("list"))
        m_stack->setCurrentWidget(m_list);
    else if (layout == QLatin1String("blueprint"))
        m_stack->setCurrentWidget(m_blueprint);
    else
        m_stack->setCurrentWidget(m_strips);
}

void MainWindow::applyFrameless()
{
    const bool frameless = AppSettings::instance()->customTitleBar();
    const bool wasVisible = isVisible();
    const bool current = windowFlags() & Qt::FramelessWindowHint;
    if (current != frameless) {
        setWindowFlag(Qt::FramelessWindowHint, frameless);
        if (wasVisible)
            show();
    }
    m_titleBar->setVisible(frameless);
    const int w = frameless && !isMaximized() ? ThemeManager::instance()->frameLook().width : 0;
    setContentsMargins(w, w, w, w);
    updateGrips();
    update();
}

void MainWindow::updateGrips()
{
    const bool active = (windowFlags() & Qt::FramelessWindowHint) && !isMaximized() && !isFullScreen();
    const int g = 6;
    const QRect r = rect();
    for (EdgeGrip *grip : std::as_const(m_grips)) {
        grip->setVisible(active);
        if (!active)
            continue;
        const Qt::Edges e = grip->edges();
        QRect geo;
        if (e == Qt::LeftEdge)
            geo = QRect(0, g, g, r.height() - 2 * g);
        else if (e == Qt::RightEdge)
            geo = QRect(r.width() - g, g, g, r.height() - 2 * g);
        else if (e == Qt::TopEdge)
            geo = QRect(g, 0, r.width() - 2 * g, g / 2);
        else if (e == Qt::BottomEdge)
            geo = QRect(g, r.height() - g, r.width() - 2 * g, g);
        else if (e == (Qt::TopEdge | Qt::LeftEdge))
            geo = QRect(0, 0, g, g);
        else if (e == (Qt::TopEdge | Qt::RightEdge))
            geo = QRect(r.width() - g, 0, g, g);
        else if (e == (Qt::BottomEdge | Qt::LeftEdge))
            geo = QRect(0, r.height() - g, g, g);
        else
            geo = QRect(r.width() - g, r.height() - g, g, g);
        grip->setGeometry(geo);
        grip->raise();
    }
}

// ---- events -----------------------------------------------------------------------

void MainWindow::resizeEvent(QResizeEvent *event)
{
    QMainWindow::resizeEvent(event);
    updateGrips();
}

void MainWindow::changeEvent(QEvent *event)
{
    if (event->type() == QEvent::WindowStateChange) {
        if (m_titleBar)
            m_titleBar->updateMaximizeButton();
        applyFrameless();
    } else if (event->type() == QEvent::ActivationChange) {
        if (m_titleBar)
            m_titleBar->setActive(isActiveWindow());
        update();
    }
    QMainWindow::changeEvent(event);
}

void MainWindow::paintEvent(QPaintEvent *event)
{
    QMainWindow::paintEvent(event);
    if (!(windowFlags() & Qt::FramelessWindowHint) || isMaximized())
        return;

    const auto look = ThemeManager::instance()->frameLook();
    const QString theme = ThemeManager::instance()->current();
    QPainter p(this);
    const QRect r = rect();
    auto bevel = [&](const QRect &rc, const QColor &tl, const QColor &br) {
        p.setPen(tl);
        p.drawLine(rc.topLeft(), rc.topRight());
        p.drawLine(rc.topLeft(), rc.bottomLeft());
        p.setPen(br);
        p.drawLine(rc.bottomLeft(), rc.bottomRight());
        p.drawLine(rc.topRight(), rc.bottomRight());
    };

    if (theme == QLatin1String("win95")) {
        p.fillRect(r, palette().window());
        bevel(r.adjusted(0, 0, -1, -1), look.light, look.dark);
        bevel(r.adjusted(1, 1, -2, -2), Qt::white, look.inner);
    } else if (theme == QLatin1String("winxp") || theme == QLatin1String("win7")) {
        const bool active = isActiveWindow();
        QColor fill = active ? look.inner : look.inner.lighter(118);
        QPainterPath path;
        path.setFillRule(Qt::OddEvenFill);
        path.addRect(r);
        path.addRect(r.adjusted(look.width, look.width, -look.width, -look.width));
        if (theme == QLatin1String("win7")) {
            QLinearGradient g(r.topLeft(), r.bottomLeft());
            g.setColorAt(0, active ? look.light : look.light.lighter(108));
            g.setColorAt(1, fill);
            p.fillPath(path, g);
        } else {
            p.fillPath(path, fill);
        }
        p.setPen(active ? look.dark : look.dark.lighter(140));
        p.drawRect(r.adjusted(0, 0, -1, -1));
        p.setPen(look.dark.lighter(130));
        p.drawRect(r.adjusted(look.width - 1, look.width - 1, -look.width, -look.width));
    } else {
        p.setPen(look.light);
        p.drawRect(r.adjusted(0, 0, -1, -1));
    }
}

void MainWindow::closeEvent(QCloseEvent *event)
{
    AppSettings::instance()->setWindowGeometry(saveGeometry());
    QMainWindow::closeEvent(event);
}

// ---- settings ---------------------------------------------------------------------

void MainWindow::onSettingChanged(const QString &key)
{
    auto *s = AppSettings::instance();
    if (key == QLatin1String("ui/theme")) {
        ThemeManager::instance()->apply(s->theme());
        buildChrome(); // refresh checked theme in menus
        applyFrameless();
    } else if (key == QLatin1String("ui/layout")) {
        applyLayoutMode();
        buildChrome();
        applyFrameless();
    } else if (key == QLatin1String("ui/language")) {
        I18n::apply(s->language());
        buildChrome();
        applyFrameless();
        buildViews();
        updateStatus();
    } else if (key == QLatin1String("audio/backend")) {
        m_triedFallback = false;
        startBackend(s->backend());
    } else if (key == QLatin1String("audio/meters")) {
        if (m_backend)
            m_backend->setMetersEnabled(s->metersEnabled());
        buildChrome();
        applyFrameless();
    } else if (key == QLatin1String("audio/maxVolume")) {
        buildViews();
    } else if (key == QLatin1String("ui/customTitleBar")) {
        applyFrameless();
    }
}

void MainWindow::openSettings()
{
    SettingsDialog dlg(m_backend ? m_backend->name() : QStringLiteral("—"), this);
    if (dlg.exec() == QDialog::Accepted)
        dlg.apply();
}

void MainWindow::showAbout()
{
    QMessageBox::about(
        this, tr("About VoiceController"),
        tr("<h3>VoiceController %1</h3>"
           "<p>Per-application audio mixer and router for Linux, an alternative to Voicemeeter.</p>"
           "<p>Control the volume of every application separately, route any input or output to any other, "
           "and merge or clone devices.</p>"
           "<p>Backend: %2<br>Server: %3</p>")
            .arg(QApplication::applicationVersion(), m_backend ? m_backend->name() : QStringLiteral("—"),
                 m_backend ? m_backend->serverInfo() : QStringLiteral("—")));
}
