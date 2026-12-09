#include "ccalc.h"
//#include "unistd.h"
#include <QThreadPool>
#include <QDateTime>
#include <iostream>
#include <chrono>
#include <random>
//#include <execution>
#include <fstream>
#include <iomanip>//setw(..)
#include <thread>

/// Проблемы:
/// 1. график фазы psi имеет резкие ступенчатые границы, а часто вообще не рисуется из-за nan
/// 2. граничные условия в углах все равно работают не очень хорошо -> сильные ошибки
///    в распределении потенциала на границе -> (возможно) медленный выход на стационар.
///    состояние при моделировании
///
/// Изменения в программе, начиная с 12.11:
///       1) граничные условия для psi сделал вычисляемыми после вычислений во внутренней области
///          с использованием значений npsi (во внутренней области) новой итерации, или другими словами
///          ранее для вычисления npsi{=psi(t+dt)} на границе использовалась psi(t) предыдущей итерации,
///          теперь используется psi текущей итерации (т.е. psi(t+dt)=npsi);
///       2) был реализован подход к вычислению г.у. для уравнения Пуассона как у Капры, однако моделирование
///          показало худшие результаты
///       3) ранее в углах границы psi бралось как среднее арифметическое двух ближайших соседних
///          точек, теперь по расчётным формулам для границы, но адаптированным под угол, что вероятно снизило
///          осцилляции в углах;
///       4) разработан альтернативный подход к вычислению распределения потенциала (решению уравнения
///          Пуассона) - на основе решения уравнения теплопроводности с выходом на стационарное состояние,
///          которое соответствует решению уравнения Пуассона (вариант Романа)
///       5) наконец-то найдено точное решение уравнение Пуассона для применяемых г.у. для тестов,
///          на котором можно проверять численные алгоритмы решения
///      !6) зафиксирована предполагавшаяся проблема несоответствия численного решения уравнения Пуассона
///          методом Фурье точному решению - но до сих пор причина этого не установлена и проблема не устранена
///          хотя поведение распределения потенциала и результаты моделирования при использовании
///          этого алгоритма в конечном счёте весьма правдоподобны и реалистичны...
///          поиск решения проблемы продолжается...
///       7) устранены некоторые мелкие ошибки
///       8) реализовано ещё большое ускорение расчётов за счёт полной блокировки перерисовки выводимых
///          на графики данных
///
///         Резюме:
///         В общем после выполненных коррекций и изменений кода на границах осцилляции стали меньше
///         и как результат система быстрее приходит к стационарному состоянию, а значит быстрее считается
///         и главное - меньше ошибки моделирования при малых значениях инжектируемого тока
///         Неясности с переходом от состояния пиннинга к дрейфу сохраняются.
///
///         Текущая задача - связать fft и тригонометрический ряд - решение и понять с чем связано не совпадение 
///			с аналитическими результатами 

using namespace std;

/// генератор случайных чисел
random_device rd;
mt19937 engine( rd() );// каждый раз случайная
//mt19937 engine( 5 ); // фиксированная последовательность
uniform_real_distribution<float> real_distribution(0.0f, 1.0f);
auto Rand = bind(real_distribution, engine);
/// для временных измерений
QDateTime timer;
quint64 start_time;
/// вспомогательные функции
void print_matrix(string name, float** matrix, int rows, int cols, int Nmax);

