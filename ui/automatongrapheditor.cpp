#include "ui/automatongrapheditor.h"

#include <QEvent>
#include <QGraphicsItem>
#include <QGraphicsPolygonItem>
#include <QGraphicsRectItem>
#include <QGraphicsScene>
#include <QGraphicsSceneMouseEvent>
#include <QGraphicsSimpleTextItem>
#include <QInputDialog>
#include <QFontMetricsF>
#include <QHash>
#include <QJsonArray>
#include <QKeyEvent>
#include <QLineF>
#include <QLineEdit>
#include <QMouseEvent>
#include <QPainter>
#include <QPainterPathStroker>
#include <QPalette>
#include <QScrollBar>
#include <QStyleOptionGraphicsItem>
#include <QWheelEvent>

#include <algorithm>
#include <cmath>
#include <utility>

namespace {
constexpr qreal kVertexRadius = 34.0;
constexpr qreal kVertexInset = 80.0;
constexpr qreal kMinZoom = 0.6;
constexpr qreal kMaxZoom = 1.6;

QPointF boundedPoint(QPointF point, const QRectF& bounds) {
    if (!std::isfinite(point.x())) point.setX(0);
    if (!std::isfinite(point.y())) point.setY(0);
    return {qBound(bounds.left(), point.x(), bounds.right()),
            qBound(bounds.top(), point.y(), bounds.bottom())};
}

QPointF normalized(const QPointF& value) {
    const qreal length = std::hypot(value.x(), value.y());
    return length > 0.001 ? value / length : QPointF(1.0, 0.0);
}

QString statePart(const QString& label) {
    return label.section(QLatin1Char('/'), 0, 0).trimmed();
}
}

class GraphVertexItem final : public QGraphicsEllipseItem {
public:
    GraphVertexItem(AutomatonGraphEditor* owner, int id, const QString& label)
        : QGraphicsEllipseItem(-kVertexRadius, -kVertexRadius,
                               kVertexRadius * 2, kVertexRadius * 2),
          m_owner(owner), m_id(id), m_label(label),
          m_text(new QGraphicsSimpleTextItem(this)) {
        setFlags(ItemIsMovable | ItemIsSelectable | ItemSendsGeometryChanges);
        // The bounding rectangle must cover the widest pen used by paint().
        setPen(QPen(Qt::black, 3.0));
        setZValue(2.0);
        m_text->setAcceptedMouseButtons(Qt::NoButton);
        updateText();
    }

    int id() const { return m_id; }
    QString label() const { return m_label; }
    void setLabel(const QString& value) {
        m_label = value.trimmed();
        updateText();
    }
    void setColors(const QColor& outline, const QColor& fill,
                   const QColor& text) {
        m_outline = outline;
        m_fill = fill;
        m_text->setBrush(text);
        update();
    }
    void attach(GraphEdgeItem* edge) { if (!m_edges.contains(edge)) m_edges.append(edge); }
    void detach(GraphEdgeItem* edge) { m_edges.removeAll(edge); }
    const QVector<GraphEdgeItem*>& attachedEdges() const { return m_edges; }

protected:
    QVariant itemChange(GraphicsItemChange change, const QVariant& value) override;
    void mouseDoubleClickEvent(QGraphicsSceneMouseEvent* event) override {
        m_owner->editVertex(this);
        event->accept();
    }
    void paint(QPainter* painter, const QStyleOptionGraphicsItem* option,
               QWidget*) override {
        QColor outline = m_outline;
        QPen pen(outline, option->state & QStyle::State_Selected ? 3.0 : 2.0);
        if (option->state & QStyle::State_Selected) pen.setStyle(Qt::DashLine);
        painter->setPen(pen);
        painter->setBrush(m_fill);
        painter->drawEllipse(rect());
    }

private:
    void updateText() {
        m_text->setText(QFontMetricsF(m_text->font()).elidedText(
            m_label.isEmpty() ? QStringLiteral("?") : m_label, Qt::ElideRight, 144));
        setToolTip(m_label);
        const QRectF bounds = m_text->boundingRect();
        m_text->setPos(-bounds.width() / 2.0, -bounds.height() / 2.0);
    }

