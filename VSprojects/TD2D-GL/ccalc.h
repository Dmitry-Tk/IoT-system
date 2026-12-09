/**
 *
 * Классическая конечно-разностная схема
 *
**/
#ifndef CCALC_H
#define CCALC_H

#include <QObject>
#include <complex>
#include <vector>
#include <iostream>
#include "params.h"

#define MaxThreadCount 12

using namespace std;

typedef float T;
/// размеры реальной системы
//const int Nx = 40;
//const T Lx = 0.204;//[nm]  => dx = 0.0051
//const int Ny = 1000;//
//const T Ly = 3200.0;//[nm] если dx -> dy => Ny = 627'451 !!! => конечно-разностная схема не вариант !
/// размеры моделируемой системы: Nx*Ny = 40.000 точек

const T Ly2Lx = 2.0;
const int Np = 100;
const T L = 2.0;

//const T Ly2Lx = 2.0;
//const int Np = 100;
//const T L = 1.0;

const int Nx = Np*Ly2Lx;// = 400
const int Ny = Np/Ly2Lx;// = 100
const T Lx = L*Ly2Lx;
const T Ly = L/Ly2Lx;
const T dx = Lx/(Nx-1);
const T dy = Ly/(Ny-1);
const T dx2 = dx*dx;
const T dy2 = dy*dy;
const T p2 = dx2/dy2;
const int N = 10;// число Фурье-компонент в Фурье-образе
/// константы
const T kappa = 58.0;
const int modulation[2] = {2, 1};
const T sigma = 1.42;
const complex<T> im = {0.0f, 1.0f};
const complex<T> czero = {0.0f, 0.0f};
///
/// \brief структура модели
///
struct SModel
{
    int counter = 0;
    const int counter_max = 5000;
    T dt = .025f;
    T t;
    T B = .5f;
    T J = .0f;
    complex<T> px = {.0f, .5f*dx*B};
    complex<T> py = {.0f, .5f*dy*B};
    T C[5] = { dt/kappa/kappa/dx/dx, dt/kappa/kappa/dy/dy,
                  .5f*B*dt/kappa/dx,    .5f*B*dt/kappa/dy, .25f*dt*B*B };

    const string Cstr[5] = {"dt/kappa^2/dx^2", "dt/kappa^2/dy^2",
                           "i*.5*dt*B/kappa/dx", "i*.5*dt*B/kappa/dy", ".25*dt*B^2"};

    complex<T>** psi = nullptr;
    complex<T>** npsi = nullptr;
    complex<T>** Ux = nullptr;
    complex<T>** Uy = nullptr;
    complex<T>** Vx = nullptr;
    complex<T>** Vy = nullptr;
    T** divJs = nullptr;    /**< распределение дивергенции сверхпровод. тока */
    T** phi = nullptr;      /**< распределение потенциала */
    T** f = nullptr;        /**< распределение каппа */
    T Uinstant, Uavg, Sum4Uavg, dUavg;
    T container[NU];
//    const float CritParam = 1e-4;//1.0e-7;//0.5e-7
    int countU;
    const int countU_max = 1000;//10.000
    const int countU_Max = NU*countU_max;
    /// вспомогательные величины
    T* x = nullptr;
    T* y = nullptr;
    T* ky = nullptr;        /**< набор значений волнового вектора */
    T** Fphi = nullptr;     /**< Фурье-образ потенциала */
    T** FdivJs = nullptr;   /**< Фурье-образ дивергенции сверхпровод. тока */
    T** Cos = nullptr;      /**< матрица Фурье-мод (собств.функций) по которым выполняется разложение */
    T delta_psi;

    bool boolElectricField = false;
    bool boolBoundCond4divJs;        /**< переключатель граничных условий */
    bool boolCalcMethod4Potential;   /**< переключатель методов решения уравнения Пуассона */
};

enum dependence {_J, _B};

class CCalc : public QObject
{
    Q_OBJECT
public:
    explicit CCalc(QObject *parent = nullptr);
    ~CCalc();
    void init();
    T getTime()
        { return m.t; }
    void updateMagneticField(T B);
    void updateInjectionCurrent(T J);
    void updateTimeStep(T dt);

    bool isTerminated;
    bool isFinished;
    int divider = 100;
    SModel m;
    float* data;

signals:
    void dataReady();
    void resetChart();
    void updateChart();
    void updateScatter(int, float);
    void setValue_B(double);
    void setValue_J(double);
    void processFinished();

    void NumerSolReady(bool);
    void AnalytSolReady(bool);

public slots:
    void process(); /**< без link variables однопоточные вычисления */
    void process2();/**< c link variables многопоточные вычисления */
    void process3();/**< для тестов */

    void setCalcMethod4Potential(bool boolCalcMethod4Potential)
    {
        m.boolCalcMethod4Potential = boolCalcMethod4Potential;
        cout << "the method of calculation of the potential : "
                  << ((m.boolCalcMethod4Potential) ? "Fourier" : "Relaxation") << endl;
    }
    void setBoolContinue(bool boolContinue)
    {
        this->boolContinue = boolContinue;
    }
    void setBoundCond4divJs(bool BoundCond4divJs)
    {
        m.boolBoundCond4divJs = BoundCond4divJs;
        cout << "bound conditions for div{Js}: "
                  << ((m.boolBoundCond4divJs) ? "my variant" : "Kapra") << endl;
    }
    void getNumerSol(bool);
    void getAnalytSol(bool);
    void fixData();
private:
    QList<double> listP;        /**< список значений изменяющегося параметра: P = J|B */
    bool boolListP = true;      /**< список заданий (true) или одиночное моделирование (false)*/
    dependence dep = _J;        /**< зависимость U от какого параметра будет измеряться */
    bool boolContinue = false;  /**< продолжить вычисления с прежними данными */

    void getListP();
    void get_parallel_psi();
    void get_parallel_divJs();
    void get_parallel_FdivJs();
    void get_parallel_Fphi();
    void get_parallel_Potential();
    void get_parallel_Potential2(float delta_max = 1e-4);

    T U(float x, float y);
    T V(float x, float y);
    T U2(float x, float y);
    T V2(float x, float y);
};

#endif // CCALC_H