///
/// \brief класс CTask1 для параллельного вычисления параметра порядка
///
class CTask1 : public QRunnable
{
public:
    CTask1(int k)
    {
        this->k = k;
    }
    ~CTask1()
    {
    }
    static void setModel(SModel* model)
    {
        m = model;
    }
    static int Counter;
private:
    void run() override
    {
        /// граничные условия для параметра порядка:
        ///   без электродов: d(U_mu*Psi)/dmu |_{\vec{n}} = 0
        ///   с электродами, но без учета потенциала: conj(U_mu)*d(U_mu*Psi)/dmu |_{\vec{n}} = i*Jx/conj(Psi)|_{\vec{n}}
        if (k == 0)/// вычислять после вычислений во внутренних областях !
        {   /// y = -.5*Ly : нижняя граница
            for (int n = 0; n < Nx; n++)
            {
                m->npsi[n][k] = m->Uy[n][k+1]/m->Uy[n][k]*m->npsi[n][k+1];
                m->delta_psi += abs(m->npsi[n][k] - m->psi[n][k])*abs(m->npsi[n][k] - m->psi[n][k]);
            }
        }
        else if (k == Ny-1)/// вычислять после вычислений во внутренних областях !
        {   /// y = +.5*Ly : верхняя граница
            for (int n = 0; n < Nx; n++)
            {
                m->npsi[n][k] = m->Uy[n][k-1]/m->Uy[n][k]*m->npsi[n][k-1];
                m->delta_psi += abs(m->npsi[n][k] - m->psi[n][k])*abs(m->npsi[n][k] - m->psi[n][k]);
            }
        }
        else
        {   /// -.5*Lx < x < .5*Lx & -.5*Ly < y < .5*Ly
            complex<T> dpsi, ft;
            for (int n = 1; n < Nx-1; n++)
            {
                float mod2 = m->psi[n][k].real()*m->psi[n][k].real() + m->psi[n][k].imag()*m->psi[n][k].imag();
                dpsi = m->C[0]*(conj(m->Ux[n][k])*(m->Ux[n+1][k]*m->psi[n+1][k] + m->Ux[n-1][k]*m->psi[n-1][k]) - m->psi[n][k] - m->psi[n][k])
                     + m->C[1]*(conj(m->Uy[n][k])*(m->Uy[n][k+1]*m->psi[n][k+1] + m->Uy[n][k-1]*m->psi[n][k-1]) - m->psi[n][k] - m->psi[n][k])
//                     + m->dt*(1.f - mod2)*m->psi[n][k];
                     + m->dt*(m->f[n][k] - mod2)*m->psi[n][k];
//                m->npsi[n][k] = m->psi[n][k] + dpsi - im*m->dt*kappa*m->phi[n][k]*m->psi[n][k];
//                ft = -im*m->phi[n][k]*m->dt;
//                m->npsi[n][k] = (m->psi[n][k] + dpsi)*(1.f - ft + .5f*ft*ft); /// ведет к возникновению токов/напряжения !!!
                m->npsi[n][k] = (m->psi[n][k] + dpsi)*exp(-im*m->phi[n][k]*m->dt);
                m->delta_psi += abs(m->npsi[n][k] - m->psi[n][k])*abs(m->npsi[n][k] - m->psi[n][k]);
            }
            /// x = ±.5*Lx : правая и левая граница
            if (m->boolElectricField)
            {
                /// I старый вариант: учёт электрического поля через инжекцию тока вдоль оси x
//                m->npsi[0][k] = m->Ux[1][k]/m->Ux[0][k]*m->psi[1][k] - im*m->J0/sigma/conj(m->psi[0][k])*dx;
//                m->npsi[Nx-1][k] = m->Ux[Nx-2][k]/m->Ux[Nx-1][k]*m->psi[Nx-2][k] + im*m->J0/sigma/conj(m->psi[Nx-1][k])*dx;
                /// II
                m->npsi[0][k] = m->npsi[Nx-1][k] = czero;
            }
            else
            {
                m->npsi[0][k] = m->Ux[1][k]/m->Ux[0][k]*m->npsi[1][k];
                m->npsi[Nx-1][k] = m->Ux[Nx-2][k]/m->Ux[Nx-1][k]*m->npsi[Nx-2][k];
            }
            m->delta_psi += abs(m->npsi[0][k] - m->psi[0][k])*abs(m->npsi[0][k] - m->psi[0][k]) +
                            abs(m->npsi[Nx-1][k] - m->psi[Nx-1][k])*abs(m->npsi[Nx-1][k] - m->psi[Nx-1][k]);
        }
//        cout << "  " << counter;
//        if (Counter == 0)
        {
            /// контроль
//            cout << "\nThreadPool has been  finished... k :" << k //<< endl
//                 << "\tCounter: " << Counter << endl;
        }
        Counter--;
    }
    int k;/**< индекс строки обрабатываемой отдельным потоком */
    static SModel* m;
};
SModel* CTask1::m = nullptr;
int CTask1::Counter = 0;
///
/// \brief класс CTask2 для параллельного вычисления div{Js}*dx^2
/// *) в углах границы расчёты выполняются отдельно в finish()
///    после завершения всех задач для этого класса, выполняемых в run() !
/// *) на границах используются следующие аппроксимации 2-ой производной
///    f"(x) = (-f(x+3dx)+4f(x+2dx)-5f(x+dx)+2f(x))/dx^2 - левой и нижней границах
///    f"(x) = (-f(x-3dx)+4f(x-2dx)-5f(x-dx)+2f(x))/dx^2 - правой и верхней границах
///    поскольку при вычислении psi(x,t) на границах используется условие : Js|_{norm} = 0,
///    то и здесь это условие подразумевается автоматически инкорпорированным
/// *) в численных аппроксимациях f"(x) в коде отсутствует слагаемое 2f(x), т.к.
///    image{ conj(Ux,y[n][k]*psi[n][k])*Ux,y[n][k]*psi[n][k] } = image{ |psi[n][k]|^2 } = 0
/// *) другой вариант - явное использование разностных формул с Jsx или Jsy
///    и явном задании условий: Jsx|_{x=-Lx, +Lx}=0 и Jsy|_{y=-Ly, +Ly}=0 (Kapra)
class CTask2 : public QRunnable
{
public:
    CTask2(int k)
    {
        this->k = k;
    }
    ~CTask2()
    {
    }
    static void setModel(SModel* model)
    {
        m = model;
        /// 1.
//        psi = m->psi;
        /// 2.
        psi = m->npsi;
    }
    /// вычисление divJs*dx^2 в углах границы (после вычисления во всех остальных областях)
    static void finish()
    {
        if (m->boolBoundCond4divJs)/// мой вариант
        {
            /// I примитивный вариант - арифмет. среднее двух ближайших соседей
    //        m->divJs[0][0] = .5f*(m->divJs[0][1] + m->divJs[1][0]);
    //        m->divJs[0][Ny-1] = .5f*(m->divJs[0][Ny-2] + m->divJs[1][Ny-1]);
    //        m->divJs[Nx-1][0] = .5f*(m->divJs[Nx-2][0] + m->divJs[Nx-1][1]);
    //        m->divJs[Nx-1][Ny-1] = .5f*(m->divJs[Nx-1][Ny-2] + m->divJs[Nx-2][Ny-1]);
            /// II в соответствии с моими формулами
            complex<T> dJsxdx, dJsydy;
            int n, k;
            n = k = 0;// x = -.5*Lx; y = +.5*Ly
            dJsxdx = conj(m->Ux[n][k]*psi[n][k])*
                (-m->Ux[n+3][k]*psi[n+3][k] + 4.f*m->Ux[n+2][k]*psi[n+2][k] - 5.f*m->Ux[n+1][k]*psi[n+1][k]);
            dJsydy = conj(m->Uy[n][k]*psi[n][k])*
                (-m->Uy[n][k+3]*psi[n][k+3] + 4.f*m->Uy[n][k+2]*psi[n][k+2] - 5.f*m->Uy[n][k+1]*psi[n][k+1]);
            m->divJs[n][k] = (dJsxdx.imag() + p2*dJsydy.imag())/kappa;
            n = Nx-1; k = 0;// x = +.5*Lx; y = -.5*Ly
            dJsxdx = conj(m->Ux[n][k]*psi[n][k])*
                (-m->Ux[n-3][k]*psi[n-3][k] + 4.f*m->Ux[n-2][k]*psi[n-2][k] - 5.f*m->Ux[n-1][k]*psi[n-1][k]);
            dJsydy = conj(m->Uy[n][k]*psi[n][k])*
                (-m->Uy[n][k+3]*psi[n][k+3] + 4.f*m->Uy[n][k+2]*psi[n][k+2] - 5.f*m->Uy[n][k+1]*psi[n][k+1]);
            m->divJs[n][k] = (dJsxdx.imag() + p2*dJsydy.imag())/kappa;
            n = Nx-1; k = Ny-1;// x = +.5*Lx; y = +.5*Ly
            dJsxdx = conj(m->Ux[n][k]*psi[n][k])*
                (-m->Ux[n-3][k]*psi[n-3][k] + 4.f*m->Ux[n-2][k]*psi[n-2][k] - 5.f*m->Ux[n-1][k]*psi[n-1][k]);
            dJsydy = conj(m->Uy[n][k]*psi[n][k])*
                (-m->Uy[n][k-3]*psi[n][k-3] + 4.f*m->Uy[n][k-2]*psi[n][k-2] - 5.f*m->Uy[n][k-1]*psi[n][k-1]);
            m->divJs[n][k] = (dJsxdx.imag() + p2*dJsydy.imag())/kappa;
            n = 0; k = Ny-1;// x = -.5*Lx; y = +.5*Ly
            dJsxdx = conj(m->Ux[n][k]*psi[n][k])*
                (-m->Ux[n+3][k]*psi[n+3][k] + 4.f*m->Ux[n+2][k]*psi[n+2][k] - 5.f*m->Ux[n+1][k]*psi[n+1][k]);
            dJsydy = conj(m->Uy[n][k]*psi[n][k])*
                (-m->Uy[n][k-3]*psi[n][k-3] + 4.f*m->Uy[n][k-2]*psi[n][k-2] - 5.f*m->Uy[n][k-1]*psi[n][k-1]);
            m->divJs[n][k] = (dJsxdx.imag() + p2*dJsydy.imag())/kappa;
        }
        else/// как у Капры
        {
            complex<T> Jsxf, Jsxb, Jsyf, Jsyb;
            /// divJs(-.5*Lx, -.5*Ly) = ((Jsx[1][0]-Jsx[0][0])/dx + (Jsy[0][1]-Jsy[0][0]))/dy =
            ///                       = (Jsx[1][0]/dx + Jsy[0][1]/dy)
            Jsxf = conj(m->Ux[1][0]*psi[1][0])*(m->Ux[2][0]*psi[2][0] - m->Ux[0][0]*psi[0][0]);// /dx
            Jsyf = conj(m->Uy[0][1]*psi[0][1])*(m->Uy[0][2]*psi[0][2] - m->Uy[0][0]*psi[0][0]);// /dy
            m->divJs[0][0] = .5f*(Jsxf.imag() + p2*Jsyf.imag())/kappa;// = m->divJs(-.5*Lx, -.5*Ly)*dx^2
            /// divJs(+.5*Lx, -.5*Ly) = ((Jsx[Nx-1][0]-Jsx[Nx-2][0])/dx + (Jsy[Nx-1][1]-Jsy[Nx-1][0])/dy =
            ///                       = -Jsx[Nx-2][0]/dx + Jsy[Nx-1][1]/dy
            Jsxb = conj(m->Ux[Nx-2][0]*psi[Nx-2][0])*(m->Ux[Nx-1][0]*psi[Nx-1][0] - m->Ux[Nx-3][0]*psi[Nx-3][0]);// /dx
            Jsyf = conj(m->Uy[Nx-1][1]*psi[Nx-1][1])*(m->Uy[Nx-1][2]*psi[Nx-1][2] - m->Uy[Nx-1][0]*psi[Nx-1][0]);// /dy
            m->divJs[Nx-1][0] = .5f*(-Jsxb.imag() + p2*Jsyf.imag())/kappa;// = m->divJs(+.5*Lx, -.5*Ly)*dx^2
            /// divJs(+.5*Lx, +.5*Ly) = ((Jsx[Nx-1][Ny-1]-Jsx[Nx-2][Ny-1])/dx + (Jsy[Nx-1][Ny-1]-Jsy[Nx-1][Ny-2])/dy =
            ///                       = -Jsx[Nx-2][Ny-1]/dx - Jsy[Nx-1][Ny-2]/dy
            Jsxb = conj(m->Ux[Nx-2][Ny-1]*psi[Nx-2][Ny-1])*(m->Ux[Nx-1][Ny-1]*psi[Nx-1][Ny-1] - m->Ux[Nx-3][Ny-1]*psi[Nx-3][Ny-1]);// /dx
            Jsyb = conj(m->Uy[Nx-1][Ny-2]*psi[Nx-1][Ny-2])*(m->Uy[Nx-1][Ny-1]*psi[Nx-1][Ny-1] - m->Uy[Nx-1][Ny-3]*psi[Nx-1][Ny-3]);// /dy
            m->divJs[Nx-1][Ny-1] = .5f*(-Jsxb.imag() - p2*Jsyb.imag())/kappa;// = m->divJs(+.5*Lx, +.5*Ly)*dx^2
            /// divJs(-.5*Lx, +.5*Ly) = ((Jsx[1][Ny-1]-Jsx[0][Ny-1])/dx + (Jsy[0][Ny-1]-Jsy[0][Ny-2]/dy =
            ///                       = Jsx[1][Ny-1]/dx - Jsy[0][Ny-2]/dy
            Jsxf = conj(m->Ux[1][Ny-1]*psi[1][Ny-1])*(m->Ux[2][Ny-1]*psi[2][Ny-1] - m->Ux[0][Ny-1]*psi[0][Ny-1]);// /dx
            Jsyb = conj(m->Uy[0][Ny-2]*psi[0][Ny-2])*(m->Uy[0][Ny-1]*psi[0][Ny-1] - m->Uy[0][Ny-3]*psi[0][Ny-3]);// /dy
            m->divJs[0][Ny-1] = .5f*(Jsxf.imag() - p2*Jsyb.imag())/kappa;// = m->divJs(-.5*Lx, +.5*Ly)*dx^2
        }
    }
    static int Counter;
private:
    void run() override
    {
        complex<T> dJsxdx, dJsydy, divJs;
        if (k == 0)
        {   /// y = -.5*Ly: нижняя граница
            for (int n = 1; n < Nx-1; n++)
            {
                dJsxdx = conj(m->Ux[n][k]*psi[n][k])*
                        (m->Ux[n+1][k]*psi[n+1][k] + m->Ux[n-1][k]*psi[n-1][k]);
                if (m->boolBoundCond4divJs)/// мой вариант
                    dJsydy = conj(m->Uy[n][k]*psi[n][k])*
                        (-m->Uy[n][k+3]*psi[n][k+3] + 4.f*m->Uy[n][k+2]*psi[n][k+2] - 5.f*m->Uy[n][k+1]*psi[n][k+1]);
                else/// Kapra: dJsydy = (Jsy[n][1] - Jsy[n][0])/dy + O(dy) = Jsy[n][1]/dy
                   dJsydy = .5f*conj(m->Uy[n][1]*psi[n][1])*
                            (m->Uy[n][2]*psi[n][2] - m->Uy[n][0]*psi[n][0]);
                m->divJs[n][k] = (dJsxdx.imag() + p2*dJsydy.imag())/kappa;
            }
        }
        else if (k == Ny-1)
        {   /// y = +.5*Ly: верхняя граница
            for (int n = 1; n < Nx-1; n++)
            {
                dJsxdx = conj(m->Ux[n][k]*psi[n][k])*
                        (m->Ux[n+1][k]*psi[n+1][k] + m->Ux[n-1][k]*psi[n-1][k]);
                if (m->boolBoundCond4divJs)/// мой вариант
                    dJsydy = conj(m->Uy[n][k])*conj(psi[n][k])*
                        (-m->Uy[n][k-3]*psi[n][k-3] + 4.f*m->Uy[n][k-2]*psi[n][k-2] - 5.f*m->Uy[n][k-1]*psi[n][k-1]);
                else/// Kapra: dJsydy = (Jsy[n][Ny-1] - Jsy[n][Ny-2])/dy + O(dy) = -Jsy[n]Ny-2]/dy
                   dJsydy = -.5f*conj(m->Uy[n][Ny-2]*psi[n][Ny-2])*
                          (m->Uy[n][Ny-1]*psi[n][Ny-1] - m->Uy[n][Ny-3]*psi[n][Ny-3]);
                m->divJs[n][k] = (dJsxdx.imag() + p2*dJsydy.imag())/kappa;
            }
        }
        else
        {
            /// -.5*Lx < x < .5*Lx & -.5*Ly < y < .5*Ly
            for (int n = 1; n < Nx-1; n++)
            {
                dJsxdx = conj(m->Ux[n][k]*psi[n][k])*
                        (m->Ux[n+1][k]*psi[n+1][k] + m->Ux[n-1][k]*psi[n-1][k]);
                dJsydy = conj(m->Uy[n][k])*conj(psi[n][k])*
                        (m->Uy[n][k+1]*psi[n][k+1] + m->Uy[n][k-1]*psi[n][k-1]);
                m->divJs[n][k] = (dJsxdx.imag() + p2*dJsydy.imag())/kappa;
            }
            /// x = -.5*Lx: левая граница
            if (m->boolBoundCond4divJs)/// мой вариант
                dJsxdx = conj(m->Ux[0][k]*psi[0][k])*
                    (-m->Ux[3][k]*psi[3][k] + 4.f*m->Ux[2][k]*psi[2][k] - 5.f*m->Ux[1][k]*psi[1][k]);
            else/// Kapra: dJsxdx = (Jsx[1][k] - Jsx[0][k])/dx + O(dx) = Jsx[1][k]/dx
                dJsxdx = .5f*conj(m->Ux[1][k]*psi[1][k])*
                         (m->Ux[2][k]*psi[2][k] - m->Ux[0][k]*psi[0][k]);
            dJsydy = conj(m->Uy[0][k]*psi[0][k])*
                    (m->Uy[0][k+1]*psi[0][k+1] + m->Uy[0][k-1]*psi[0][k-1]);
            m->divJs[0][k] = (dJsxdx.imag() + p2*dJsydy.imag())/kappa;
            /// x = +.5*Lx: правая граница
            if (m->boolBoundCond4divJs)/// мой вариант
                dJsxdx = conj(m->Ux[Nx-1][k]*psi[Nx-1][k])*
                    (-m->Ux[Nx-4][k]*psi[Nx-4][k] + 4.f*m->Ux[Nx-3][k]*psi[Nx-3][k] - 5.f*m->Ux[Nx-2][k]*psi[Nx-2][k]);
            else/// Kapra: dJsxdx = (Jsx[Nx-1][k] - Jsx[Nx-2][k])/dx + O(dx) = -Jsx[Nx-2][k]/dx
                dJsxdx = -.5f*conj(m->Ux[Nx-2][k]*psi[Nx-2][k])*
                         (m->Ux[Nx-1][k]*psi[Nx-1][k] - m->Ux[Nx-3][k]*psi[Nx-3][k]);
            dJsydy = conj(m->Uy[Nx-1][k]*psi[Nx-1][k])*
                    (m->Uy[Nx-1][k+1]*psi[Nx-1][k+1] + m->Uy[Nx-1][k-1]*psi[Nx-1][k-1]);
            m->divJs[Nx-1][k] = (dJsxdx.imag() + p2*dJsydy.imag())/kappa;
        }
        Counter--;
    }
    int k;/**< индекс строки обрабатываемой отдельным потоком */
    static complex<T>** psi;
    static SModel* m;
};
SModel* CTask2::m = nullptr;
complex<T>** CTask2::psi = nullptr;
int CTask2::Counter = 0;
///
/// \brief класс CTask3 для параллельного вычисления Фурье-коэф-тов дивергенции сверхпровод. тока
///
class CTask3 : public QRunnable
{
public:
    CTask3(int n)
    {
        this->n = n;
    }
    ~CTask3()
    {
    }
    static void setModel(SModel* model)
    {
        m = model;
    }
    static int Counter;
private:
    void run() override
    {
        for (int i = 0; i < Nx; i++)
        {
            m->FdivJs[i][n] = .0f;
            for (int j = 1; j < Ny; j++)
                m->FdivJs[i][n] += (m->divJs[i][j]*m->Cos[n][j] + m->divJs[i][j-1]*m->Cos[n][j-1]);
            m->FdivJs[i][n] /= (Ny-1);
        }
        Counter--;
    }
    int n;/**< индекс моды, для которой вычисляются Фурье-коэф-ты  div{Js} для всех x-координат */
    static SModel* m;
};
SModel* CTask3::m = nullptr;
int CTask3::Counter = 0;
///
/// \brief класс CTask4 для параллельного вычисления Фурье-коэф-тов потенциала
///
class CTask4 : public QRunnable
{
public:
    CTask4(int n)
    {
        this->n = n;
    }
    ~CTask4()
    {
    }
    static void setModel(SModel* model)
    {
        m = model;
    }    
    static int Counter;
private:
    void run() override
    {
        static const float c1 = 9.0/8.0,  c2 = 3.0/8.0;
        static const float c3 = 1.0/24.0, c4 = 11.0/12.0;
        static const float c5 = 1.0/3.0,  c6 = 5.0/24.0;
        T E[Nx];
        /// Фурье-коэффициент для нулевой моды  (ky[n=0] = 0)
        /// решаем f'(x,ky[0]) = div{Js}(x,ky[0])*dx^2 = D(x), где f(x)=phi'(x,ky[0])
        E[0] = m->J/sigma;  E[Nx-1] = m->J/sigma;// ??? согласно формуле д.б. "-", согласно физич. соображениям "+"
        /// 1. учитываем оба граничных условия
//        for (int i = 2; i < Nx-1; i=i+2)
//        {
//            E[i] = E[i-2] + 2*m->FdivJs[i-1][0]/dx;// + O(dx^2)
//            E[Nx-1-i] = E[Nx+1-i] - 2*m->FdivJs[Nx-i][0]/dx;// + O(dx^2)
//        }
        /// 2. учитываем только левое граничное условие
        E[1] = E[0] + (c1*m->FdivJs[1][0] + c2*m->FdivJs[0][0])/dx;// + O(dx^2)
        for (int i = 2; i < Nx-1; i++)
            E[i] = E[i-1] + (c3*m->FdivJs[i+1][0] + c4*m->FdivJs[i][0] + c3*m->FdivJs[i-1][0])/dx;// + O(dx^2)
        E[Nx-1] = E[Nx-2] + (c5*m->FdivJs[Nx-1][0] + c6*m->FdivJs[Nx-2][0] - c3*m->FdivJs[Nx-3][0])/dx;// + O(dx^2)
        /// решаем -phi'(x,ky[0]) = f(x,ky[0])
        m->Fphi[0][0] = .0f;
        m->Fphi[1][0] = m->Fphi[0][0] + (c1*E[1] + c2*E[0])*dx;// + O(dx^2)
        for (int i = 2; i < Nx-1; i++)
            m->Fphi[i][0] = m->Fphi[i-1][0] + (c3*E[i+1] + c4*E[i] + c3*E[i-1])*dx;// + O(dx^2)
        m->Fphi[Nx-1][0] = m->Fphi[Nx-2][0] + (c5*E[Nx-1] + c6*E[Nx-2] - c3*E[Nx-3])*dx;// + O(dx^2)
        /// Фурье-коэфф-ты для остальных мод: ky[n] > 0 -> решение СЛАУ: A*Fphi = FdivJs*dx^2 методом прогонки
        /// Fphi, FdivJs*dx^2 - вектора Фурье-коэфф-тов потенциала и дивергенции сверхпр. тока
        /// A - тридиагональная матрица; a - главная диагональ; b(=1) и c(=1) - над и поддиагонали соот-но
        for (int n = 1; n < N; n++)
        {
            T D[Nx], a[Nx], b[Nx-1], a_const = -(2.0f + m->ky[n]*m->ky[n]*dx2);
            for (int i = 0; i < Nx; i++)
            {
                D[i] = m->FdivJs[i][n];
                a[i] = a_const;
                if (i < Nx-1)
                    b[i] = 1.f;
            }
            a[0] += 1.0f;   a[Nx-1] += 1.0f;
            /// первый прогон - исключение нижней поддиагонали с учётом, что  c[i] = b[i] = 1
            /// и приведение главного диагонального элемента к 1.0
            /// делением текущей строки на a[i] для устранения больших значений
            for (int i = 1; i < Nx; i++)
            {
                a[i] = a[i-1] - 1.f/a[i];
                if (i < Nx-1)
                    b[i] = a[i-1]/a[i];
                D[i] = b[i]*D[i] - D[i-1]/a[i];
                a[i] = 1.f;
            }
            /// второй прогон - вычисление корней СЛАУ c учётом, что a[i] = 1
            m->Fphi[Nx-1][n] = D[Nx-1];
            for (int i = Nx-2; i > -1; i--)
                m->Fphi[i][n] = D[i] - b[i]*m->Fphi[i+1][n];
        }
        Counter--;
    }
    int n;/**< индекс Фурье-коэф-тов потенциала вычисляемых для всех x-координат */
    static SModel* m;
};
SModel* CTask4::m = nullptr;
int CTask4::Counter = 0;
///
/// \brief класс CTask5 для параллельного вычисления потенциала с помощью его Фурье-разложения
///
class CTask5 : public QRunnable
{
public:
    CTask5(int n)
    {
        this->n = n;
    }
    ~CTask5()
    {
    }
    static void setModel(SModel* model)
    {
        m = model;
    }
    static int Counter;
private:
    void run() override
    {
        for (int j = 0; j < Ny; j++)
            for (int i = 0; i < Nx; i++)
                m->phi[i][j] = (n > 0) ? m->phi[i][j] + m->Fphi[i][n]*m->Cos[n][j] : m->Fphi[i][0];
        Counter--;
    }
    int n;/**< индекс моды добавляемой отдельным потоком в потенциал во всех точках */
    static SModel* m;
};
SModel* CTask5::m = nullptr;
int CTask5::Counter = 0;
///
/// \brief класс CTask6 для параллельного вычисления распределения потенциала
/// методом релаксации
///
class CTask6 : public QRunnable
{
public:
    CTask6(int k)
    {
        this->k = k;
    }
    ~CTask6()
    {
    }
    static void setModel(SModel* model)
    {
        m = model;
    }
    static int Counter;
    static float sum_dphi;
private:
    void run() override
    {
        T dphi;
        if (k == 0)/// нижняя граница - после вычислений во внутренней области !
        {
            for (int n = 1; n < Nx-1; n++)
            {
                dphi = ((m->phi[n+1][k] - 2*m->phi[n][k] + m->phi[n-1][k] - m->divJs[n][k])/dx2 +
                         2*(m->phi[n][k+1] - m->phi[n][k])/dy2)*dt;/// phi[n][1] = phi[n][-1]
                m->phi[n][k] += dphi;
                sum_dphi += fabs(dphi);
            }
            /// левый и правый нижние углы
            dphi = ((m->phi[1][k] - 2*m->phi[0][k] + m->phi[1][k] + m->J*2*dx/sigma - m->divJs[0][k])/dx2 +
                    2*(-m->phi[0][k] + m->phi[0][k+1])/dy2)*dt;
            m->phi[0][k] += dphi;
            sum_dphi += fabs(dphi);
            dphi = ((m->phi[Nx-2][k] - m->J*2*dx/sigma - 2*m->phi[Nx-1][k] + m->phi[Nx-2][k] - m->divJs[Nx-1][k])/dx2 +
                    2*(-m->phi[Nx-1][k] + m->phi[Nx-1][k+1])/dy2)*dt;
            m->phi[Nx-1][k] += dphi;
            sum_dphi += fabs(dphi);
        }
        else if (k == Ny-1)/// верхняя граница - после вычислений во внутренней области !
        {
            for (int n = 1; n < Nx-1; n++)
            {
                dphi = ((m->phi[n+1][k] - 2*m->phi[n][k] + m->phi[n-1][k] - m->divJs[n][k])/dx2 +
                         2*(-m->phi[n][k] + m->phi[n][k-1])/dy2)*dt;/// phi[n][Ny] = phi[n][Ny-2]
                m->phi[n][k] += dphi;
                sum_dphi += fabs(dphi);
            }
            /// левый и правый верхние углы
            dphi = ((m->phi[1][k] - 2*m->phi[0][k] + m->phi[1][k] + m->J*2*dx/sigma - m->divJs[0][k])/dx2 +
                    2*(-m->phi[0][k] + m->phi[0][k-1])/dy2)*dt;
            m->phi[0][k] += dphi;
            sum_dphi += fabs(dphi);
            dphi = ((m->phi[Nx-2][k] - m->J*2*dx/sigma - 2*m->phi[Nx-1][k] + m->phi[Nx-2][k] - m->divJs[Nx-1][k])/dx2 +
                    2*(-m->phi[Nx-1][k] + m->phi[Nx-1][k-1])/dy2)*dt;
            m->phi[Nx-1][k] += dphi;
            sum_dphi += fabs(dphi);
        }
        else
        {
            for (int n = 1; n < Nx-1; n++)
            {
                dphi = ((m->phi[n+1][k] - 2*m->phi[n][k] + m->phi[n-1][k] - m->divJs[n][k])/dx2 +
                         (m->phi[n][k+1] - 2*m->phi[n][k] + m->phi[n][k-1])/dy2)*dt;
                m->phi[n][k] += dphi;
                sum_dphi += fabs(dphi);
            }
            /// г.у. левая и правая границы
            dphi = ((m->phi[1][k] - 2*m->phi[0][k] + m->phi[1][k] + m->J*2*dx/sigma - m->divJs[0][k])/dx2 +
                     (m->phi[0][k+1] - 2*m->phi[0][k] + m->phi[0][k-1])/dy2)*dt;
            m->phi[0][k] += dphi;
            sum_dphi += fabs(dphi);
            dphi = ((m->phi[Nx-2][k] - m->J*2*dx/sigma - 2*m->phi[Nx-1][k] + m->phi[Nx-2][k] - m->divJs[Nx-1][k])/dx2 +
                     (m->phi[Nx-1][k+1] - 2*m->phi[Nx-1][k] + m->phi[Nx-1][k-1])/dy2)*dt;
            m->phi[Nx-1][k] += dphi;
            sum_dphi += fabs(dphi);
        }
        Counter--;
    }
    int k;/**< индекс строки обрабатываемой отдельным потоком */
    static SModel* m;
    static float dt;
};
SModel* CTask6::m = nullptr;
int CTask6::Counter = 0;
float CTask6::dt = .0002f;/// > 0.0002 - неустойчивые вычисления
float CTask6::sum_dphi = .0f;