    AutomatonGraphEditor* m_owner;
    int m_id;
    QString m_label;
    QGraphicsSimpleTextItem* m_text;
    QVector<GraphEdgeItem*> m_edges;
    QColor m_outline;
    QColor m_fill;
};

class GraphEdgeItem final : public QGraphicsPathItem {
public:
    GraphEdgeItem(AutomatonGraphEditor* owner, GraphVertexItem* from,
                  GraphVertexItem* to, const QString& label,
                  const QPointF& controlOffset)
        : m_owner(owner), m_from(from), m_to(to), m_label(label),
          m_controlOffset(controlOffset),
          m_labelBackground(new QGraphicsRectItem(this)),
          m_text(new QGraphicsSimpleTextItem(this)),
          m_arrow(new QGraphicsPolygonItem(this)) {
        setFlags(ItemIsSelectable);
        setZValue(1.0);
        setCursor(Qt::SizeAllCursor);
        m_text->setAcceptedMouseButtons(Qt::NoButton);
        m_labelBackground->setAcceptedMouseButtons(Qt::NoButton);
        m_arrow->setAcceptedMouseButtons(Qt::NoButton);
        m_labelBackground->setZValue(1.0);
        m_arrow->setZValue(1.0);
        m_text->setZValue(2.0);
        m_from->attach(this);
        m_to->attach(this);
        updateGeometry();
    }

    GraphVertexItem* from() const { return m_from; }
    GraphVertexItem* to() const { return m_to; }
    QString label() const { return m_label; }
    QPointF controlOffset() const { return m_controlOffset; }
    void setLabel(const QString& value) {
        m_label = value.trimmed();
        updateGeometry();
    }
    void setControlOffset(const QPointF& value) {
        m_controlOffset = value;
        updateGeometry();
    }
    void setColors(const QColor& edge, const QColor& text,
                   const QColor& labelBackground) {
        m_edgeColor = edge;
        m_text->setBrush(text);
        m_labelBackground->setBrush(labelBackground);
        m_labelBackground->setPen(QPen(edge, 0.8));
        m_arrow->setBrush(edge);
        m_arrow->setPen(QPen(edge));
        update();
    }
    void updateGeometry() {
        QPainterPath curve;
        const auto controlBounds = AutomatonGraphEditor::workspaceRect().adjusted(60, 60, -60, -60);
        QPointF arrowDirection;
        if (m_from == m_to) {
            QPointF offset = m_controlOffset;
            if (std::hypot(offset.x(), offset.y()) < 30.0)
                offset = QPointF(0.0, -85.0);
            const QPointF center = m_from->scenePos();
            const QPointF farPoint = boundedPoint(center + offset, controlBounds);
            m_controlOffset = farPoint - center;
            const QPointF direction = normalized(m_controlOffset);
            const QPointF side(-direction.y(), direction.x());
            const QPointF start = center + direction * kVertexRadius - side * 15.0;
            const QPointF end = center + direction * kVertexRadius + side * 15.0;
            curve.moveTo(start);
            curve.cubicTo(farPoint - side * 50.0, farPoint + side * 50.0, end);
            arrowDirection = normalized(end - (farPoint + side * 50.0));
        } else {
            const QPointF first = m_from->scenePos();
            const QPointF second = m_to->scenePos();
            const QPointF middle = (first + second) / 2.0;
            const QPointF control = boundedPoint(middle + m_controlOffset, controlBounds);
            m_controlOffset = control - middle;
            const QPointF start = first + normalized(control - first) * kVertexRadius;
            const QPointF end = second - normalized(second - control) * kVertexRadius;
            curve.moveTo(start);
            curve.quadTo(control, end);
            arrowDirection = normalized(end - control);
        }
        setPath(curve);

        const QPointF tip = curve.pointAtPercent(1.0);
        const QPointF side(-arrowDirection.y(), arrowDirection.x());
        QPolygonF arrow;
        arrow << tip
              << tip - arrowDirection * 12.0 + side * 6.0
              << tip - arrowDirection * 12.0 - side * 6.0;
        m_arrow->setPolygon(arrow);

        m_text->setText(m_label.isEmpty() ? QStringLiteral("?") : m_label);
        const QPointF labelPosition = curve.pointAtPercent(0.5);
        const QRectF textBounds = m_text->boundingRect();
        const QPointF textPosition(labelPosition.x() - textBounds.width() / 2.0,
                                   labelPosition.y() - textBounds.height() / 2.0);
        m_text->setPos(textPosition);
        m_labelBackground->setRect(textBounds.adjusted(-4, -2, 4, 2));
        m_labelBackground->setPos(textPosition);
    }

