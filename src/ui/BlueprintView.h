#pragma once

#include "Mixer.h"

#include <QGraphicsObject>
#include <QGraphicsView>
#include <QHash>
#include <QPointer>
#include <QSet>
#include <QTimer>
#include <QWidget>

class BlueprintView;
class BlueprintWire;
class QGraphicsPathItem;
class QGraphicsScene;
class QLabel;

// One audio device / application drawn as a node of the graph.
class BlueprintNode : public QGraphicsObject
{
    Q_OBJECT
public:
    static constexpr qreal Width = 236;
    static constexpr qreal Height = 94;
    static constexpr qreal HeaderHeight = 28;

    BlueprintNode(BlueprintView *view, const AudioNode &node);

    BlueprintView *view() const { return m_view; }
    NodeId nodeId() const { return m_node.id; }
    const AudioNode &audioNode() const { return m_node; }
    void setAudioNode(const AudioNode &node, bool isDefault, const QString &busLabel, bool canReceive);
    void setPeak(float linear);
    float peak() const { return m_rawPeak; }

    bool hasInput() const { return m_hasInput; }
    bool hasOutput() const { return m_hasOutput; }
    QPointF inputPin() const;  // scene coordinates
    QPointF outputPin() const; // scene coordinates
    QColor accent() const;
    void setHighlight(int mode); // 0 none, 1 valid drop target, 2 hovered drop target
    void addWire(BlueprintWire *w) { m_wires.insert(w); }
    void removeWire(BlueprintWire *w) { m_wires.remove(w); }

    QString positionKey() const;

    QRectF boundingRect() const override;
    void paint(QPainter *painter, const QStyleOptionGraphicsItem *option, QWidget *widget) override;

protected:
    QVariant itemChange(GraphicsItemChange change, const QVariant &value) override;
    void mousePressEvent(QGraphicsSceneMouseEvent *event) override;
    void mouseMoveEvent(QGraphicsSceneMouseEvent *event) override;
    void mouseReleaseEvent(QGraphicsSceneMouseEvent *event) override;
    void hoverMoveEvent(QGraphicsSceneHoverEvent *event) override;
    void contextMenuEvent(QGraphicsSceneContextMenuEvent *event) override;

private:
    enum class Part { None, InPin, OutPin, Volume, Mute, Default };
    Part partAt(const QPointF &pos) const;
    QRectF volumeTrack() const;
    QRectF muteRect() const;
    QRectF defaultRect() const;
    void setVolumeFromX(qreal x);

    BlueprintView *m_view;
    AudioNode m_node;
    bool m_isDefault = false;
    bool m_canReceive = false;
    bool m_hasInput = false;
    bool m_hasOutput = false;
    QString m_busLabel;
    float m_rawPeak = 0.0f;
    double m_meter = 0.0;
    int m_highlight = 0;

    enum class Drag { None, Connect, Volume, Move };
    Drag m_drag = Drag::None;
    double m_dragVolume = 0.0;
    QSet<BlueprintWire *> m_wires;
};

// A connection between two nodes.
class BlueprintWire : public QGraphicsItem
{
public:
    enum class Type { StreamOutput, Route, Recording };

    BlueprintWire(BlueprintNode *from, BlueprintNode *to, Type type);
    ~BlueprintWire() override;

    BlueprintNode *from() const { return m_from; }
    BlueprintNode *to() const { return m_to; }
    Type wireType() const { return m_type; }
    void updatePath();
    void advanceFlow();

    QRectF boundingRect() const override;
    QPainterPath shape() const override;
    void paint(QPainter *painter, const QStyleOptionGraphicsItem *option, QWidget *widget) override;

    static QPainterPath curve(const QPointF &a, const QPointF &b);

protected:
    void hoverEnterEvent(QGraphicsSceneHoverEvent *event) override;
    void hoverLeaveEvent(QGraphicsSceneHoverEvent *event) override;
    void contextMenuEvent(QGraphicsSceneContextMenuEvent *event) override;

private:
    BlueprintNode *m_from;
    BlueprintNode *m_to;
    Type m_type;
    QPainterPath m_path;
    qreal m_phase = 0.0;
    bool m_hover = false;
};

// The zoomable, pannable canvas.
class BlueprintCanvas : public QGraphicsView
{
    Q_OBJECT
public:
    BlueprintCanvas(BlueprintView *view, QGraphicsScene *scene);
    void zoomBy(qreal factor);

protected:
    void drawBackground(QPainter *painter, const QRectF &rect) override;
    void wheelEvent(QWheelEvent *event) override;
    void mousePressEvent(QMouseEvent *event) override;
    void mouseMoveEvent(QMouseEvent *event) override;
    void mouseReleaseEvent(QMouseEvent *event) override;
    void keyPressEvent(QKeyEvent *event) override;
    void contextMenuEvent(QContextMenuEvent *event) override;

private:
    BlueprintView *m_view;
    bool m_panning = false;
    QPoint m_panStart;
};

// Blueprint editor: every device and application is a node, every
// routing decision is a wire that can be drawn or cut with the mouse.
class BlueprintView : public QWidget
{
    Q_OBJECT
public:
    explicit BlueprintView(const MixerContext &ctx, QWidget *parent = nullptr);
    ~BlueprintView() override;

    void tickMeters();
    const MixerContext &context() const { return m_ctx; }

    // Used by the graph items.
    void beginConnection(BlueprintNode *from, const QPointF &scenePos);
    void updateConnection(const QPointF &scenePos);
    void endConnection(const QPointF &scenePos);
    void nodeDropped(BlueprintNode *node);
    void disconnectWire(BlueprintWire *wire);
    void deleteSelection();
    void showCanvasMenu(const QPoint &globalPos, const QPointF &scenePos);
    void showMessage(const QString &text);

    void autoArrange();
    void fitAll();

private:
    void scheduleSync();
    void sync();
    void syncWires();
    BlueprintNode *dropTargetAt(const QPointF &scenePos) const;
    bool canConnect(const BlueprintNode *from, const BlueprintNode *to) const;
    void connectNodes(BlueprintNode *from, BlueprintNode *to);
    QPointF freeSpotInColumn(int column) const;
    static int columnFor(const AudioNode &n);
    void loadPositions();
    void savePositions();

    MixerContext m_ctx;
    QGraphicsScene *m_scene;
    BlueprintCanvas *m_canvas;
    QLabel *m_hint;
    QHash<NodeId, BlueprintNode *> m_nodes;
    QHash<QString, BlueprintWire *> m_wires;
    QHash<NodeId, QString> m_nodeSigs;
    QVariantMap m_positions;
    QTimer m_syncTimer;
    QTimer m_hintTimer;
    bool m_firstFit = true;

    BlueprintNode *m_connectFrom = nullptr;
    QGraphicsPathItem *m_pending = nullptr;
    BlueprintNode *m_hovered = nullptr;
};