CCalc::CCalc(QObject* /*parent*/)
{
    m.psi = new complex<T>*[Nx];
    m.npsi = new complex<T>*[Nx];
    m.Ux = new complex<T>*[Nx];
    m.Uy = new complex<T>*[Nx];
    m.Vx = new complex<T>*[Nx];
    m.Vy = new complex<T>*[Nx];
    m.phi = new T*[Nx];
    m.divJs = new T*[Nx];
    m.Fphi = new T*[Nx];
    m.FdivJs = new T*[Nx];
    m.f = new T*[Nx];
    m.x = new T[Nx];
    m.y = new T[Ny];
    for (int i = 0; i < Nx; i++)
    {
        m.psi[i] = new complex<T>[Ny];
        m.npsi[i] = new complex<T>[Ny];
        m.Ux[i] = new complex<T>[Ny];
        m.Uy[i] = new complex<T>[Ny];
        m.Vx[i] = new complex<T>[Ny];
        m.Vy[i] = new complex<T>[Ny];
        m.phi[i] = new T[Ny];
        m.divJs[i] = new T[Ny];
        m.Fphi[i] = new T[N];
        m.FdivJs[i] = new T[N];
        m.f[i] = new T [Ny];
    }
    m.ky = new T[N];
    m.Cos = new T*[N];
    for (int n = 0; n < N; n++)
        m.Cos[n] = new T[Ny];
    data = new float[Nlines];
}