    QPainterPath shape() const override {
        QPainterPathStroker stroker;
        stroker.setWidth(14.0);
        return stroker.createStroke(path());
    }

    QRectF boundingRect() const override {
        return path().controlPointRect().adjusted(-8, -8, 8, 8);
    }

protected:
    void mousePressEvent(QGraphicsSceneMouseEvent* event) override {
        if (event->button() == Qt::LeftButton) {
            if (!event->modifiers().testFlag(Qt::ControlModifier) && scene())
                scene()->clearSelection();
            m_dragging = true;
            setSelected(true);
            event->accept();
            return;
        }
        QGraphicsPathItem::mousePressEvent(event);
    }
    void mouseMoveEvent(QGraphicsSceneMouseEvent* event) override {
        if (!m_dragging) {
            QGraphicsPathItem::mouseMoveEvent(event);
            return;
        }
        const QPointF base = m_from == m_to
            ? m_from->scenePos()
            : (m_from->scenePos() + m_to->scenePos()) / 2.0;
        setControlOffset(event->scenePos() - base);
        event->accept();
    }
    void mouseReleaseEvent(QGraphicsSceneMouseEvent* event) override {
        m_dragging = false;
        QGraphicsPathItem::mouseReleaseEvent(event);
    }
    void mouseDoubleClickEvent(QGraphicsSceneMouseEvent* event) override {
        m_owner->editEdge(this);
        event->accept();
    }
    void paint(QPainter* painter, const QStyleOptionGraphicsItem* option,
               QWidget*) override {
        QPen pen(m_edgeColor,
                 option->state & QStyle::State_Selected ? 3.0 : 1.8);
        if (option->state & QStyle::State_Selected) pen.setStyle(Qt::DashLine);
        painter->setPen(pen);
        painter->setBrush(Qt::NoBrush);
        painter->drawPath(path());
    }

private:
    AutomatonGraphEditor* m_owner;
    GraphVertexItem* m_from;
    GraphVertexItem* m_to;
    QString m_label;
    QPointF m_controlOffset;
    QGraphicsRectItem* m_labelBackground;
    QGraphicsSimpleTextItem* m_text;
    QGraphicsPolygonItem* m_arrow;
    QColor m_edgeColor;
    bool m_dragging = false;
};

QVariant GraphVertexItem::itemChange(GraphicsItemChange change,
                                     const QVariant& value) {
    if (change == ItemPositionChange)
        return boundedPoint(value.toPointF(), AutomatonGraphEditor::workspaceRect().adjusted(
            kVertexInset, kVertexInset, -kVertexInset, -kVertexInset));
    if (change == ItemPositionHasChanged) {
        for (GraphEdgeItem* edge : std::as_const(m_edges)) edge->updateGeometry();
    }
    return QGraphicsEllipseItem::itemChange(change, value);
}

AutomatonGraphEditor::AutomatonGraphEditor(QWidget* parent)
    : QGraphicsView(parent), m_scene(new QGraphicsScene(this)) {
    setScene(m_scene);
    setRenderHint(QPainter::Antialiasing);
    // At most ten vertices: repainting the small canvas avoids stale raster
    // fragments from cached items and partial updates during dragging/scrolling.
    setViewportUpdateMode(FullViewportUpdate);
    setDragMode(RubberBandDrag);
    setResizeAnchor(QGraphicsView::AnchorViewCenter);
    setFocusPolicy(Qt::StrongFocus);
    setMinimumHeight(380);
    // Never resize the scene or rebuild a spatial index inside an item move.
    // This canvas easily holds a 5 × 5 grid of vertices, while editing stays capped at 10.
    m_scene->setItemIndexMethod(QGraphicsScene::NoIndex);
    m_scene->setSceneRect(workspaceRect().adjusted(-40, -40, 40, 40));
    updatePalette();
}

