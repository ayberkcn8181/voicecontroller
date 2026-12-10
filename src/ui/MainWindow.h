#pragma once

#include "Mixer.h"

#include <QMainWindow>
#include <QTimer>

class AudioBackend;
class BlueprintView;
class EdgeGrip;
class ListView;
class QActionGroup;
class QLabel;
class QStackedWidget;
class QToolBar;
class RouteManager;
class StripView;
class TitleBar;

class MainWindow : public QMainWindow
{
    Q_OBJECT
public:
    explicit MainWindow(QWidget *parent = nullptr);
    ~MainWindow() override;

protected:
    void closeEvent(QCloseEvent *event) override;
    void changeEvent(QEvent *event) override;
    void paintEvent(QPaintEvent *event) override;
    void resizeEvent(QResizeEvent *event) override;

private:
    void startBackend(const QString &preference);
    void stopBackend();
    void onBackendState();
    void buildChrome();
    void buildViews();
    void destroyViews();
    void applyLayoutMode();
    void applyFrameless();
    void updateGrips();
    void updateStatus();
    void onSettingChanged(const QString &key);
    void openSettings();
    void showAbout();

    AudioBackend *m_backend = nullptr;
    RouteManager *m_routes = nullptr;
    MixerContext m_ctx;
    bool m_triedFallback = false;

    QWidget *m_menuHost = nullptr;
    TitleBar *m_titleBar = nullptr;
    QToolBar *m_toolBar = nullptr;
    QStackedWidget *m_stack = nullptr;
    QLabel *m_overlay = nullptr;
    StripView *m_strips = nullptr;
    ListView *m_list = nullptr;
    BlueprintView *m_blueprint = nullptr;
    QLabel *m_statusText = nullptr;
    QLabel *m_statusBackend = nullptr;
    QList<EdgeGrip *> m_grips;
    QTimer m_meterTimer;
    QTimer m_retryTimer;
};