CCalc::~CCalc()
{
    for (int i = 0; i < Nx; i++)
    {
        delete [] m.psi[i];
        delete [] m.npsi[i];
        delete [] m.Ux[i];
        delete [] m.Uy[i];
        delete [] m.Vx[i];
        delete [] m.Vy[i];
        delete [] m.phi[i];
        delete [] m.divJs[i];
        delete [] m.Fphi[i];
        delete [] m.FdivJs[i];        
        delete [] m.f[i];
    }
    for (int n = 0; n < N; n++)
        delete [] m.Cos[n];
    delete [] m.psi;
    delete [] m.npsi;
    delete [] m.Ux;
    delete [] m.Uy;
    delete [] m.Vx;
    delete [] m.Vy;
    delete [] m.phi;
    delete [] m.Fphi;
    delete [] m.divJs;
    delete [] m.FdivJs;
    delete [] m.f;
    delete [] m.Cos;
    delete [] m.ky;
    delete [] m.x;
    delete [] m.y;
    delete data;
}

void CCalc::init()
{
    cout << "Размеры моделируемой системы - Nx*Ny = " << Nx*Ny << " точек" << endl <<endl;
    float sum = 0.0f;
    complex<T> sum_psi = czero;
    /// случайные данные для Psi
    float Ax, Ay;//, pAx = 0, pAy = 0;
    for (int i = 0; i < Nx; i++)
    {
        m.x[i] = (i > 0) ? m.x[i-1] + dx : -.5*Lx;
        for (int j = 0; j < Ny; j++)
        {
            m.y[j] = (j > 0) ? m.y[j-1] + dy : -.5*Ly;
            float r = Rand(), alpha = 2*M_PI*Rand();
            sum += r + alpha;
            m.psi[i][j] = complex<T>( r*cos(alpha), r*sin(alpha) );
            sum_psi += m.psi[i][j];
            Ax =-.5f*m.B*m.y[j];
            Ay =+.5f*m.B*m.x[i];
            /// I.
            /// конечные формулы для link variables, как в статье
            /// проблема -> все вихри постепенно исчезают
//            Ux[i][j] = exp(-im*kappa*dx*Ax);
//            Uy[i][j] = exp(-im*kappa*dy*Ay);
            /// II.
            /// конечные приближенные формулы для link variables в соответствии с определением,
//            Ux[i][j] = (i > 0) ? Ux[i-1][j]*exp(-im*kappa*dx*.5f*(Ax+pAx)) : complex<T>(1.0,0.0);
//            Uy[i][j] = (j > 0) ? Uy[i][j-1]*exp(-im*kappa*dy*.5f*(Ay+pAy)) : complex<T>(1.0,0.0);
            /// III.
            /// точные аналитические выражения согласно определению link variables
            m.Ux[i][j] = exp(-im*kappa*Ax*m.x[i]);
            m.Uy[i][j] = exp(-im*kappa*Ay*m.y[j]);
            /// !!!
//            m.Vx[i][j] = exp(-im*kappa*Ax*m.x[i]);
//            m.Vy[i][j] = exp(-im*kappa*Ay*m.y[j]);
            m.phi[i][j] = m.divJs[i][j] = .0f;
//            pAy = Ay;
        }
//        pAx = Ax;
    }
    for (int n = 0; n < N; n++)
    {
        m.ky[n] = n*M_PI/Ly;
        for (int i = 0; i < Nx; i++)
            m.FdivJs[i][n] = m.Fphi[i][n] = .0f;
        for (int j = 0; j < Ny; j++)
            m.Cos[n][j] = (n > 0) ? cos(m.ky[n]*(m.y[j]-.5f*Ly)) : .5f;
    }
    for (int n = 0; n < Nlines; n++)
        data[n] = 0.0f;
    for (int i = 0; i < NU; i++)
        m.container[i] = 0.0f;
    /// вычисляем модулированную kappa и производные коэф-ты: C[0] & C[1]
    for (int i = 0; i < Nx; i++)
        for (int j = 0; j < Ny; j++)
        {
            T CosSinX = sin(2*M_PI*(m.x[i]+.5f*Lx)/Lx*modulation[0]);
            T CosSinY = sin(2*M_PI*(m.y[j]+.5f*Ly)/Ly*modulation[1]);
//            T arg = fabs(60.f*CosSinX*CosSinX*CosSinX*CosSinY*CosSinY*CosSinY);
            T arg = fabs(10.f*CosSinX*CosSinY);
            m.f[i][j] = 2.f*(tanh(arg) - 0.5f);
        }
    cout << "Sum of all Rand: " << sum << endl
         << "Sum of all Psi: " << sum_psi << endl;
    /// отображаем параметры модели
    cout << "dt = " << m.dt << endl
         << "dx = " << dx << "\tdy = " << dy << endl
         << "B  = " << m.B << endl
         << "px = " << m.px << "\tpy = " << m.py << endl;
    for (ulong i = 0; i < sizeof(m.Cstr)/sizeof(m.Cstr[0]); i++)
    {
         cout << "C[" << i << "] = " << m.Cstr[i]
                << " = "  << m.C[i] << endl;
    }
    cout << "the electric field is "
         << ((m.boolElectricField) ?  "present" : "absent") << endl;
    cout << "the method of calculation of the potential : "
              << ((m.boolCalcMethod4Potential) ? "Fourier" : "Relaxation") << std::endl;
    cout << "bound conditions for div{Js}: "
              << ((m.boolBoundCond4divJs) ? "my variant" : "Kapra") << std::endl;
    emit resetChart();
}