void AutomatonGraphEditor::setTemplate(const Automaton& automaton) {
    m_kind = automaton.kind;
}

void AutomatonGraphEditor::clearGraph() {
    clearItems();
}

void AutomatonGraphEditor::clearItems() {
    m_layoutBeforeDrag.reset();
    m_vertices.clear();
    m_edges.clear();
    m_scene->clear();
    m_nextVertexId = 1;
    emit graphChanged();
}

QString AutomatonGraphEditor::nextVertexLabel() const {
    if (m_vertices.size() >= 10) return {};
    return QString("a%1").arg(m_vertices.size()) +
        (m_kind == AutomatonKind::Moore ? QStringLiteral(" / -") : QString());
}

QPointF AutomatonGraphEditor::nextVertexPosition() const {
    const int index = m_vertices.size();
    const qreal angle = index * 2.399963229728653;
    const qreal radius = 55.0 + 32.0 * std::sqrt(qreal(index));
    return QPointF(std::cos(angle) * radius, std::sin(angle) * radius);
}

void AutomatonGraphEditor::createVertex() {
    const auto label = nextVertexLabel();
    if (label.isEmpty() || !prepareEdit()) return;
    auto* vertex = new GraphVertexItem(this, m_nextVertexId++, label);
    vertex->setPos(nextVertexPosition());
    m_scene->addItem(vertex);
    m_vertices.append(vertex);
    m_scene->clearSelection();
    vertex->setSelected(true);
    updatePalette();
    centerOn(vertex);
    setFocus();
    emit graphChanged();
}

GraphVertexItem* AutomatonGraphEditor::vertexAt(const QPoint& viewportPosition) const {
    QGraphicsItem* item = itemAt(viewportPosition);
    while (item && !dynamic_cast<GraphVertexItem*>(item)) item = item->parentItem();
    return dynamic_cast<GraphVertexItem*>(item);
}

GraphVertexItem* AutomatonGraphEditor::selectedVertex() const {
    for (QGraphicsItem* item : m_scene->selectedItems())
        if (auto* vertex = dynamic_cast<GraphVertexItem*>(item)) return vertex;
    return nullptr;
}

GraphEdgeItem* AutomatonGraphEditor::createEdge(GraphVertexItem* from,
                                                GraphVertexItem* to,
                                                const QString& label,
                                                const QPointF& requestedOffset) {
    if (!from || !to) return nullptr;
    QPointF offset = requestedOffset;
    if (offset.isNull()) {
        int parallel = 0;
        for (const GraphEdgeItem* edge : m_edges) {
            if ((edge->from() == from && edge->to() == to) ||
                (edge->from() == to && edge->to() == from))
                ++parallel;
        }
        if (from == to) {
            offset = QPointF(0, -85 - parallel * 28);
        } else if (parallel > 0) {
            const QPointF direction = normalized(to->scenePos() - from->scenePos());
            const QPointF normal(-direction.y(), direction.x());
            const qreal distance = 32.0 * ((parallel + 1) / 2.0) *
                                   (parallel % 2 == 0 ? -1.0 : 1.0);
            offset = normal * distance;
        }
    }
    auto* edge = new GraphEdgeItem(this, from, to, label, offset);
    m_scene->addItem(edge);
    m_edges.append(edge);
    updatePalette();
    emit graphChanged();
    return edge;
}

void AutomatonGraphEditor::removeEdge(GraphEdgeItem* edge) {
    if (!edge) return;
    edge->from()->detach(edge);
    edge->to()->detach(edge);
    m_edges.removeAll(edge);
    m_scene->removeItem(edge);
    delete edge;
    emit graphChanged();
}

void AutomatonGraphEditor::removeVertex(GraphVertexItem* vertex) {
    if (!vertex) return;
    const QVector<GraphEdgeItem*> attached = vertex->attachedEdges();
    for (GraphEdgeItem* edge : attached)
        if (m_edges.contains(edge)) removeEdge(edge);
    m_vertices.removeAll(vertex);
    m_scene->removeItem(vertex);
    delete vertex;
    emit graphChanged();
}

