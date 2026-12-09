#ifndef QTPLOTTER_H
#define QTPLOTTER_H

#include <QObject>
#include <QWidget>
#include <QChartView>
#include <QChart>
#include <QLineSeries>
#include <QScatterSeries>
#include "ccalc.h"
#include "params.h"

#define NLines Nlines+1

using namespace QtCharts;

class QtPlotter : public QChartView
{
    Q_OBJECT

public:
    QtPlotter(QWidget *parent = nullptr);
    ~QtPlotter()
    {};

    QChart chart;
    QLineSeries line[NLines];
    QScatterSeries scatter;

    void CreateAxesAndSeries();
    void set_pointers2data(int* counter, float* data)
    {
        this->counter = counter;
        this->data = data;
    }
    void setCalc(CCalc* calc)
    {
        this->calc = calc;
    }
    CCalc* calc;

public slots:
    void onUpdateChart();
    void onUpdateScatter(int, float);
    void onResetChart();
    void setAutoZoom(bool autoZoom);
    void setBlockRedrawing(bool);

protected:
//    void mouseMoveEvent(QMouseEvent *event) override;
//    void keyPressEvent(QKeyEvent* event) override;
//    void keyReleaseEvent(QKeyEvent* event) override;

private:
    bool autoZoom = true;
    float min, max;
    float *data;
    int *counter, counter_start;
    bool trigger;
    int count1;
};

#endif // QTPLOTTER_H