void CCalc::updateMagneticField(T B)
{
    m.B = B;
    m.C[2] = 0.5f*B*m.dt/kappa/dx;
    m.C[3] = 0.5f*B*m.dt/kappa/dy;
    m.C[4] = 0.25f*m.dt*B*B;
    m.px = {0.0f, 0.5f*dx*B};
    m.py = {0.0f, 0.5f*dy*B};
    if (m.boolElectricField)
    {
        m.countU = 0;
        m.Sum4Uavg = .0f;
        for (int i = 0; i < NU; i++)
            m.container[i] = 1.0f;
    }
}

void CCalc::updateInjectionCurrent(T J)
{
    m.J = J;
    if (fabs(m.J) < 1.e-7)
        m.boolElectricField = false;
    else
    {
        m.boolElectricField = true;
        m.countU = 0;
        m.Sum4Uavg = .0f;
        for (int i = 0; i < NU; i++)
            m.container[i] = 1.f;
    }
    cout << "J : " << m.J << "\telectric field: "
         << ((m.boolElectricField) ? " true " : " false ") << endl;
}

void CCalc::updateTimeStep(T dt)
{
    m.dt = dt;
    m.C[0] = dt/kappa/kappa/dx/dx;
    m.C[1] = dt/kappa/kappa/dy/dy;
    m.C[2] = 0.5f*m.B*dt/kappa/dx;
    m.C[3] = 0.5f*m.B*dt/kappa/dy;
    m.C[4] = 0.25f*dt*m.B*m.B;
    /// вычисляем модулированную kappa и производные коэф-ты: C[0] & C[1]
    for (int i = 0; i < Nx; i++)
        for (int j = 0; j < Ny; j++)
        {
            T CosSinX = sin(2*M_PI*(m.x[i]+.5f*Lx)/Lx*modulation[0]);
            T CosSinY = sin(2*M_PI*(m.y[j]+.5f*Ly)/Ly*modulation[1]);
//            T arg = fabs(60.f*CosSinX*CosSinX*CosSinX*CosSinY*CosSinY*CosSinY);
            T arg = fabs(10.f*CosSinX*CosSinY);
            m.f[i][j] = 2.f*(tanh(arg) - 0.5f);
        }
}
///
/// \brief CCalc::getListP подготовка списка заданий моделирования ->
///                        заполняем список значений параметра J/B
///
void CCalc::getListP()
{
    listP.clear();
    if (boolListP)
    {
        /// список B
        if (dep == _B)
        {
            float B = -2.f;
            while (B <= 2.f)
            {
                listP.append(B);
                B += 0.1f;
            }
            cout << "list of B = ";
        }
        /// список J
        if (dep == _J)
        {
//            listP << 1.e-5 << 2.e-5 << 3.e-5 << 4.e-5;
//            listP << 5.e-5 << 6.e-5 << 7.e-5 << 8.e-5 << 9.e-5;
            listP << 1.e-4 << 2.e-4 << 3.e-4 << 4.e-4;
            listP << 5.e-4 << 6.e-4 << 7.e-4 << 8.e-4 << 9.e-4;
            listP << 1.e-3 << 2.e-3 << 3.e-3 << 4.e-3;
            listP << 5.e-3 << 6.e-3 << 7.e-3 << 8.e-3 << 9.e-3;
            listP << 1.e-2 << 2.e-2 << 3.e-2 << 4.e-2;
            listP << 5.e-2 << 6.e-2 << 7.e-2 << 8.e-2 << 9.e-2;
            listP << 1.e-1 << 2.e-1 << 3.e-1 << 4.e-1;
            listP << 5.e-1 << 6.e-1 << 7.e-1 << 8.e-1 << 9.e-1;
//            float factor = 1e-5;
//            for (int j = -5; j < 0; j++)
//            {
//                for (int i = 1; i < 10; i++)
//                    listP.append(factor*i);
//                factor *= 10;
//            }
//            float J = 1.0f;
//            while (J <= 2.0f)
//            {
//                listP.append(J);
//                J += 0.25f;
//            }
            cout << "list of J = ";
        }
        /// контроль списка значений
        cout << "{";
        for (QList<double>::Iterator it = listP.begin(); it != listP.end(); ++it)
            cout << *it << ((it != listP.end()-1) ? ", " : "");
        cout << "}" << endl;
    }
    if (listP.size() == 0)
        cout << "listP is empty -> моделирование одиночное" << endl;
}
///
/// \brief CCalc::process - расчёт в простейшем наивном варианте
///
void CCalc::process()
{
    bool periodic_bound_cond = true;
    start_time = timer.currentMSecsSinceEpoch();
    cout << "start the process without the link variables" << endl;
    isTerminated = isFinished = false;
    if (!boolContinue)
    {
        m.delta_psi = 1.0;// если используется для прерывания расчетов
        m.counter = 0;
        m.t = 0.0;
    }
    ///
    int np, nm, kp, km, bc;
    ///
    bc = (periodic_bound_cond == true) ? 0 : 1;// периодические г.у.: bc=0 иначе bc=1
    while (!isTerminated && !isFinished && !isnan(m.delta_psi) && !isinf(m.delta_psi))// && delta_psi > 1e-6)
    {
        m.delta_psi = 0.0;
        /// обновляем данные внутри массива
//        if (periodic_bound_cond == false)
//            x += dx;
        for (int n = bc; n < Nx-bc; n++)
        {
            if (periodic_bound_cond)
            {
                np = (n+1 == Nx) ? 0 : n+1;
                nm = (n-1 == -1) ? Nx-1 : n-1;
            }
            else
            {
                np = n+1; nm = n-1;
            }
//            if (periodic_bound_cond == false)
//                y += dy;
            float Ey = 0.0f;
            for (int k = bc; k < Ny-bc; k++)
            {
                if (periodic_bound_cond)
                {
                    kp = (k+1 == Ny) ? 0 : k+1;
                    km = (k-1 == -1) ? Ny-1 : k-1;
                }
                else
                {
                    kp = k+1; km = k-1;
                }
                Ey = (m.counter < 1000) ? Ey + 0.00005 : Ey;
                m.phi[n][k] = -Ey*m.y[k];
                float mod2 = m.psi[n][k].real()*m.psi[n][k].real() + m.psi[n][k].imag()*m.psi[n][k].imag();
                m.npsi[n][k] = m.psi[n][k] + m.C[0]*(m.psi[np][k] - m.psi[n][k] - m.psi[n][k] + m.psi[nm][k])
                        + m.C[1]*(m.psi[n][kp] - m.psi[n][k] - m.psi[n][k] + m.psi[n][km])
                        + m.C[2]*im*m.y[k]*(m.psi[np][k] - m.psi[nm][k]) - m.C[3]*im*m.x[n]*(m.psi[n][kp] - m.psi[n][km])
                        - m.C[4]*(m.x[n]*m.x[n] + m.y[k]*m.y[k])*m.psi[n][k]
                        + m.dt*(1.0f - mod2)*m.psi[n][k]
                        - im*m.dt*kappa*m.phi[n][k]*m.psi[n][k];

                m.delta_psi += abs(m.npsi[n][k] - m.psi[n][k])*abs(m.npsi[n][k] - m.psi[n][k]);
            }
        }
        if (periodic_bound_cond == false)
        {
        /// граничные условия
        /// I. согласно алгоритму
        for (int k = bc; k < Ny-bc; k++)
        {
            // (i)
            m.npsi[0][k] = m.psi[1][k]/(1.0f + m.px*m.y[k]);        // bound: x = -Lx/2
            m.npsi[Nx-1][k] = m.psi[Nx-2][k]/(1.0f + m.px*m.y[k]);  // bound: x = +Lx/2
            // (ii)
//            npsi[0][k] = (1.0f - px*y)*psi[1][k];        // bound: x = -Lx/2
//            npsi[Nx-1][k] = (1.0f - px*y)*psi[Nx-2][k];  // bound: x = +Lx/2
        }
        for (int n = bc; n < Nx-bc; n++)
        {
            // (i)
            m.npsi[n][0] = m.psi[n][1]/(1.0f - m.py*m.x[n]);        // bound: y = -Ly/2
            m.npsi[n][Ny-1] = m.psi[n][Ny-2]/(1.0f - m.py*m.x[n]);  // bound: y = +Ly/2
            // (ii)
//            npsi[n][0] = (1.0f + py*x)*psi[n][1];        // bound: y = -Ly/2
//            npsi[n][Ny-1] = (1.0f + py*x)*psi[n][Ny-2];  // bound: y = +Ly/2
        }
        m.npsi[0][0] = 0.5f*(m.npsi[0][1] + m.npsi[1][0]);
        m.npsi[0][Ny-1] = 0.5f*(m.npsi[0][Ny-2] + m.npsi[1][Ny-1]);
        m.npsi[Nx-1][0] = 0.5f*(m.npsi[Nx-2][0] + m.npsi[Nx-1][1]);
        m.npsi[Nx-1][Ny-1] = 0.5f*(m.npsi[Nx-1][Ny-2] + m.npsi[Nx-2][Ny-1]);
        /// II. градиент на границе нулевой
//        for (int n = 0; n < Nx; n++)
//        {
//            npsi[n][0] = psi[n][1];       // dΨ/dy|_{y = 0} = 0
//            npsi[n][Ny-1] = psi[n][Ny-2]; // dΨ/dy|_{y = Ly} = 0
//        }
//        for (int k = 0; k < Ny; k++)
//        {
//            npsi[0][k] = psi[1][k];       // dΨ/dx|_{x = 0} = 0
//            npsi[Nx-1][k] = psi[Nx-2][k]; // dΨ/dx|_{x = Lx} = 0
//        }
        }
        m.t += m.dt;
//        cout << "iteration: " << m.counter << "\tdelta_psi: " << delta_psi << endl;
        if (m.counter % divider == 0)
        {
            cout << "iteration: " << m.counter << "\tdelta_psi: " << m.delta_psi << endl;
//            for (int n = 0; n < Nx; n++)
//            {
//                cout << "\n";
//                for (int k= 0; k < Ny; k++)
//                    cout << psi[n][k] << "\t";
//            }
//            cin.get();

            emit dataReady();
        }
        /// перенос данных psi <- npsi
        for (int n = 0; n < Nx; n++)
            for (int k = 0; k < Ny; k++)
                m.psi[n][k] = m.npsi[n][k];
        m.counter++;
        if (m.counter == m.counter_max)
            isTerminated = true;
    }
    cout << "iteration: " << m.counter << "\tdelta_psi: " << m.delta_psi << endl;
    cout << "time of calculation: "
         << (timer.currentMSecsSinceEpoch() - start_time)/1000 << "[s]" << endl;
    ///
    isTerminated = true;
    if (isFinished)
        emit processFinished();
}
/// для тестов
void CCalc::process3()
{
    getListP();
    QList<double>::Iterator itP = listP.begin();
    emit setValue_B(-2.0);
    while (itP != listP.end())
    {
        emit setValue_B(*itP);
        ++itP;
        std::this_thread::sleep_for(std::chrono::seconds(2));
        cout << *itP << endl;
    }
}
///
/// \brief CCalc::process2
/// iteration: 10077 -> time of calculation: 42[s] =~240[it/sec] (8 threads)
/// iteration: 10117 -> time of calculation: 28[s] =~361[it/sec] (16 threads)
/// iteration: 29969 -> time of calculation: 85[s] =~352[it/sec] (16 threads)
/// iteration: 30096 -> time of calculation: 87[s] =~345[it/sec] (16 threads)
/// iteration: 30125 -> time of calculation: 86[s] =~350[it/sec] (16 threads)
/// ускорение: ~5.7(8); ~8.3(16)
/// в однопотоковом варианте этот процесс выдаёт:
/// iteration: 5021 -> time of calculation: 114[s] ~44[it/sec] (1 threads)
void CCalc::process2()
{
    static QThreadPool* ThreadPool = QThreadPool::globalInstance();
    start_time = timer.currentSecsSinceEpoch();
    cout << "Start the parallel process of calculations with the link variables" << endl
         << "on the maxThreadCount(): " << MaxThreadCount//ThreadPool->maxThreadCount()
         << " threads" << endl;
    isTerminated = isFinished = false;
    if (!boolContinue)
    {
        m.delta_psi = 1.0;// если используется для прерывания расчетов
        m.t = 0.0;
        m.counter = 0;
    }
    m.countU = 0;
    m.Sum4Uavg = .0f;
    CTask1::setModel( &m );
    CTask2::setModel( &m );
    CTask3::setModel( &m );
    CTask4::setModel( &m );
    CTask5::setModel( &m );
    CTask6::setModel( &m );
//    quint64 msec, min, hour;
    quint64 sec, psec = timer.currentSecsSinceEpoch() - start_time;
    int container_counter = 0;
    float pUavg = .0f;
    /// подготовка файла
    string FileName;
    if (dep == _B)
        FileName = string( "U(B)_J=") + to_string( m.J );
    else//(dep == _J)
        FileName = string( "U(J)_B=") + to_string( m.B );
    FileName += string( ".dat" );
    ofstream outFile;
    /// очистка файла
    if (!boolContinue)
    {
        outFile.open( FileName, std::ofstream::out );
        outFile.precision(7);
        outFile.setf( std::ios::fixed, std::ios::floatfield );
        outFile.close();
    }
    /// создаём список заданий
    getListP();
//    QList<double>::Iterator itP = listP.end()-1;
    QList<double>::Iterator itP = listP.begin();
    if (dep == _B)
        emit setValue_B( -2.1 );
    while (!isTerminated && !isFinished)
    {
        /// однопоточный вариант вычислений
        /// 2. вычисление div{Js}
        //get_divJs();
        /// 3. вычисление фурье-образа div{Js} методом трапеций
        //get_FdivJs();
        /// 4. решение уравнения Пуассона для фурье-образа потенциала методом прогонки
        //get_Fphi();
        /// 5. восстановление потенциала из его фурье-образа
        //get_Potential();
        /// многопоточный вариант вычислений
        /// 1. многопоточное вычисление параметра порядка
        m.delta_psi = 0.0;
        get_parallel_psi();
        if (m.boolElectricField)
        {
            /// 2. вычисление div{Js}
            get_parallel_divJs();
            if (m.boolCalcMethod4Potential)
            {
                /// 3. вычисление фурье-образа div{Js} методом трапеций
                get_parallel_FdivJs();
                /// 4. решение уравнения Пуассона для фурье-образа потенциала методом прогонки
                get_parallel_Fphi();
                /// 5. вычисление потенциала из его фурье-образа
                get_parallel_Potential();
            }
            else
            {
                /// 3. вычисление потенциала из уравнения теплопроводности -> поиск стационарного состояния
                ///    альтернатива п.3-5
                get_parallel_Potential2();
            }
        }
        /// вычисляем мгновенное, усредненное по времени напряжение и его производную по времени
        m.Uinstant = .0f;
        for (int j = 0; j < Ny; j++)
            m.Uinstant += m.phi[Nx-1][j] - m.phi[0][j];
        m.Uinstant /= Ny;//(Ny-1);
        m.countU++;
        m.Sum4Uavg += m.Uinstant;
        pUavg = m.Uavg;
        m.Uavg = m.Sum4Uavg/m.countU;
        m.dUavg = fabs((m.Uavg - pUavg)/m.Uavg);
        /// перенос данных psi <- npsi
        for (int n = 0; n < Nx; n++)
            for (int k = 0; k < Ny; k++)
                m.psi[n][k] = m.npsi[n][k];
        ///
        m.t += m.dt;
        m.counter++;
        /// вычисление статистических данных для напряжения
        if (m.countU % m.countU_max == 0)
        {
            /// обновляем массив маркеров отслеживаемого параметра
            emit updateScatter(m.counter, m.dUavg);
            /// заполняем контейнер анализируемого параметра,
            /// используя циклический счётчик с шагом countU_max
            m.container[container_counter] = (m.boolElectricField) ? m.dUavg : m.delta_psi;
            container_counter = (container_counter < NU-1) ? container_counter+1 : 0;
            /// проверка условия заполненности контейнера анализируемого параметра
            if (m.countU > m.countU_Max)
            {
                /// проверка условия окончания текущего этапа моделирования
                /// для текущего значения параметра J или B
                bool key = true;
                for (int i = 0; i < NU; i++)
                    if (m.container[i] > CritParam)
                    {
                        key = false;
                        break;
                    }
                if (key)
                {
                    /// контроль содержимого контейнера значений параметра
                    for (int i = 0; i < NU; i++)
                        cout << m.container[i] << ((i < NU-1) ? "\t":"\n");
                    /// проверка условия перехода к следующему значению списка
                    if (listP.size() > 0)// если имеется список параметров
                    {
                        /// дозапись текущего результата моделирования в файл
                        outFile.open( FileName, std::ios::app );
                        outFile << ((dep == _J) ? m.J : m.B) << "\t" << m.Uavg << "\n";
                        outFile.close();
                        /// проверка условия перехода к следующему элементу списка
                        /// и сброс счётчиков и данных для следующего этапа
                        if (itP != listP.end())
                        {
                            emit resetChart();
                            pUavg = .0f;
                            container_counter = 0;
                            if (dep == _B)// U(B)
                            {
                                /// для возможности вычисления сопротивления
                                /// задаём малый ток через образец
                                if (itP == listP.begin())
                                    emit setValue_J( 0.1 );
                                emit setValue_B(*itP);//-> updateMagneticField
                            }
                            else// U(J)
                                emit setValue_J(*itP);//-> updateInjectionСurrent
                        }
                        /// переход к следующему значению списка &
                        /// проверка условия достижения конца списка
                        /// и окончания моделирования
//                        if (itP == listP.begin())
//                            isFinished = false;
//                        --itP;
                        ++itP;
                        if (itP == listP.end())
                            isFinished = false;
                    }
                    else// списка нет -> моделирование одиночное
                        isFinished = true;
                }
            }
        }
        /// вывод данных в терминал и на графики
        if (m.counter % divider == 0)
        {
            sec = timer.currentSecsSinceEpoch() - start_time;
//            if (psec != sec)
            if (sec - psec > 5)
            {
                cout << "iteration: " << m.counter << "   <U>: " << m.Uavg; //<< endl;
                cout << "\ttime: ";
    //            hour = sec/3600;
    //            min = sec/60 - hour*3600;
    //            sec = sec - hour*3600 - min*60;
    //            if (hour > 0)
    //                 cout << hour << "[h] ";
    //            if (min > 0 || hour > 0)
    //                cout << min << "[m] " << endl;
                cout << sec << "[s]" << endl;
                data[0] = m.delta_psi;
                data[1] = m.Uinstant;
                data[2] = m.Uavg;
                data[3] = m.dUavg;// = |Uavg(t+dt)-Uavg(t)|
                psec = sec;
                emit updateChart();
            }
                emit dataReady();
        }
//        cin.get();
    }
    cout << "iteration: " << m.counter << "\t<U>: " << m.Uavg << endl;
    cout << "rate of calculation: "
         << m.counter/(timer.currentSecsSinceEpoch() - start_time) << "[iter/s]" << endl;
    ///
    isTerminated = true;
    if (isFinished)
        emit processFinished();
}
///
/// многопоточный вариант вычислений Psi
void CCalc::get_parallel_psi()
{
    static QThreadPool* ThreadPool = QThreadPool::globalInstance();
    ThreadPool->setMaxThreadCount(MaxThreadCount);
    CTask1::Counter = Ny;
    for (int k = 1; k < Ny-1;)
    {
        if (ThreadPool->activeThreadCount() < ThreadPool->maxThreadCount())
        {
            /// каждый поток вычисляет параметр порядка с учётом г.у.
            /// для всех x-координат и заданной y-координаты: Psi[:][k]
            CTask1* task = new CTask1(k++);
            ThreadPool->start(task);
        }
    }
    /// вычисления на нижней и верхней границах
    /// делаем после вычислений во внутренней области
    ThreadPool->start(new CTask1(0));
    ThreadPool->start(new CTask1(Ny-1));
    /// ожидание завершения вычислений для всего массива -> НЕ РАБОТАЕТ !
//        while (CTask::CounterActiveTask > 0 && !isTerminated)
    /// альтернативный вариант -> НЕ РАБОТАЕТ !
//        ThreadPool->waitForDone(-1);
    /// ожидание завершения
    while (ThreadPool->activeThreadCount() > 0);
}
///
/// многопоточный вариант вычислений div{Js}
void CCalc::get_parallel_divJs()
{
    static QThreadPool* ThreadPool = QThreadPool::globalInstance();
    ThreadPool->setMaxThreadCount(MaxThreadCount);
    CTask2::Counter = Ny;
    for (int k = 1; k < Ny-1;)
    {
        if (ThreadPool->activeThreadCount() < ThreadPool->maxThreadCount())
        {
            /// каждый поток вычисляет divJs
            /// для всех x-координат и заданной y-координаты: divJs[:][k]
            CTask2* task = new CTask2(k++);
            ThreadPool->start(task);
        }
    }
    ThreadPool->start(new CTask2(0));
    ThreadPool->start(new CTask2(Ny-1));
    /// ожидание завершения
    while (ThreadPool->activeThreadCount() > 0);
    /// вычисляем divJs в углах на границе
    CTask2::finish();
}

