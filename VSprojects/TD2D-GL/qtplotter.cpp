#include "qtplotter.h"
#include <qdebug.h>
#include <iostream>
#include <QValueAxis>

static const QColor colorID[NLines] = { Qt::green, Qt::red, Qt::blue, Qt::magenta, Qt::black };
//Qt::magenta, Qt::cyan, Qt::yellow,
//Qt::darkGreen, Qt::darkRed, Qt::darkBlue,
//Qt::darkMagenta, Qt::darkCyan, Qt::darkYellow

QtPlotter::QtPlotter(QWidget* parent) : QChartView(parent)
{
    setChart( &chart );
    setRubberBand( QChartView::RectangleRubberBand );
//    setDragMode( QGraphicsView::RubberBandDrag );

//    chart.setTheme( QChart::ChartTheme::ChartThemeDark );
    CreateAxesAndSeries();
    chart.legend()->setFont(QFont("Times New Roman", 18));
    QList<QAbstractAxis*> axes = chart.axes();
    axes[0]->setTitleFont(QFont("Times New Roman", 20));
    axes[1]->setTitleFont(QFont("Times New Roman", 20));
    min = 1.0/0.0;
    max =-1.0/0.0;
}

void QtPlotter::CreateAxesAndSeries()
{
    for (int j = 0; j < NLines; j++)
    {
        chart.addSeries( &line[j] );
        line[j].setPen( QPen( colorID[j], (j < NLines-1) ? 3.0 : 1.5) );
        switch (j)
        {
            case 0:
                line[j].setName("|Ψ(t+Δt) - Ψ(t)|^2");
                break;
            case 1:
                line[j].setName("U(t)");
                break;
            case 2:
                line[j].setName("\u27E8U(t)\u27E9");
                break;
            case 3:
                line[j].setName("|\u27E8U(t+Δt)\u27E9 - \u27E8U(t)\u27E9|");
                break;
            case 4:
                line[j].setName("crit.param.");
                break;
        }
    }
    line[NLines-1] << QPointF(CritParam, 0) << QPointF(CritParam, 0);
    for (int j = 0; j < 10; j++)
        scatter << QPointF(0, 0);
    scatter.setPen( QPen( Qt::darkMagenta, 3.0 ));
    scatter.setBrush( QBrush( Qt::darkMagenta ) );
    scatter.setBorderColor( Qt::darkMagenta );
    scatter.setMarkerSize( 8.0 );
    scatter.setName("array |Δ\u27E8U(t)\u27E9|");
    chart.addSeries( &scatter );

    chart.createDefaultAxes();
    QList<QAbstractAxis*> axes = chart.axes();
    axes[0]->setTitleText("counter");
    axes[1]->setTitleText("data");
    /// тест

}

void QtPlotter::onResetChart()
{
    min = 1.0/0.0;
    max =-1.0/0.0;
    trigger = true;
    for (int j = 0; j < NLines; j++)
        line[j].clear();
    line[NLines-1] << QPointF(0.f, CritParam) << QPointF(0.f, CritParam);
    for (int j = 0; j < 10; j++)
        scatter.replace(j, QPointF(0, 0));
}

void QtPlotter::onUpdateChart()
{
    /// фиксация старта нового графика в рамках одной и той же симуляции
    if (trigger)
    {
        counter_start = *counter;
        trigger = false;
        count1 = 0;
    }
    /// обновление границ графика
    if (autoZoom)
    {
        QList<QAbstractAxis*> axes = chart.axes();
        axes[0]->setRange(0, *counter - counter_start);
        axes[1]->setRange(min, max);
    }
    /// обновление данных
    for (int j = 0; j < NLines-1; j++)
    {
        line[j] << QPointF((float)(*counter - counter_start), data[j]);
        if (j == NLines-1)// масштабирование по dUavg
        {
            if (min > data[j])
                min = data[j];
            if (max < data[j])
                max = data[j];
        }
    }
    line[NLines-1].replace(1, QPointF((float)(*counter - counter_start), CritParam));
}

void QtPlotter::onUpdateScatter(int counter, float value)
{
    count1++;
    if (count1 == NU)
        count1 = 0;
    scatter.replace(count1, QPointF((float)(counter - counter_start), value));
}

void QtPlotter::setBlockRedrawing(bool blockRedrawing)
{
    if (blockRedrawing)
    {
        QObject::disconnect(calc, &CCalc::updateChart, this, &QtPlotter::onUpdateChart);
        QObject::disconnect(calc, &CCalc::updateScatter, this, &QtPlotter::onUpdateScatter);
    }
    else
    {
        QObject::connect(calc, &CCalc::updateChart, this, &QtPlotter::onUpdateChart);
        QObject::connect(calc, &CCalc::updateScatter, this, &QtPlotter::onUpdateScatter);
    }
}

void QtPlotter::setAutoZoom(bool autoZoom)
{
    this->autoZoom = autoZoom;
}
/////
///// нажатие Ctrl -> блокировка выделения региона(возникновения ленты)
//void QtPlotter::keyPressEvent(QKeyEvent* event)
//{
//    if (event->modifiers() == Qt::ControlModifier)
//        setDragMode(QGraphicsView::NoDrag);

//    QGraphicsView::keyPressEvent(event);
//}
/////
///// отжатие Ctrl -> разблокировка выделения региона(возникновения ленты)
//void QtPlotter::keyReleaseEvent(QKeyEvent* event)
//{
//    if (event->modifiers() != Qt::ControlModifier)
//        setDragMode(QGraphicsView::RubberBandDrag);
////    setDragMode(QGraphicsView::ru);

//    QGraphicsView::keyReleaseEvent(event);
//}
///
/// обработчик движения мыши над плоттером
/// нажатие Ctrl + MouseLeftButton вместе с движением мыши -> сдвигает график
//void QtPlotter::mouseMoveEvent(QMouseEvent *event)
//{
//    /// сдвиг графика
//    static QPoint prevMousePos = event->pos();
//    if (event->modifiers() == Qt::ControlModifier && event->buttons() == Qt::LeftButton)
//    {
//        QList<QAbstractAxis*> axes = chart.axes();
//        QPointF shift = chart.mapToValue(prevMousePos) - chart.mapToValue(event->pos());
//        QValueAxis* axX = static_cast<QValueAxis*>(axes[0]);
//        QValueAxis* axY = static_cast<QValueAxis*>(axes[1]);
//        axes[0]->setRange(axX->min() + shift.x(), axX->max() + shift.x());
//        axes[1]->setRange(axY->min() + shift.y(), axY->max() + shift.y());
//    }
//}