void AutomatonGraphEditor::deleteLastVertex() {
    if (!m_vertices.isEmpty() && prepareEdit()) removeVertex(m_vertices.last());
    setFocus();
}

void AutomatonGraphEditor::setEditGuard(std::function<bool()> guard) {
    m_editGuard = std::move(guard);
}

bool AutomatonGraphEditor::prepareEdit() {
    if (m_editGuard && !m_editGuard()) return false;
    m_layoutBeforeDrag.reset();
    return true;
}

namespace {
QString editText(QWidget* parent, const QString& title, const QString& prompt,
                 const QString& value, bool* accepted) {
    QInputDialog dialog(parent);
    dialog.setWindowTitle(title); dialog.setLabelText(prompt);
    dialog.setInputMode(QInputDialog::TextInput); dialog.setTextValue(value);
    dialog.setOkButtonText(QObject::tr("Принять"));
    dialog.setCancelButtonText(QObject::tr("Отмена"));
    *accepted = dialog.exec() == QDialog::Accepted;
    return dialog.textValue();
}
}

void AutomatonGraphEditor::editVertex(GraphVertexItem* vertex) {
    if (m_kind == AutomatonKind::Mealy) return; // State names are fixed by the task.
    bool accepted = false;
    const auto state = statePart(vertex->label());
    const auto previous = vertex->label().section('/', 1).trimmed();
    const QString value = editText(this, tr("Выходы состояния %1").arg(state),
        tr("Пример ввода: «y0», «y1, y2», «-»"),
        previous, &accepted).trimmed();
    const auto outputs = value.isEmpty() ? QStringLiteral("-") : value;
    if (accepted && outputs != previous && prepareEdit()) {
        vertex->setLabel(state + QStringLiteral(" / ") + outputs);
        emit graphChanged();
    }
}

void AutomatonGraphEditor::editEdge(GraphEdgeItem* edge) {
    bool accepted = false;
    const QString hint = m_kind == AutomatonKind::Mealy
        ? tr("Пример ввода: «x1 / y1», «x1 / -; x2 / y2», «-»")
        : tr("Пример ввода: «x0», «x1, x2», «-»");
    const QString value = editText(this, tr("Подпись дуги"), hint,
        edge->label(), &accepted).trimmed();
    const auto label = value.isEmpty() ? QStringLiteral("-") : value;
    if (accepted && label != edge->label() && prepareEdit()) {
        edge->setLabel(label);
        emit graphChanged();
    }
}

void AutomatonGraphEditor::mousePressEvent(QMouseEvent* event) {
    if (event->button() == Qt::LeftButton &&
        event->modifiers().testFlag(Qt::ControlModifier)) {
        GraphVertexItem* source = selectedVertex();
        GraphVertexItem* target = vertexAt(event->position().toPoint());
        if (source && target) {
            if (prepareEdit()) {
                GraphEdgeItem* edge = createEdge(source, target);
                m_scene->clearSelection();
                edge->setSelected(true);
            }
            event->accept();
            setFocus();
            return;
        }
    }
    QGraphicsView::mousePressEvent(event);
    if (event->button() == Qt::LeftButton && m_scene->mouseGrabberItem())
        m_layoutBeforeDrag = graphLayout();
    setFocus();
}

AutomatonGraphEditor::GraphLayout AutomatonGraphEditor::graphLayout() const {
    GraphLayout layout;
    for (const auto* vertex : m_vertices) layout.positions.append(vertex->pos());
    for (const auto* edge : m_edges) layout.offsets.append(edge->controlOffset());
    return layout;
}