void CCalc::get_parallel_FdivJs()
{
    static QThreadPool* ThreadPool = QThreadPool::globalInstance();
    ThreadPool->setMaxThreadCount(MaxThreadCount);
    CTask3::Counter = N;
    for (int n = 0; n < N;)
    {
        if (ThreadPool->activeThreadCount() < ThreadPool->maxThreadCount())
        {
            /// каждый поток вычисляет Фурье-коэф-ты дивергенции сверхпровод. тока
            /// для всех x-координат n-ой моды: FdivJs[:][n]
            CTask3* task = new CTask3(n++);
            ThreadPool->start(task);
        }
    }
    /// ожидание завершения
    while (ThreadPool->activeThreadCount() > 0);
}

void CCalc::get_parallel_Fphi()
{
    static QThreadPool* ThreadPool = QThreadPool::globalInstance();
    ThreadPool->setMaxThreadCount(MaxThreadCount);
    CTask4::Counter = N;
    for (int n = 0; n < N;)
    {
        if (ThreadPool->activeThreadCount() < ThreadPool->maxThreadCount())
        {
            /// каждый поток вычисляет Фурье-коэф-ты потенциала
            /// для всех x-координат n-ой моды: Fphi[:][n]
            CTask4* task = new CTask4(n++);
            ThreadPool->start(task);
        }
    }
    /// ожидание завершения
    while (ThreadPool->activeThreadCount() > 0);
}
/**
 *  поиск решения уравнения Пуассона: U_xx + U_yy = V(x,y)
 *         U_y|_{y=±.5*Ly} = 0;    => с.ф.: cos(k[n]*(y-.5*Ly)); k[n] = n*Pi/Ly
 *         U_x|_{x=±.5*Lx} = -J/sigma;
**/
///
/// с помощью Фурье - метода
///
void CCalc::get_parallel_Potential()
{
    static QThreadPool* ThreadPool = QThreadPool::globalInstance();
    ThreadPool->setMaxThreadCount(MaxThreadCount);
    CTask5::Counter = N;
    for (int n = 0; n < N;)
    {
        if (ThreadPool->activeThreadCount() < ThreadPool->maxThreadCount())
        {
            /// каждый поток добавляет вклад n-ой моды во все точки phi[:][:]
            CTask5* task = new CTask5(n++);
            ThreadPool->start(task);
        }
    }
    /// ожидание завершения
    while (ThreadPool->activeThreadCount() > 0);
}
///
/// поиск стационарного состояния решения для уравнения теплопроводности:
///         U_t = U_xx + U_yy - V(x,y)
/// с теми же г.у. и нулевым н.у. (при тесте), и предыдущем распределении (при моделировании),
/// что и у уравнения Пуассона
///
void CCalc::get_parallel_Potential2(float delta_max)
{
    static QThreadPool* ThreadPool = QThreadPool::globalInstance();
    ThreadPool->setMaxThreadCount(MaxThreadCount);
    int counter = 0;
    float Sum = 1.f,  S = .0f, Mean, pMean = .0f;
    float delta = 1.f;
    while (delta > delta_max)
    {
        CTask6::sum_dphi = 0.f;
        for (int k = 1; k < Ny-1;)
        {
            if (ThreadPool->activeThreadCount() < ThreadPool->maxThreadCount())
            {
                /// каждый поток вычиляет phi[:][k]
                CTask6* task = new CTask6(k++);
                ThreadPool->start(task);
            }
        }
        ThreadPool->start(new CTask6(0));
        ThreadPool->start(new CTask6(Ny-1));
        /// ожидание завершения
        while (ThreadPool->activeThreadCount() > 0);
        if (counter % 100 == 0)
        {
            cout << counter << "\tΔ: " << delta << "\t<|Δφ|>: " << Mean << endl;
            emit dataReady();
        }
        counter++;
        /// прибавляем усредненный по всем точкам модуль разности распределений текущего потенциала
        /// и предыдущего: Sum = SUM_{i,j}{|U(x[i],y[j],t) - U(x[i],y[j],t-dt)|}
        S += CTask6::sum_dphi/Nx/Ny;
        pMean = Mean;
        Mean = S/counter;
        delta = fabs(1.f - pMean/Mean);
    }
    cout << counter << "\tΔ: " << delta << "\t<|Δφ|>: " << Mean << endl;
//         << "\tthe calculation of the potential has been finished" << endl;
    /// сдвигаем центр потенциала в 0
    float min, max, middle;
    min = max = m.phi[0][0];
    for (int i = 0; i < Nx; i++)
        for (int j = 0; j < Ny; j++)
        {
            if (min > m.phi[i][j])
                min = m.phi[i][j];
            if (max < m.phi[i][j])
                max = m.phi[i][j];
        }
    middle = .5f*(max + min);
    for (int i = 0; i < Nx; i++)
        for (int j = 0; j < Ny; j++)
            m.phi[i][j] -= middle;
    cout << min << "  " << max << "  " << middle << endl;
    emit dataReady();
}
///
///  функции для тестирования методов решения уравнения Пуассона
///
float kk = 5.f;
int nn = 1; // nn < N !!!
///
/// тестовый потенциал для уравнения Пуассона: U(x,y)
///
T CCalc::U(float x, float y)
{
    m.J = kk*sigma;
    return -m.J/sigma*x*(1.f+x*x/3.f)/(1.f+.25*Lx*Lx) + x*(x*x/3.f-.25*Lx*Lx)*cos(m.ky[nn]*(y-.5*Ly));
}
///
/// тестовая неоднородность: V(x,y) = U_xx + U_yy
///
T CCalc::V(float x, float y)
{
    m.J = kk*sigma;
    return 2.f*x*(-m.J/sigma/(1.f+.25*Lx*Lx) + cos(m.ky[nn]*(y-.5*Ly)))       // U_xx
           - x*(x*x/3.f-.25*Lx*Lx)*m.ky[nn]*m.ky[nn]*cos(m.ky[nn]*(y-.5*Ly)); // U_yy
}
///
/// \brief тест метода Фурье/метода релаксации для уравнения Пуассона
///
void CCalc::getNumerSol(bool key)
{
    if (key)
    {
        m.J = kk*sigma;
        /// 2. вычисление div{Js} (неоднородной части уравнения Пуассона): divJs[i][j]*dx^2
        for (int i = 0; i < Nx; i++)
            for (int j = 0; j < Ny; j++)
                m.divJs[i][j] = V(m.x[i], m.y[j])*dx2;
        /// многопоточные варианты вычислений потенциала
        if (m.boolCalcMethod4Potential)
        {   /// I. Фурье-метод
            /// 3. вычисление фурье-образа div{Js} методом трапеций
            CTask3::setModel( &m );
            get_parallel_FdivJs();
            /// 4. вычисление фурье-образа потенциала методом прогонки
            CTask4::setModel( &m );
            get_parallel_Fphi();
            /// 5. вычисление потенциала из его фурье-образа
            CTask5::setModel( &m );
            get_parallel_Potential();
            ///
            emit dataReady();
            emit AnalytSolReady(false);
        }
        else
        {   /// II. Метод релаксации -> решение уравнения теплопроводности
            emit AnalytSolReady(false);
            /// сброс потенциала в ноль
            for (int n = 0; n < Nx-1; n++)
                for (int k = 0; k < Ny-1; k++)
                    m.phi[n][k] = .0f;
            CTask6::setModel( &m );
            std::thread th( &CCalc::get_parallel_Potential2, this, 1e-5 );
            th.detach();
        }
    }
}
///
/// \brief CCalc::fixData сохраняем данные в файл -> моментальный "снимок" состояния
///
void CCalc::fixData()
{
    ofstream outFile;
    outFile.open( "Fphi.dat", std::ofstream::out );
    outFile.precision(7);
    outFile.setf( std::ios::fixed, std::ios::adjustfield );
    for (int i = 0; i < Nx; i++)
    {
        outFile << m.x[i] << "\t";
        for (int n = 0; n < N; n++)
            outFile << m.Fphi[i][n] << ((n < N-1) ? "\t":"");
        outFile << "\n";
    }
    outFile.close();
    outFile.open( "FdivJs.dat", std::ofstream::out );
    outFile.precision(7);
    outFile.setf( std::ios::fixed, std::ios::adjustfield );
    for (int i = 0; i < Nx; i++)
    {
        outFile << m.x[i] << "\t";
        for (int n = 0; n < N; n++)
            outFile << m.FdivJs[i][n] << ((n < N-1) ? "\t":"");
        outFile << "\n";
    }
    outFile.close();
}
///
/// \brief аналитическое решение уравнения Пуассона
///
void CCalc::getAnalytSol(bool key)
{
    if (key)
    {
        /// аналитическое решение
        for (int i = 0; i < Nx; i++)
            for (int j = 0; j < Ny; j++)
                m.phi[i][j] = U(m.x[i], m.y[j]);
        emit dataReady();
        emit NumerSolReady(false);
    }
}
///
/// \brief print_matrix
/// \param name
/// \param matrix
/// \param rows
/// \param cols
/// \param Nmax
///
void print_matrix(string name, float** matrix, int rows, int cols, int Nmax)
{
    cout << "mode | " << name << endl;
    for (int n = 0; n < rows; n++)
    {
        cout << n << ":  ";
        for (int i = 0; i < cols; i++)
            cout << matrix[i][n] << ((i < cols-1) ? "   " : "\n");
    }
    cout << "\t\t...\n";
    for (int n = Nmax-rows; n < Nmax; n++)
    {
        cout << n << ":  ";
        for (int i = 0; i < cols; i++)
            cout << matrix[i][n] << ((i < cols-1) ? "   " : "\n");
    }
    cout << "\n\n";
}