void AutomatonGraphEditor::mouseReleaseEvent(QMouseEvent* event) {
    QGraphicsView::mouseReleaseEvent(event);
    if (event->button() != Qt::LeftButton || !m_layoutBeforeDrag) return;
    const auto before = std::exchange(m_layoutBeforeDrag, std::nullopt);
    const auto current = graphLayout();
    if (current.positions == before->positions && current.offsets == before->offsets) return;
    if (prepareEdit()) {
        emit graphChanged();
        return;
    }
    // Restore the drawing in place so Cancel also preserves the zoom, scroll and selection.
    for (int i = 0; i < m_vertices.size(); ++i) m_vertices[i]->setPos(before->positions[i]);
    for (int i = 0; i < m_edges.size(); ++i) m_edges[i]->setControlOffset(before->offsets[i]);
}

void AutomatonGraphEditor::wheelEvent(QWheelEvent* event) {
    const int angleDelta = event->angleDelta().y();
    const int delta = angleDelta != 0 ? angleDelta : event->pixelDelta().y();
    if (!event->modifiers().testFlag(Qt::ControlModifier) || delta == 0) {
        QGraphicsView::wheelEvent(event);
        return;
    }

    event->accept();
    const qreal currentZoom = transform().m11();
    const qreal zoom = std::clamp(currentZoom * std::pow(1.1, delta / 120.0), kMinZoom, kMaxZoom);
    if (qFuzzyCompare(zoom, currentZoom)) return;

    const QPoint cursor = event->position().toPoint();
    const QPointF scenePoint = mapToScene(cursor);
    scale(zoom / currentZoom, zoom / currentZoom);

    // Keep the point under the cursor in place within the scrollable range.
    const QPoint offset = mapFromScene(scenePoint) - cursor;
    auto* horizontal = horizontalScrollBar();
    auto* vertical = verticalScrollBar();
    horizontal->setValue(horizontal->value() + offset.x());
    vertical->setValue(vertical->value() + offset.y());
}

void AutomatonGraphEditor::keyPressEvent(QKeyEvent* event) {
    if (event->key() == Qt::Key_Backspace || event->key() == Qt::Key_Delete) {
        if (GraphVertexItem* vertex = selectedVertex()) {
            deleteLastVertex();
        } else {
            const QList<QGraphicsItem*> selected = m_scene->selectedItems();
            if (selected.isEmpty()) deleteLastVertex();
            for (QGraphicsItem* item : selected) {
                if (auto* edge = dynamic_cast<GraphEdgeItem*>(item)) {
                    if (prepareEdit()) removeEdge(edge);
                    break;
                }
            }
        }
        event->accept();
        return;
    }
    QGraphicsView::keyPressEvent(event);
}

void AutomatonGraphEditor::changeEvent(QEvent* event) {
    QGraphicsView::changeEvent(event);
    if (event->type() == QEvent::PaletteChange) updatePalette();
}

void AutomatonGraphEditor::updatePalette() {
    setBackgroundBrush(palette().brush(QPalette::Base));
    const QColor outline = palette().color(QPalette::Highlight);
    const QColor fill = palette().color(QPalette::AlternateBase);
    const QColor background = palette().color(QPalette::Base);
    const QColor text = palette().color(QPalette::Text);
    for (GraphVertexItem* vertex : m_vertices)
        vertex->setColors(outline, fill, text);
    for (GraphEdgeItem* edge : m_edges)
        edge->setColors(text, text, background);
}

QRectF AutomatonGraphEditor::workspaceRect() {
    return {-800, -600, 1600, 1200};
}

void AutomatonGraphEditor::drawBackground(QPainter* painter, const QRectF& exposed) {
    painter->save();
    painter->setRenderHint(QPainter::Antialiasing, false);
    const auto base = palette().color(QPalette::Base);
    const auto text = palette().color(QPalette::Text);
    QColor outside = base;
    outside.setRedF(base.redF() * 0.92 + text.redF() * 0.08);
    outside.setGreenF(base.greenF() * 0.92 + text.greenF() * 0.08);
    outside.setBlueF(base.blueF() * 0.92 + text.blueF() * 0.08);
    painter->fillRect(exposed.toAlignedRect(), outside);
    painter->fillRect(workspaceRect().intersected(exposed.toAlignedRect()), base);
    painter->setRenderHint(QPainter::Antialiasing);
    QPen border(text, 1.5, Qt::DashLine);
    border.setCosmetic(true);
    painter->setPen(border);
    painter->setBrush(Qt::NoBrush);
    painter->drawRect(workspaceRect());
    painter->restore();
}

QVector<GraphVertexData> AutomatonGraphEditor::vertices() const {
    QVector<GraphVertexData> result;
    for (const GraphVertexItem* vertex : m_vertices)
        result.append({vertex->id(), vertex->label(), vertex->scenePos()});
    return result;
}

QVector<GraphEdgeData> AutomatonGraphEditor::edges() const {
    QVector<GraphEdgeData> result;
    for (const GraphEdgeItem* edge : m_edges) {
        result.append({edge->from()->id(), edge->to()->id(), edge->label(),
                       edge->controlOffset()});
    }
    return result;
}

QJsonObject AutomatonGraphEditor::toJson() const {
    QJsonArray vertexArray;
    for (const GraphVertexData& vertex : vertices()) {
        vertexArray.append(QJsonObject{
            {QStringLiteral("id"), vertex.id},
            {QStringLiteral("label"), vertex.label},
            {QStringLiteral("x"), vertex.position.x()},
            {QStringLiteral("y"), vertex.position.y()}});
    }
    QJsonArray edgeArray;
    for (const GraphEdgeData& edge : edges()) {
        edgeArray.append(QJsonObject{
            {QStringLiteral("from"), edge.fromId},
            {QStringLiteral("to"), edge.toId},
            {QStringLiteral("label"), edge.label},
            {QStringLiteral("controlX"), edge.controlOffset.x()},
            {QStringLiteral("controlY"), edge.controlOffset.y()}});
    }
    return QJsonObject{{QStringLiteral("vertices"), vertexArray},
                       {QStringLiteral("edges"), edgeArray}};
}

bool AutomatonGraphEditor::fromJson(const QJsonObject& object, QString* error) {
    clearItems();
    const auto fail = [this, error](const QString& message) {
        if (error) *error = message;
        clearItems();
        return false;
    };
    const QJsonValue vertexValue = object.value(QStringLiteral("vertices"));
    const QJsonValue edgeValue = object.value(QStringLiteral("edges"));
    if (!vertexValue.isArray() || !edgeValue.isArray())
        return fail(tr("Повреждены данные графического редактора."));
    if (vertexValue.toArray().size() > 10) return fail(tr("Допускается не более 10 вершин."));
    QHash<int, GraphVertexItem*> byId;
    for (const QJsonValue& value : vertexValue.toArray()) {
        if (!value.isObject())
            return fail(tr("Повреждена вершина сохранённого графа."));
        const QJsonObject item = value.toObject();
        const int id = item.value(QStringLiteral("id")).toInt(-1);
        const QString label = item.value(QStringLiteral("label")).toString();
        if (id < 0 || label.trimmed().isEmpty() || byId.contains(id))
            return fail(tr("Повреждена вершина сохранённого графа."));
        auto* vertex = new GraphVertexItem(this, id, label);
        vertex->setPos(item.value(QStringLiteral("x")).toDouble(),
                       item.value(QStringLiteral("y")).toDouble());
        m_scene->addItem(vertex);
        m_vertices.append(vertex);
        byId.insert(id, vertex);
        m_nextVertexId = qMax(m_nextVertexId, id + 1);
    }
    for (const QJsonValue& value : edgeValue.toArray()) {
        if (!value.isObject())
            return fail(tr("Повреждена дуга сохранённого графа."));
        const QJsonObject item = value.toObject();
        GraphVertexItem* from = byId.value(item.value(QStringLiteral("from")).toInt(-1));
        GraphVertexItem* to = byId.value(item.value(QStringLiteral("to")).toInt(-1));
        if (!from || !to)
            return fail(tr("Дуга сохранённого графа ссылается на неизвестную вершину."));
        createEdge(from, to, item.value(QStringLiteral("label")).toString(),
                   QPointF(item.value(QStringLiteral("controlX")).toDouble(),
                           item.value(QStringLiteral("controlY")).toDouble()));
    }
    updatePalette();
    centerOn(m_scene->itemsBoundingRect().center());
    emit graphChanged();
    return true;
}
