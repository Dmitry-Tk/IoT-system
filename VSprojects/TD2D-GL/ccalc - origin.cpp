#include "ccalc.h"
//#include "unistd.h"
#include <QThreadPool>
#include <QDateTime>
#include <iostream>
#include <chrono>
#include <random>
#include <execution>
#include <fstream>
#include <iomanip>//setw(..)
#include <thread>

/// Проблемы:
/// 1. график фазы psi имеет резкие ступенчатые границы, а часто вообще не рисуется из-за nan
/// 2. граничные условия в углах все равно работают не очень хорошо -> сильные ошибки
///    в распределении потенциала на границе -> медленный выход на стационар.
///    состояние при моделировании
///
// 12.11 граничные условия для psi сделал вычисляемыми после вычислений во внутренней области
//       с использованием значений psi (во внутренней области) новой итерации; ранее
//       для вычисления npsi на границе использовалась psi предыдущей итерации, теперь
//       используется psi текущей итерации

using namespace std;

/// генератор случайных чиселл
random_device rd;
mt19937 engine( rd() );// каждый раз случайная
//mt19937 engine( 5 ); // фиксированная последовательность
uniform_real_distribution<float> real_distribution(0.0f, 1.0f);
auto Rand = bind(real_distribution, engine);
/// для временных измерений
QDateTime timer;
quint64 start_time;
/// вспомоготальные функции
float get_pinning_dist(float x, float y);
void getSolSLAE(CPoint p[3], CPoint& res);
void print_matrix(string name, float** matrix, int rows, int cols, int Nmax);

///
/// \brief класс СTask1 для параллельного вычисления параметра порядка
///
class СTask1 : public QRunnable
{
public:
    СTask1(int k)
    {
        this->k = k;
    }
    ~СTask1()
    {
    }
    static void setModel(SModel* model)
    {
        m = model;
        Sum[0] = czero.real();
        Sum[1] = czero.imag();
    }
    static int Counter;
    static float Sum[2];

private:
    void run() override
    {
        /// граничные условия для параметра порядка:
        ///   без электродов: d(U_mu*Psi)/dmu |_{\vec{n}} = 0 (следствие Js|_{normal} = 0)
        ///   с электродами, но без учета потенциала: conj(U_mu)*d(U_mu*Psi)/dmu |_{\vec{n}} = i*Jx/conj(Psi)|_{\vec{n}}
        if (k == 0)
        {   /// y = -.5*Ly : нижняя граница
            for (int n = 0; n < Nx; n++)
            {
                m->npsi[n][k] = m->Uy[n][k+1]/m->Uy[n][k]*m->npsi[n][k+1];
                m->delta_psi += abs(m->npsi[n][k] - m->psi[n][k])*abs(m->npsi[n][k] - m->psi[n][k]);
            }
        }
        else if (k == Ny-1)
        {   /// y = +.5*Ly : верхняя граница
            for (int n = 0; n < Nx; n++)
            {
                m->npsi[n][k] = m->Uy[n][k-1]/m->Uy[n][k]*m->npsi[n][k-1];
                m->delta_psi += abs(m->npsi[n][k] - m->psi[n][k])*abs(m->npsi[n][k] - m->psi[n][k]);
            }
        }
        else
        {   /// -.5*Ly < y < .5*Ly
            complex<T> dpsi, ft;
            for (int n = 1; n < Nx-1; n++)
            {
                float mod2 = m->psi[n][k].real()*m->psi[n][k].real() + m->psi[n][k].imag()*m->psi[n][k].imag();
                dpsi = m->C[0]*(conj(m->Ux[n][k])*(m->Ux[n+1][k]*m->psi[n+1][k] + m->Ux[n-1][k]*m->psi[n-1][k]) - m->psi[n][k] - m->psi[n][k])
                     + m->C[1]*(conj(m->Uy[n][k])*(m->Uy[n][k+1]*m->psi[n][k+1] + m->Uy[n][k-1]*m->psi[n][k-1]) - m->psi[n][k] - m->psi[n][k])
                     + m->dt*(1.f - mod2)*m->psi[n][k];
//                     + m->dt*(m->f[n][k] - mod2)*m->psi[n][k];
                /// старый вариант: учёт электрического поля через инжекцию тока вдоль оси x
//                m->npsi[n][k] = m->psi[n][k] + dpsi - im*m->dt*kappa*m->phi[n][k]*m->psi[n][k];
//                ft = im*m->phi[n][k]*m->dt;
//                m->npsi[n][k] = (m->psi[n][k] + dpsi)*(1.f - ft + .5f*ft*ft);
                m->npsi[n][k] = (m->psi[n][k] + dpsi)*exp(-im*m->phi[n][k]*m->dt);
                m->delta_psi += abs(m->npsi[n][k] - m->psi[n][k])*abs(m->npsi[n][k] - m->psi[n][k]);
            }

            /// старый вариант: учёт электрического поля через инжекцию тока вдоль оси x
            if (m->boolElectricField)
            {
                /// I
//                m->npsi[0][k] = m->Ux[1][k]/m->Ux[0][k]*m->psi[1][k] - im*m->J0/sigma/conj(m->psi[0][k])*dx;
//                m->npsi[Nx-1][k] = m->Ux[Nx-2][k]/m->Ux[Nx-1][k]*m->psi[Nx-2][k] + im*m->J0/sigma/conj(m->psi[Nx-1][k])*dx;                /// II
                m->npsi[0][k] = m->npsi[Nx-1][k] = czero;// // x = -Lx/2; +Lx/2 : левая и правая границы
            }
            else
            {
                m->npsi[0][k] = m->Ux[1][k]/m->Ux[0][k]*m->psi[1][k];// x = -Lx/2 : левая граница
                m->npsi[Nx-1][k] = m->Ux[Nx-2][k]/m->Ux[Nx-1][k]*m->psi[Nx-2][k];// x = +Lx/2 : правая граница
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
SModel* СTask1::m = nullptr;
int СTask1::Counter = 0;
float СTask1::Sum[2] = {0.0f, 0.0f};
///
/// \brief класс СTask2 для параллельного вычисления div{Js}*dx^2
///
class СTask2 : public QRunnable
{
public:
    СTask2(int k)
    {
        this->k = k;
    }
    ~СTask2()
    {
    }
    static void setModel(SModel* model)
    {
        m = model;
    }
    static int Counter;
private:
    void run() override
    {   /// *) в углах границы расчёты выполняются не здесь, а отдельно
        /// (после завершения всех задач для этого класса)
        /// *) на границах (вне углов) используются следующие аппроксимации 2-ой производной
        /// f"(x) = (-f(x+3dx)+4f(x+2dx)-5f(x+dx)+2f(x))/dx^2 - левой и нижней границах
        /// f"(x) = (-f(x-3dx)+4f(x-2dx)-5f(x-dx)+2f(x))/dx^2 - правой и верхней границах
        /// поскольку при вычислении psi(x,t) на границах используется условие : Js|_{norm} = 0,
        /// то подразумевается, что и здесь это условие автоматически инкорпорировано
        /// *) другой вариант - явное использование разностных формул с Jsx или Jsy
        /// и явном задании условий: Jsx|_{x=-Lx, +Lx}=0 и Jsy|_{y=-Ly, +Ly}=0
        /// *) имела место ошибка: в f"(x) отсутствовало слагаемое 2f(x), что кажется усиливало
        /// ошибки на граница
        complex<T> dJsxdx, dJsydy;
        if (k == 0)
        {   /// y = -.5*Ly: нижняя граница
            for (int n = 1; n < Nx-1; n++)
            {
                dJsxdx = conj(m->Ux[n][k]*m->psi[n][k])*
                            (m->Ux[n+1][k]*m->psi[n+1][k] + m->Ux[n-1][k]*m->psi[n-1][k]);
                if (m->sw1)/// мой вариант
                    dJsydy = conj(m->Uy[n][k]*m->psi[n][k])*
                        (-m->Uy[n][k+3]*m->psi[n][k+3] + 4.f*m->Uy[n][k+2]*m->psi[n][k+2]
                        - 5.f*m->Uy[n][k+1]*m->psi[n][k+1] + 2.f*m->Uy[n][k]*m->psi[n][k]);
               else/// Kapra: dJsydy = (Jsy[n][1] - Jsy[n][0])/dy + O(dy) = Jsy[n][1]/dy
                   dJsydy = .5f*conj(m->Uy[n][1]*m->psi[n][1])*
                            (m->Uy[n][2]*m->psi[n][2] - m->Uy[n][0]*m->psi[n][0]);
                /// периодический вариант
//                dJsdy = conj(m->Uy[n][k]*m->psi[n][k])*
//                        (m->Uy[n][1]*m->psi[n][1] + m->Uy[n][Ny-1]*m->psi[n][Ny-1]);
                m->divJs[n][k] = (dJsxdx.imag() + p2*dJsydy.imag())/kappa;
            }
        }
        else if (k == Ny-1)
        {   /// y = +.5*Ly: верхняя граница
            for (int n = 1; n < Nx-1; n++)
            {
                dJsxdx = conj(m->Ux[n][k]*m->psi[n][k])*
                        (m->Ux[n+1][k]*m->psi[n+1][k] + m->Ux[n-1][k]*m->psi[n-1][k]);
                if (m->sw1)/// мой вариант
                    dJsydy = conj(m->Uy[n][k])*conj(m->psi[n][k])*
                        (-m->Uy[n][k-3]*m->psi[n][k-3] + 4.f*m->Uy[n][k-2]*m->psi[n][k-2]
                        - 5.f*m->Uy[n][k-1]*m->psi[n][k-1] + 2.f*m->Uy[n][k]*m->psi[n][k]);
                else/// Kapra: dJsydy = (Jsy[n][Ny-1] - Jsy[n][Ny-2])/dy + O(dy) = -Jsy[n]Ny-2]/dy
                   dJsydy = .5f*conj(m->Uy[n][Ny-2]*m->psi[n][Ny-2])*
                          (m->Uy[n][Ny-1]*m->psi[n][Ny-1] - m->Uy[n][Ny-3]*m->psi[n][Ny-3]);
                /// периодический вариант
//                dJsdy = conj(m->Uy[n][k]*m->psi[n][k])*
//                        (m->Uy[n][0]*m->psi[n][0] + m->Uy[n][Ny-2]*m->psi[n][Ny-2]);
                m->divJs[n][k] = (dJsxdx.imag() + p2*dJsydy.imag())/kappa;
            }
        }
        else/// 0 < k < Ny-1
        {
            /// x = -.5*Lx: левая граница
            if (m->sw1)/// мой вариант
                dJsxdx = conj(m->Ux[0][k]*m->psi[0][k])*
                    (-m->Ux[3][k]*m->psi[3][k] + 4.f*m->Ux[2][k]*m->psi[2][k]
                    - 5.f*m->Ux[1][k]*m->psi[1][k] + 2.f*m->Ux[0][k]*m->psi[0][k]);
            else/// Kapra: dJsxdx = (Jsx[1][k] - Jsx[0][k])/dx + O(dx) = Jsy[1][k]/dx
                dJsxdx = .5f*conj(m->Ux[1][k]*m->psi[1][k])*
                        (m->Ux[2][k]*m->psi[2][k] - m->Ux[0][k]*m->psi[0][k]);
            /// периодический вариант
//            dJsdx = conj(m->Ux[0][k]*m->psi[0][k])*
//                    (m->Ux[1][k]*m->psi[1][k] + m->Ux[Nx-1][k]*m->psi[Nx-1][k]);
            dJsydy = conj(m->Uy[0][k]*m->psi[0][k])*
                    (m->Uy[0][k+1]*m->psi[0][k+1] + m->Uy[0][k-1]*m->psi[0][k-1]);
            m->divJs[0][k] = (dJsxdx.imag() + p2*dJsydy.imag())/kappa;
            /// -.5*Lx < x < .5*Lx
            for (int n = 1; n < Nx-1; n++)
            {
                dJsxdx = conj(m->Ux[n][k]*m->psi[n][k])*
                        (m->Ux[n+1][k]*m->psi[n+1][k] + m->Ux[n-1][k]*m->psi[n-1][k]);
                dJsydy = conj(m->Uy[n][k]*m->psi[n][k])*
                        (m->Uy[n][k+1]*m->psi[n][k+1] + m->Uy[n][k-1]*m->psi[n][k-1]);
                m->divJs[n][k] = (dJsxdx.imag() + p2*dJsydy.imag())/kappa;
            }
            /// x = +.5*Lx: правая граница
            if (m->sw1)/// мой вариант
                dJsxdx = conj(m->Ux[Nx-1][k]*m->psi[Nx-1][k])*
                    (-m->Ux[Nx-4][k]*m->psi[Nx-4][k] + 4.f*m->Ux[Nx-3][k]*m->psi[Nx-3][k]
                    - 5.f*m->Ux[Nx-2][k]*m->psi[Nx-2][k] + 2.f*m->Ux[Nx-1][k]*m->psi[Nx-1][k]);
            else/// Kapra: dJsxdx = (Jsx[Nx-1][k] - Jsx[Nx-2][k])/dx + O(dx) = -Jsy[Nx-2][k]/dx
                dJsxdx = .5f*conj(m->Ux[Nx-2][k]*m->psi[Nx-2][k])*
                        (m->Ux[Nx-1][k]*m->psi[Nx-1][k] - m->Ux[Nx-3][k]*m->psi[Nx-3][k]);
            /// периодический вариант
//            dJsdx = conj(m->Ux[Nx-1][k]*m->psi[Nx-1][k])*
//                    (m->Ux[0][k]*m->psi[0][k] + m->Ux[Nx-2][k]*m->psi[Nx-2][k]);
            dJsydy = conj(m->Uy[Nx-1][k]*m->psi[Nx-1][k])*
                    (m->Uy[Nx-1][k+1]*m->psi[Nx-1][k+1] + m->Uy[Nx-1][k-1]*m->psi[Nx-1][k-1]);
            m->divJs[Nx-1][k] = (dJsxdx.imag() + p2*dJsydy.imag())/kappa;
        }
        Counter--;
    }
    int k;/**< индекс строки обрабатываемой отдельным потоком */
    static SModel* m;
};
SModel* СTask2::m = nullptr;
int СTask2::Counter = 0;
///
/// \brief класс СTask3 для параллельного вычисления Фурье-коэф-тов дивергенции сверхпровод. тока
///
class СTask3 : public QRunnable
{
public:
    СTask3(int n)
    {
        this->n = n;
    }
    ~СTask3()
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
SModel* СTask3::m = nullptr;
int СTask3::Counter = 0;
///
/// \brief класс СTask4 для параллельного вычисления Фурье-коэф-тов потенциала
///
class СTask4 : public QRunnable
{
public:
    СTask4(int n)
    {
        this->n = n;
    }
    ~СTask4()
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
        T f[Nx];
        /// Фурье-коэффициент для нулевой моды  (ky[n=0] = 0)
        /// решаем f'(x,ky[0]) = div{Js}(x,ky[0])*dx^2 = D(x), где f(x)=phi'(x,ky[0])
        f[0] = m->J/sigma;
        f[Nx-1] = -m->J/sigma;// ??? согласно формуле д.б. "-", согласно физич. соображениям - "+"
        /// 1. учитываем оба граничных условия
//        for (int i = 2; i < Nx-1; i=i+2)
//        {
//            f[i] = f[i-2] + 2*m->FdivJs[i-1][0]/dx;// + O(dx^2)
//            f[Nx-1-i] = f[Nx+1-i] - 2*m->FdivJs[Nx-i][0]/dx;// + O(dx^2)
//        }
        /// 2. учитываем только левое граничное условие
        f[1] = f[0] + (c1*m->FdivJs[1][0] + c2*m->FdivJs[0][0])*dx;// + O(dx^2)
        for (int i = 2; i < Nx-1; i++)
            f[i] = f[i-1] + (c3*m->FdivJs[i+1][0] + c4*m->FdivJs[i][0] + c3*m->FdivJs[i-1][0])/dx;// + O(dx^2)
        f[Nx-1] = f[Nx-2] + (c5*m->FdivJs[Nx-1][0] + c6*m->FdivJs[Nx-2][0] - c3*m->FdivJs[Nx-3][0])/dx;// + O(dx^2)
        /// решаем phi'(x,ky[0]) = f(x,ky[0])
        m->Fphi[0][0] = .0f;
        m->Fphi[1][0] = m->Fphi[0][0] + (c1*f[1] + c2*f[0])*dx;// + O(dx^2)
        for (int i = 2; i < Nx-1; i++)
            m->Fphi[i][0] = m->Fphi[i-1][0] + (c3*f[i+1] + c4*f[i] + c3*f[i-1])*dx;// + O(dx^2)
        m->Fphi[Nx-1][0] = m->Fphi[Nx-2][0] + (c5*f[Nx-1] + c6*f[Nx-2] - c3*f[Nx-3])*dx;// + O(dx^2)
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
SModel* СTask4::m = nullptr;
int СTask4::Counter = 0;
///
/// \brief класс СTask5 для параллельного вычисления потенциала с помощью его Фурье-разложения
///
class СTask5 : public QRunnable
{
public:
    СTask5(int n)
    {
        this->n = n;
    }
    ~СTask5()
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
SModel* СTask5::m = nullptr;
int СTask5::Counter = 0;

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
            Ax =-0.5f*m.B*m.y[j];
            Ay = 0.5f*m.B*m.x[i];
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
            m.Cos[n][j] = (n > 0) ? cos(m.ky[n]*(m.y[j] - .5f*Ly)) : .5f;
    }
    for (int n = 0; n < Nlines; n++)
        data[n] = 0.0f;
    for (int i = 0; i < NU; i++)
        m.container[i] = 0.0f;
    /// вычисляем модулированную kappa и производные коэф-ты: C[0] & C[1]
    for (int i = 0; i < Nx; i++)
        for (int j = 0; j < Ny; j++)
        {
            T CosSinX = sin(2*M_PI*(m.x[i] + .5*Lx)/Lx*modulation[0]);
            T CosSinY = sin(2*M_PI*(m.y[j] + .5*Ly)/Ly*modulation[1]);
//            T arg = fabs(60.f*CosSinX*CosSinX*CosSinX*CosSinY*CosSinY*CosSinY);
            T arg = fabs(10.f*CosSinX*CosSinY);
            m.f[i][j] = 2*(tanh(arg) - 0.5f);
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
    cout << ((m.boolElectricField) ? "the electric field is present" : "the electric field is absent") << endl;
    cout << "bound conditions: " << ((m.sw1) ? "my variant" : "Kapra") << std::endl;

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

void CCalc::updateInjectionСurrent(T J)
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
            m.container[i] = 1.0f;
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
    for (int i = 0; i < Nx; i++)
        for (int j = 0; j < Ny; j++)
        {
//            T CosX = cos(2*M_PI*(m.x[i] + .5*Lx)/Lx*modulation[0]);
//            T CosY = cos(2*M_PI*(m.y[j] + .5*Ly)/Ly*modulation[1]);
            m.f[i][j] = get_pinning_dist(m.x[i], m.y[j]); //CosX*CosX*CosX*CosY*CosY*CosY;
        }
}
///
/// \brief CCalc::getListP подготовка списка заданий моделирования ->
///                        заполняем список значений параметра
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
            listP << 1.e-4 << 2.e-4 << 3.e-4 << 4.e-4; listP << 5.e-4 << 6.e-4 << 7.e-4 << 8.e-4 << 9.e-4;
            listP << 1.e-3 << 2.e-3 << 3.e-3 << 4.e-3; listP << 5.e-3 << 6.e-3 << 7.e-3 << 8.e-3 << 9.e-3;
            listP << 1.e-2 << 2.e-2 << 3.e-2 << 4.e-2; listP << 5.e-2 << 6.e-2 << 7.e-2 << 8.e-2 << 9.e-2;
            listP << 1.e-1 << 2.e-1 << 3.e-1 << 4.e-1; listP << 5.e-1 << 6.e-1 << 7.e-1 << 8.e-1 << 9.e-1;
//            float factor = 1e-3;
//            for (int j = -3; j < 0; j++)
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
///
/// используются link variables
/// iterations: 10040 -> time of calculation: 236[s] =~42[it/sec] (1 thread)
void CCalc::process1()
{
    start_time = timer.currentMSecsSinceEpoch();
    cout << "start the process with the link variables" << endl;
    isTerminated = isFinished = false;
    if (!boolContinue)
    {
        m.delta_psi = 1.0;// если используется для прерывания расчетов
        m.counter = 0;
        m.t = 0.0;
    }
    ///
    while (!isTerminated && !isFinished && !isnan(m.delta_psi) && !isinf(m.delta_psi))// && delta_psi > 1e-6)
    {
        m.delta_psi = 0.0;
        /// обновляем данные внутри массива последовательно
        for (int n = 1; n < Nx-1; n++)
        {
            for (int k = 1; k < Ny-1; k++)
            {
                float mod2 = m.psi[n][k].real()*m.psi[n][k].real() + m.psi[n][k].imag()*m.psi[n][k].imag();
                m.npsi[n][k] = m.psi[n][k]
                        + m.C[0]*(conj(m.Ux[n][k])*(m.Ux[n+1][k]*m.psi[n+1][k] + m.Ux[n-1][k]*m.psi[n-1][k]) - m.psi[n][k] - m.psi[n][k])
                        + m.C[1]*(conj(m.Uy[n][k])*(m.Uy[n][k+1]*m.psi[n][k+1] + m.Uy[n][k-1]*m.psi[n][k-1]) - m.psi[n][k] - m.psi[n][k])
                        + m.dt*(1.0f - mod2)*m.psi[n][k]
                        - im*m.dt*kappa*m.phi[n][k]*m.psi[n][k];

                m.delta_psi += abs(m.npsi[n][k] - m.psi[n][k])*abs(m.npsi[n][k] - m.psi[n][k]);
            }
        }
        /// граничные условия d(Psi*U_mu)/dmu |_{граница} = 0
        for (int k = 1; k < Ny-1; k++)//вдоль оси y
        {
            m.npsi[0][k] = m.psi[1][k]*m.Ux[1][k]/m.Ux[0][k];               // bound: x = -Lx/2
            m.npsi[Nx-1][k] = m.psi[Nx-2][k]*m.Ux[Nx-2][k]/m.Ux[Nx-1][k];   // bound: x = +Lx/2
            m.delta_psi += abs(m.npsi[0][k] - m.psi[0][k])*abs(m.npsi[0][k] - m.psi[0][k])
                   + abs(m.npsi[Nx-1][k] - m.psi[Nx-1][k])*abs(m.npsi[Nx-1][k] - m.psi[Nx-1][k]);
        }
        for (int n = 1; n < Nx-1; n++)//вдоль оси x
        {
            m.npsi[n][0] = m.psi[n][1]*m.Uy[n][1]/m.Uy[n][0];               // bound: y = -Ly/2
            m.npsi[n][Ny-1] = m.psi[n][Ny-2]*m.Uy[n][Ny-2]/m.Uy[n][Ny-1];   // bound: y = +Ly/2
            m.delta_psi += abs(m.npsi[n][0] - m.psi[n][0])*abs(m.npsi[n][0] - m.psi[n][0])
                   + abs(m.npsi[n][Ny-1] - m.psi[n][Ny-1])*abs(m.npsi[n][Ny-1] - m.psi[n][Ny-1]);
        }
        /// углы
        m.npsi[0][0] = 0.5f*(m.npsi[0][1] + m.npsi[1][0]);
        m.npsi[0][Ny-1] = 0.5f*(m.npsi[0][Ny-2] + m.npsi[1][Ny-1]);
        m.npsi[Nx-1][0] = 0.5f*(m.npsi[Nx-2][0] + m.npsi[Nx-1][1]);
        m.npsi[Nx-1][Ny-1] = 0.5f*(m.npsi[Nx-1][Ny-2] + m.npsi[Nx-2][Ny-1]);
        /// учёт электрического поля - инжекция тока
        if (m.boolElectricField)
        {
            for (int n = 0; n < Nx; n++)
            {
                m.npsi[n][0] -= im*m.J*dy*conj(m.psi[n][0])/m.Uy[n][0];// bound: y = -Ly/2
//                npsi[n][0] *= exp(im*kappa*(-0.5f*Ly)*mp.J0/npsi[n][0]/conj(npsi[n][0])*dy);        // bound: y = -Ly/2
                m.npsi[n][Ny-1] += im*m.J*dy*conj(m.psi[n][Ny-1])/m.Uy[n][Ny-1];// bound: y = +Ly/2
//                npsi[n][Ny-1] *= exp(im*kappa*(0.5f*Ly)*mp.J0/npsi[n][Ny-1]/conj(npsi[n][Ny-1])*dy);// bound: y = +Ly/2
            }
        }
        /// перенос данных: psi <- npsi
        for (int n = 0; n < Nx; n++)
            for (int k = 0; k < Ny; k++)
                m.psi[n][k] = m.npsi[n][k];
        ///
        if (m.counter % divider == 0)
        {
            cout << "iteration: " << m.counter << "\tdelta_psi: " << m.delta_psi << endl;
            emit dataReady();
        }
        m.t += m.dt;
        m.counter++;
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
         << "on the maxThreadCount(): " << ThreadPool->maxThreadCount()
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
    СTask1::setModel( &m );
    СTask2::setModel( &m );
    СTask3::setModel( &m );
    СTask4::setModel( &m );
    СTask5::setModel( &m );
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
    /// получаем список заданий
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
//        cout << "(" << СTask1::Sum[0] << ", " << СTask1::Sum[1] << ")" << endl;
        /// перенос данных psi <- npsi
        for (int n = 0; n < Nx; n++)
            for (int k = 0; k < Ny; k++)
                m.psi[n][k] = m.npsi[n][k];
        /// 2. вычисление div{Js}
        get_parallel_divJs();
        /// 3. вычисление фурье-образа div{Js} методом трапеций
        get_parallel_FdivJs();
        /// 4. решение уравнения Пуассона для фурье-образа потенциала методом прогонки
        get_parallel_Fphi();
        /// 5. восстановление потенциала из его фурье-образа
        get_parallel_Potential();
        /// вычисляем мгновенное, усредненное по времени напряжение и его производную по времени
        m.Uinstant = .0f;
        for (int j = 0; j < Ny; j++)
            m.Uinstant += m.phi[Nx-1][j] - m.phi[0][j];
        m.Uinstant /= (Ny-1);
        m.countU++;
        m.Sum4Uavg += m.Uinstant;
        pUavg = m.Uavg;
        m.Uavg = m.Sum4Uavg/m.countU;
        m.dUavg = fabs((m.Uavg - pUavg)/m.Uavg);
        m.t += m.dt;
        m.counter++;
        /// вычисление статистических данных для напряжения
        if (m.countU % m.countU_max == 0)
        {
            /// обновляем массив маркеров отслеживаемого параметра
            emit updateScatter(m.counter, m.dUavg);
            /// заполняем контейнер анализируемого параметра (отн. изменение усредненного напряжения),
            /// используя циклический счётчик с шагом countU_max
            m.container[container_counter] = m.dUavg;
            container_counter = (container_counter < NU-1) ? container_counter+1 : 0;
            /// проверка условия заполненности контейнера анализируемого параметра
            if (m.countU > m.countU_Max)
            {
                /// проверка условия окончания текущего этапа моделирования
                /// для текущего значения параметра J или B - все значения
                /// в контейнере д.б. меньше крит. значения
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
                            {
                                cout << "iterations for this J-value: " << m.countU << endl;
                                emit setValue_J(*itP);//-> updateInjectionСurrent
                            }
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
//                cout << "iteration: " << m.counter << "\tdelta_psi: " << m.delta_psi; //<< endl;
//                cout << "\ttime: ";
    //            hour = sec/3600;
    //            min = sec/60 - hour*3600;
    //            sec = sec - hour*3600 - min*60;
    //            if (hour > 0)
    //                 cout << hour << "[h] ";
    //            if (min > 0 || hour > 0)
    //                cout << min << "[m] " << endl;
//                cout << sec << "[s]" << endl;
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
    cout << "iteration: " << m.counter << "\tdelta_psi: " << m.delta_psi << endl;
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
    СTask1::Counter = N;
    for (int j = 0; j < Ny;)
    {
        if (ThreadPool->activeThreadCount() < ThreadPool->maxThreadCount())
        {
            /// каждый поток вычисляет параметр порядка с учётом г.у.
            /// для всех x-координат и заданной y-координаты: Psi[0..Nx-1][j]
            СTask1* task = new СTask1(j++);
            ThreadPool->start(task);
        }
    }
    /// на верхней и нижней границах
//    ThreadPool->start(new СTask1(0));
//    ThreadPool->start(new СTask1(Ny-1));
    /// ожидание завершения вычисления для всего массива -> НЕ РАБОТАЕТ !
//        while (СTask::CounterActiveTask > 0 && !isTerminated)
    /// альтернативный вариант -> тоже НЕ РАБОТАЕТ !
//        ThreadPool->waitForDone(-1);
    /// граничные условия в углах -> среднее по двум ближайшим точкам
//    m.npsi[0][0] = .5f*(m.npsi[0][1] + m.npsi[1][0]);
//    m.npsi[0][Ny-1] = .5f*(m.npsi[0][Ny-2] + m.npsi[1][Ny-1]);
//    m.npsi[Nx-1][0] = .5f*(m.npsi[Nx-2][0] + m.npsi[Nx-1][1]);
//    m.npsi[Nx-1][Ny-1] = .5f*(m.npsi[Nx-1][Ny-2] + m.npsi[Nx-2][Ny-1]);
}
///
/// многопоточный вариант вычислений div{Js}
void CCalc::get_parallel_divJs()
{
    static QThreadPool* ThreadPool = QThreadPool::globalInstance();
    ThreadPool->setMaxThreadCount(MaxThreadCount);
    СTask2::Counter = Ny;
    /// считаем во внутренней области
    for (int k = 0; k < Ny;)
    {
        if (ThreadPool->activeThreadCount() < ThreadPool->maxThreadCount())
        {
            /// каждый поток вычисляет div{Js}
            /// для всех x-координат и заданной y-координаты: div{Js}[0..Nx-1][j]
            СTask2* task = new СTask2(k++);
            ThreadPool->start(task);
        }
    }
    /// на верхней и нижней границах
//    ThreadPool->start(new СTask2(0));
//    ThreadPool->start(new СTask2(Ny-1));
    /// ожидание завершения
    /// ...
    /// г.у. для углов
    if (m.sw1)/// мой вариант
    {/// простейший вариант - арифмет. среднее двух ближайших соседей
        /// как улучшить
        m.divJs[0][0] = .5f*(m.divJs[0][1] + m.divJs[1][0]);
        m.divJs[0][Ny-1] = .5f*(m.divJs[0][Ny-2] + m.divJs[1][Ny-1]);
        m.divJs[Nx-1][0] = .5f*(m.divJs[Nx-2][0] + m.divJs[Nx-1][1]);
        m.divJs[Nx-1][Ny-1] = .5f*(m.divJs[Nx-1][Ny-2] + m.divJs[Nx-2][Ny-1]);
//        complex<T> dJsxdx, dJsydy;
//        int n, k;
//        n = k = 0;
//        dJsxdx = conj(m.Ux[n][k]*m.psi[n][k])*
//            (-m.Ux[n+3][k]*m.psi[n+3][k] + 4.f*m.Ux[n+2][k]*m.psi[n+2][k] - 5.f*m.Ux[n+1][k]*m.psi[n+1][k] + 2.f*m.Ux[n][k]*m.psi[n][k]);
//        dJsydy = conj(m.Uy[n][k]*m.psi[n][k])*
//            (-m.Uy[n][k+3]*m.psi[n][k+3] + 4.f*m.Uy[n][k+2]*m.psi[n][k+2] - 5.f*m.Uy[n][k+1]*m.psi[n][k+1] + 2.f*m.Uy[n][k]*m.psi[n][k]);
//        m.divJs[n][k] = (dJsxdx.imag() + p2*dJsydy.imag())/kappa;
//        n = Nx-1; k = 0;
//        dJsxdx = conj(m.Ux[n][k]*m.psi[n][k])*
//            (-m.Ux[n-3][k]*m.psi[n-3][k] + 4.f*m.Ux[n-2][k]*m.psi[n-2][k] - 5.f*m.Ux[n-1][k]*m.psi[n-1][k] + 2.f*m.Ux[n][k]*m.psi[n][k]);
//        dJsydy = conj(m.Uy[n][k]*m.psi[n][k])*
//            (-m.Uy[n][k+3]*m.psi[n][k+3] + 4.f*m.Uy[n][k+2]*m.psi[n][k+2] - 5.f*m.Uy[n][k+1]*m.psi[n][k+1] + 2.f*m.Uy[n][k]*m.psi[n][k]);
//        m.divJs[n][k] = (dJsxdx.imag() + p2*dJsydy.imag())/kappa;
//        n = Nx-1; k = Ny-1;
//        dJsxdx = conj(m.Ux[n][k]*m.psi[n][k])*
//            (-m.Ux[n-3][k]*m.psi[n-3][k] + 4.f*m.Ux[n-2][k]*m.psi[n-2][k] - 5.f*m.Ux[n-1][k]*m.psi[n-1][k] + 2.f*m.Ux[n][k]*m.psi[n][k]);
//        dJsydy = conj(m.Uy[n][k]*m.psi[n][k])*
//            (-m.Uy[n][k-3]*m.psi[n][k-3] + 4.f*m.Uy[n][k-2]*m.psi[n][k-2] - 5.f*m.Uy[n][k-1]*m.psi[n][k-1] + 2.f*m.Uy[n][k]*m.psi[n][k]);
//        m.divJs[n][k] = (dJsxdx.imag() + p2*dJsydy.imag())/kappa;
//        n = 0; k = Ny-1;
//        dJsxdx = conj(m.Ux[n][k]*m.psi[n][k])*
//            (-m.Ux[n+3][k]*m.psi[+3][k] + 4.f*m.Ux[n+2][k]*m.psi[n+2][k] - 5.f*m.Ux[n+1][k]*m.psi[n+1][k] + 2.f*m.Ux[n][k]*m.psi[n][k]);
//        dJsydy = conj(m.Uy[n][k]*m.psi[n][k])*
//            (-m.Uy[n][k-3]*m.psi[n][k-3] + 4.f*m.Uy[n][k-2]*m.psi[n][k-2] - 5.f*m.Uy[n][k-1]*m.psi[n][k-1] + 2.f*m.Uy[n][k]*m.psi[n][k]);
//        m.divJs[n][k] = (dJsxdx.imag() + p2*dJsydy.imag())/kappa;
    }
    else/// как у Капры
    {
        complex<T> Jsxf, Jsxb, Jsyf, Jsyb;
        /// divJs(x=-Lx, y=-Ly) = ((Jsx[1][0]-Jsx[0][0])/dx + (Jsy[0][1]-Jsy[0][0]))/dx =
        ///                     = (Jsx[1][0]/dx + Jsy[0][1]/dy)
        Jsxf = conj(m.Ux[1][0]*m.psi[1][0])*(m.Ux[2][0]*m.psi[2][0] - m.Ux[0][0]*m.psi[0][0]);// /dx
        Jsyf = conj(m.Uy[0][1]*m.psi[0][1])*(m.Uy[0][2]*m.psi[0][2] - m.Uy[0][0]*m.psi[0][0]);// /dy
        m.divJs[0][0] = .5f*(Jsxf.imag() + p2*Jsyf.imag())/kappa;// = m.divJs(-Lx, -Ly)*dx^2
        /// divJs(x=+Lx, y=-Ly) = ((Jsx[Nx-1][0]-Jsx[Nx-2][0])/dx + (Jsy[Nx-1][1]-Jsy[Nx-1][0])/dy =
        ///                     = -Jsx[Nx-2][0]/dx + Jsy[Nx-1][1]/dy
        Jsxb = conj(m.Ux[Nx-2][0]*m.psi[Nx-2][0])*(m.Ux[Nx-1][0]*m.psi[Nx-1][0] - m.Ux[Nx-3][0]*m.psi[Nx-3][0]);// /dx
        Jsyf = conj(m.Uy[Nx-1][1]*m.psi[Nx-1][1])*(m.Uy[Nx-1][2]*m.psi[Nx-1][2] - m.Uy[Nx-1][0]*m.psi[Nx-1][0]);// /dy
        m.divJs[Nx-1][0] = .5f*(-Jsxb.imag() + p2*Jsyf.imag())/kappa;// = m.divJs(+Lx, -Ly)*dx^2
        /// divJs(x=+Lx, y=+Ly) = ((Jsx[Nx-1][Ny-1]-Jsx[Nx-2][Ny-1])/dx + (Jsy[Nx-1][Ny-1]-Jsy[Nx-1][Ny-2])/dy =
        ///                     = -Jsx[Nx-2][Ny-1]/dx - Jsy[Nx-1][Ny-2]/dy
        Jsxb = conj(m.Ux[Nx-2][Ny-1]*m.psi[Nx-2][Ny-1])*(m.Ux[Nx-1][Ny-1]*m.psi[Nx-1][Ny-1] - m.Ux[Nx-3][Ny-1]*m.psi[Nx-3][Ny-1]);// /dx
        Jsyb = conj(m.Uy[Nx-1][Ny-2]*m.psi[Nx-1][Ny-2])*(m.Uy[Nx-1][Ny-1]*m.psi[Nx-1][Ny-1] - m.Uy[Nx-1][Ny-3]*m.psi[Nx-1][Ny-3]);// /dy
        m.divJs[Nx-1][Ny-1] = .5f*(-Jsxb.imag() - p2*Jsyb.imag())/kappa;// = m.divJs(+Lx, +Ly)*dx^2
        /// divJs(x=-Lx, y=+Ly) = ((Jsx[1][Ny-1]-Jsx[0][Ny-1])/dx + (Jsy[0][Ny-1]-Jsy[0][Ny-2]/dy =
        ///                     = Jsx[1][Ny-1]/dx - Jsy[0][Ny-2]/dy
        Jsxf = conj(m.Ux[1][Ny-1]*m.psi[1][Ny-1])*(m.Ux[2][Ny-1]*m.psi[2][Ny-1] - m.Ux[0][Ny-1]*m.psi[0][Ny-1]);// /dx
        Jsyb = conj(m.Uy[0][Ny-2]*m.psi[0][Ny-2])*(m.Uy[0][Ny-1]*m.psi[0][Ny-1] - m.Uy[0][Ny-3]*m.psi[0][Ny-3]);// /dy
        m.divJs[0][Ny-1] = .5f*(Jsxf.imag() - p2*Jsyb.imag())/kappa;// = m.divJs(-Lx, +Ly)*dx^2
    }
    /// интерполяция плоскостная
//    CPoint p[3], res;
//    p[0].x = -.5f*Lx;    p[0].y = -.5f*Ly+dy;   p[0].z = m.divJs[0][1];
//    p[1].x = -.5f*Lx+dx; p[1].y = -.5f*Ly;      p[1].z = m.divJs[1][0];
//    p[2].x = -.5f*Lx+dx; p[2].y = -.5f*Ly+dy;   p[2].z = m.divJs[1][1];
//    getSolSLAE(p, res);
//    m.divJs[0][0] = res.z;
//    p[0].x = -.5f*Lx;    p[0].y = .5f*Ly-dy;    p[0].z = m.divJs[0][Ny-2];
//    p[1].x = -.5f*Lx+dx; p[1].y = .5f*Ly;       p[1].z = m.divJs[1][Ny-1];
//    p[2].x = -.5f*Lx+dx; p[2].y = .5f*Ly-dy;    p[2].z = m.divJs[1][Ny-2];
//    getSolSLAE(p, res);
//    m.divJs[0][Ny-1] = res.z;
//    p[0].x = .5f*Lx-dx;  p[0].y = -.5f*Ly;      p[0].z = m.divJs[Nx-2][0];
//    p[1].x = .5f*Lx;     p[1].y = -.5f*Ly+dy;   p[1].z = m.divJs[Nx-1][1];
//    p[2].x = .5f*Lx-dx;  p[2].y = -.5f*Ly+dy;   p[2].z = m.divJs[Nx-2][1];
//    getSolSLAE(p, res);
//    m.divJs[Nx-1][0] = res.z;
//    p[0].x = .5f*Lx;    p[0].y = .5f*Ly-dy;   p[0].z = m.divJs[Nx-1][Ny-2];
//    p[1].x = .5f*Lx+dx; p[1].y = .5f*Ly;      p[1].z = m.divJs[Nx-2][Ny-1];
//    p[2].x = .5f*Lx+dx; p[2].y = .5f*Ly+dy;   p[2].z = m.divJs[Nx-2][Ny-2];
//    getSolSLAE(p, res);
//    m.divJs[Nx-1][Ny-1] = res.z;
    /// периодический вариант
//    complex<T> dJsdx, dJsdy;
//    /// нижний левый
//    dJsdx  = conj(m.Ux[0][0]*m.psi[0][0])*
//            (m.Ux[1][0]*m.psi[1][0] + m.Ux[Nx-1][0]*m.psi[Nx-1][0]);
//    dJsdy = conj(m.Uy[0][0]*m.psi[0][0])*
//            (m.Uy[0][1]*m.psi[0][1] + m.Uy[0][Ny-1]*m.psi[0][Ny-1]);
//    m.divJs[0][0] = (dJsdx.imag() + p2*dJsdy.imag())/kappa;
//    /// верхний левый
//    dJsdx = conj(m.Ux[0][Ny-1]*m.psi[0][Ny-1])*
//            (m.Ux[1][Ny-1]*m.psi[1][Ny-1] + m.Ux[Nx-1][Ny-1]*m.psi[Nx-1][Ny-1]);
//    dJsdy = conj(m.Uy[0][Ny-1]*m.psi[0][Ny-1])*
//            (m.Uy[0][0]*m.psi[0][0] + m.Uy[0][Ny-2]*m.psi[0][Ny-2]);
//    m.divJs[0][Ny-1] = (dJsdx.imag() + p2*dJsdy.imag())/kappa;
//    /// нижний правый
//    dJsdx = conj(m.Ux[Nx-1][0]*m.psi[Nx-1][0])*
//            (m.Ux[0][0]*m.psi[0][0] + m.Ux[Nx-2][0]*m.psi[Nx-2][0]);
//    dJsdy = conj(m.Uy[Nx-1][0]*m.psi[Nx-1][0])*
//            (m.Uy[Nx-1][1]*m.psi[Nx-1][1] + m.Uy[Nx-1][Ny-1]*m.psi[Nx-1][Ny-1]);
//    m.divJs[Nx-1][0] = (dJsdx.imag() + p2*dJsdy.imag())/kappa;
//    /// верхний правый
//    dJsdx = conj(m.Ux[Nx-1][Ny-1]*m.psi[Nx-1][Ny-1])*
//            (m.Ux[0][Ny-1]*m.psi[0][Ny-1] + m.Ux[Nx-2][Ny-1]*m.psi[Nx-2][Ny-1]);
//    dJsdy = conj(m.Uy[Nx-1][Ny-1]*m.psi[Nx-1][Ny-1])*
//            (m.Uy[Nx-1][0]*m.psi[Nx-1][0] + m.Uy[Nx-1][Ny-2]*m.psi[Nx-1][Ny-2]);
//    m.divJs[Nx-1][Ny-1] = (dJsdx.imag() + p2*dJsdy.imag())/kappa;
}
///
/// однопоточный вариант вычислений div{Js}
void CCalc::get_divJs()
{
    complex<T> dJsdx, dJsdy;
    for (int k = 1; k < Ny-1; k++)
        for (int n = 1; n < Nx-1; n++)
        {
            dJsdx = conj(m.Ux[n][k])*conj(m.psi[n][k])*
                    (m.Ux[n+1][k]*m.psi[n+1][k] + m.Ux[n-1][k]*m.psi[n-1][k]);
            dJsdy = conj(m.Uy[n][k])*conj(m.psi[n][k])*
                    (m.Uy[n][k+1]*m.psi[n][k+1] + m.Uy[n][k-1]*m.psi[n][k-1]);
            m.divJs[n][k] = (dJsdx.imag() + p2*dJsdy.imag())/kappa;
        }
    for (int n = 1; n < Nx-1; n++)
    {
        /// y = -.5*Ly:
        dJsdx = conj(m.Ux[n][0])*conj(m.psi[n][0])*
                (m.Ux[n+1][0]*m.psi[n+1][0] + m.Ux[n-1][0]*m.psi[n-1][0]);
        dJsdy = conj(m.Uy[n][0])*conj(m.psi[n][0])*
            (-m.Uy[n][3]*m.psi[n][3] + 4.f*m.Uy[n][2]*m.psi[n][2]- 5.f*m.Uy[n][1]*m.psi[n][1]);
        m.divJs[n][0] = (dJsdx.imag() + p2*dJsdy.imag())/kappa;
        /// y = +.5*Ly:
        dJsdx = conj(m.Ux[n][Ny-1])*conj(m.psi[n][Ny-1])*
                (m.Ux[n+1][Ny-1]*m.psi[n+1][Ny-1] + m.Ux[n-1][Ny-1]*m.psi[n-1][Ny-1]);
        dJsdy = conj(m.Uy[n][Ny-1])*conj(m.psi[n][Ny-1])*
            (-m.Uy[n][Ny-4]*m.psi[n][Ny-4] + 4.f*m.Uy[n][Ny-3]*m.psi[n][Ny-3]- 5.f*m.Uy[n][Ny-2]*m.psi[n][Ny-2]);
        m.divJs[n][Ny-1] = (dJsdx.imag() + p2*dJsdy.imag())/kappa;
    }
    for (int k = 1; k < Ny-1; k++)
    {
        /// x = -.5*Lx:
        dJsdx = conj(m.Ux[0][k])*conj(m.psi[0][k])*
            (-m.Ux[3][k]*m.psi[3][k] + 4.f*m.Ux[2][k]*m.psi[2][k]- 5.f*m.Ux[1][k]*m.psi[1][k]);
        dJsdy = conj(m.Uy[0][k])*conj(m.psi[0][k])*
                (m.Uy[0][k+1]*m.psi[0][k+1] + m.Uy[0][k-1]*m.psi[0][k-1]);
        m.divJs[0][k] = (dJsdx.imag() + p2*dJsdy.imag())/kappa;
        /// x = +.5*Lx:
        dJsdx = conj(m.Ux[Nx-1][k])*conj(m.psi[Nx-1][k])*
            (-m.Ux[Nx-4][k]*m.psi[Nx-4][k] + 4.f*m.Ux[Nx-3][k]*m.psi[Nx-3][k]- 5.f*m.Ux[Nx-2][k]*m.psi[Nx-2][k]);
        dJsdy = conj(m.Uy[Nx-1][k])*conj(m.psi[Nx-1][k])*
                (m.Uy[Nx-1][k+1]*m.psi[Nx-1][k+1] + m.Uy[Nx-1][k-1]*m.psi[Nx-1][k-1]);
        m.divJs[0][k] = (dJsdx.imag() + p2*dJsdy.imag())/kappa;
    }
    /// г.у. для углов - арифмет. среднее двух ближайших соседей
    m.divJs[0][0] = .5f*(m.divJs[0][1] + m.divJs[1][0]);
    m.divJs[0][Ny-1] = .5f*(m.divJs[0][Ny-2] + m.divJs[1][Ny-1]);
    m.divJs[Nx-1][0] = .5f*(m.divJs[Nx-2][0] + m.divJs[Nx-1][1]);
    m.divJs[Nx-1][Ny-1] = .5f*(m.divJs[Nx-1][Ny-2] + m.divJs[Nx-2][Ny-1]);
}

void CCalc::get_parallel_FdivJs()
{
    static QThreadPool* ThreadPool = QThreadPool::globalInstance();
    ThreadPool->setMaxThreadCount(MaxThreadCount);
    СTask3::Counter = N;
    for (int n = 0; n < N;)
    {
        if (ThreadPool->activeThreadCount() < ThreadPool->maxThreadCount())
        {
            /// каждый поток вычисляет Фурье-коэф-ты дивергенции сверхпровод. тока
            /// для всех x-координат n-ой моды: FdivJs[0..Nx-1][n]
            СTask3* task = new СTask3(n++);
            ThreadPool->start(task);
        }
    }
    /// ожидание завершения
    /// ...
}

void CCalc::get_FdivJs()
{
    for (int n = 0; n < N; n++)
        for (int i = 0; i < Nx; i++)
        {
            m.FdivJs[i][n] = .0f;
            for (int j = 1; j < Ny; j++)
                m.FdivJs[i][n] += (m.divJs[i][j]*m.Cos[n][j] + m.divJs[i][j-1]*m.Cos[n][j-1]);
            m.FdivJs[i][n] /= (Ny-1);
        }
}

void CCalc::get_parallel_Fphi()
{
    static QThreadPool* ThreadPool = QThreadPool::globalInstance();
    ThreadPool->setMaxThreadCount(MaxThreadCount);
    СTask4::Counter = N;
    for (int n = 0; n < N;)
    {
        if (ThreadPool->activeThreadCount() < ThreadPool->maxThreadCount())
        {
            /// каждый поток вычисляет Фурье-коэф-ты потенциала
            /// для всех x-координат n-ой моды: Fphi[0..Nx-1][n]
            СTask4* task = new СTask4(n++);
            ThreadPool->start(task);
        }
    }
    /// ожидание завершения
    /// ...
}
///
/// \brief вычисляем Фурье-коэффициенты потенциала
/// \return
///
void CCalc::get_Fphi()
{
    static const float c1 = 9.0/8.0,  c2 = 3.0/8.0;
    static const float c3 = 1.0/24.0, c4 = 11.0/12.0;
    static const float c5 = 1.0/3.0,  c6 = 5.0/24.0;
    T f[Nx];
    /// Фурье-коэффициент для нулевой моды  (ky[n=0] = 0)
    /// решаем f'(x,ky[0]) = div{Js}(x,ky[0])*dx^2 = D(x), где f(x)=phi'(x,ky[0])
    f[0] = m.J/sigma; f[Nx-1] =-m.J/sigma;
    /// 1. учитываем оба граничных условия
    for (int i = 2; i < Nx-1; i=i+2)
    {
        f[i] = f[i-2] + 2*m.FdivJs[i-1][0]/dx;// + O(dx^2)
        f[Nx-1-i] = f[Nx+1-i] + 2*m.FdivJs[Nx-i][0]/dx;// + O(dx^2)
    }
    /// 2. учитываем левое граничное условие
//        f[1] = f[0] + (c1*m->FdivJs[1][0] + c2*m->FdivJs[0][0])*dx;// + O(dx^2)
//        for (int i = 2; i < Nx-1; i++)
//            f[i] = f[i-1] + (c3*m->FdivJs[i+1][0] + c4*m->FdivJs[i][0] + c3*m->FdivJs[i-1][0])/dx;// + O(dx^2)
//        f[Nx-1] = f[Nx-2] + (c5*m->FdivJs[Nx-1][0] + c6*m->FdivJs[Nx-2][0] - c3*m->FdivJs[Nx-3][0])/dx;// + O(dx^2)
    /// решаем phi'(x,ky[0]) = f(x)
    m.Fphi[0][0] = .0f;
    m.Fphi[1][0] = m.Fphi[0][0] + (c1*f[1] + c2*f[0])*dx;// + O(dx^2)
    for (int i = 2; i < Nx-1; i++)
        m.Fphi[i][0] = m.Fphi[i-1][0] + (c3*f[i+1] + c4*f[i] + c3*f[i-1])*dx;// + O(dx^2)
    m.Fphi[Nx-1][0] = m.Fphi[Nx-2][0] + (c5*f[Nx-1] + c6*f[Nx-2] - c3*f[Nx-3])*dx;// + O(dx^2)
    /// Фурье-коэфф-ты для остальных мод: ky[n] > 0 -> решение СЛАУ: A*Fphi = FdivJs методом прогонки
    /// Fphi, FdivJs - вектора Фурье-коэфф-тов потенциала и дивергенции сверхпр. тока
    /// A - тридиагональная матрица; a - главная диагональ; b(=1) и c(=1) - над и поддиагонали соот-но
    T D[Nx], a[Nx], b[Nx-1], a_const;
    for (int n = 1; n < N; n++)
    {
        a_const = -(2.0f + m.ky[n]*m.ky[n]*dx2);
        for (int i = 0; i < Nx; i++)
        {
            D[i] = m.FdivJs[i][n]*dx2;
            a[i] = a_const;
            if (i < Nx-1)
                b[i] = 1.f;
        }
        a[0] += 1.0f;   a[Nx-1] += 1.0f;
        /// первый прогон - исключение нижней поддиагонали с учётом, что  c[i] = b[i] = 1
        /// и дополнено делением текущей строки на a[i] для устранения больших значений
        for (int i = 1; i < Nx; i++)
        {                                       /// исходные формулы:
            a[i] = a[i-1] - 1.f/a[i];           /// a[i] = a[i-1]*a[i] - c[i-1]*b[i-1]
            if (i < Nx-1)
                b[i] = a[i-1]/a[i];             /// b[i] = a[i-1]*b[i]
            D[i] = (a[i-1]*D[i] - D[i-1])/a[i]; /// D[i] = a[i-1]*D[i] - c[i-1]*D[i-1]
            a[i] = 1.f;
        }
        /// второй прогон - вычисление корней СЛАУ с учётом, что a[i] = 1
        m.Fphi[Nx-1][n] = D[Nx-1];              /// sol[Nx-1] = D[Nx-1] / a[Nx-1];
        for (int i = Nx-2; i > -1; i--)
            m.Fphi[i][n] = D[i] - b[i]*m.Fphi[i+1][n];/// sol[i] = (D[i] - b[i]*sol[i+1]) / a[i]
    }
}

void CCalc::get_parallel_Potential()
{
    static QThreadPool* ThreadPool = QThreadPool::globalInstance();
    ThreadPool->setMaxThreadCount(MaxThreadCount);
    СTask5::Counter = N;
    for (int n = 0; n < N;)
    {
        if (ThreadPool->activeThreadCount() < ThreadPool->maxThreadCount())
        {
            /// каждый поток добавляет вклад n-ой моды во все точки phi[0..Nx-1][0..Ny-1]
            СTask5* task = new СTask5(n++);
            ThreadPool->start(task);
        }
    }
    /// ожидание завершения
    /// ...
}

void CCalc::get_parallel_Potential2()
{
//    static QThreadPool* ThreadPool = QThreadPool::globalInstance();
//    ThreadPool->setMaxThreadCount(MaxThreadCount);
//    СTask6::Counter = N;
//    for (int n = 0; n < N;)
//    {
//        if (ThreadPool->activeThreadCount() < ThreadPool->maxThreadCount())
//        {
            /// каждый поток добавляет вклад n-ой моды во все точки phi[0..Nx-1][0..Ny-1]
//            СTask6* task = new СTask6(n++);
//            ThreadPool->start(task);
//        }
//    }
//    static T pphi[Nx][Ny]={0.f};
}

void CCalc::get_Potential()
{
    for (int n = 0; n < N; n++)
        for (int j = 0; j < Ny; j++)
            for (int i = 0; i < Nx; i++)
                m.phi[i][j] = (n > 0) ? m.phi[i][j] + m.Fphi[i][n]*m.Cos[n][j] : m.Fphi[i][0];
}
///
/// ниже функции для тестирования Фурье-метода применительно к уравнению Пуассона
///
/// d2U/dx^2 + d2U/dy^2 = V(x,y)
/// dU/dy|{y=±.5*Ly} = 0;    => с.ф.: cos(k[n]*(y+.5*Ly)); k[n] = n*Pi/Ly
/// dU/dx|{x=±.5*Lx} = ∓J/sigma;
/// Подобрать правильные U & V функции для тестов !!!
T CCalc::U(float x, float y)
{
    return (m.J/Lx*x*x*x/3 + 0.0) + y*(y*y/3 - Ly*Ly/4);
}
T CCalc::V(float x, float y)
{
    return  2.f*m.J*x/Lx + 2.f*y;
}

T CCalc::U2(float x, float y)
{
    float res = .0f;
    int i = round((x + .5*Lx)/dx);
    for (int n = 0; n < N; n++)
    {
        if (m.Fphi[i][n] == .0f)
            break;
        res += m.Fphi[i][n]*((n > 0) ? cos(m.ky[n]*(y - .5f*Ly)) : .5f);
    }

    return res;
}
T CCalc::V2(float x, float y)
{
    int i = round((x + .5*Lx)/dx);
    T res;
    if (0 < i && i < Nx-1)
        res = (m.Fphi[i+1][0] - 2*m.Fphi[i][0] + m.Fphi[i-1][0])/dx2;
    else
        if (i == 0)
            res = (-m.Fphi[3][0] + 4*m.Fphi[2][0] - 5*m.Fphi[1][0] + 2*m.Fphi[0][0])/dx2;
        else// i == Nx-1
            res = (-m.Fphi[Nx-4][0] + 4*m.Fphi[Nx-3][0] - 5*m.Fphi[Nx-2][0] + 2*m.Fphi[Nx-1][0])/dx2;
    for (int n = 1; n < N; n++)
    {
        if (m.Fphi[i][n] == .0f)
            break;
        /// V(x,y) += d^2U/dy^2
        res += -m.ky[n]*m.ky[n]*m.Fphi[i][n]
                *cos(m.ky[n]*(y - .5f*Ly));
        /// V(x,y) += d^2U/dx^2
        if (0 < i && i < Nx-1)
            res += (m.Fphi[i+1][n] - 2*m.Fphi[i][n] + m.Fphi[i-1][n])/dx2
                    *cos(m.ky[n]*(y - .5f*Ly));
        else
            if (i == 0)
                res += (-m.Fphi[3][n] + 4*m.Fphi[2][n] - 5*m.Fphi[1][n] + 2*m.Fphi[0][n])/dx2
                        *cos(m.ky[n]*(y - .5f*Ly));
            else// i == Nx-1
                res += (-m.Fphi[Nx-4][n] + 4*m.Fphi[Nx-3][n] - 5*m.Fphi[Nx-2][n] + 2*m.Fphi[Nx-1][n])/dx2
                        *cos(m.ky[n]*(y - .5f*Ly));
    }

    return res;
}
///
/// \brief тест метода Фурье для уравнения Пуассона
///
void CCalc::getNumerSol(bool key)
{
    if (key)
    {
        /// многопоточный вариант вычислений
        /// 2. вычисление div{Js} (правой части уравнения Пуассона): divJs[i][j]
        for (int i = 0; i < Nx; i++)
            for (int j = 0; j < Ny; j++)
                m.divJs[i][j] = V(m.x[i], m.y[j])*dx2;
        m.J = .0f;// sigma*dU/dx_{x=±.5*Lx}
        m.J = m.J*Lx*sigma;
        /// 3. вычисление Фурье-коэффициентов div{Js} x-координат методом трапеций
        get_FdivJs();
        print_matrix("Fdiv{Js}", m.FdivJs, 5, 5, N);
        /// 4. решение уравнения Пуассона для Фурье-образа потенциала методом прогонки
        get_Fphi();
        print_matrix("Fphi", m.Fphi, 5, 5, N);
        /// 5. восстановление потенциала из его Фурье-образа
        get_Potential();
        print_matrix("phi", m.phi, 5, 5, Ny);
        ///
        emit dataReady();
        emit AnalytSolReady(false);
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
///
/// \brief аналитическое решение уравнения Пуассона
///
void CCalc::getAnalytSol(bool key)
{
    if (key)
    {
        /// генерируем спектр потенциала для U2 & V2
//        for (int i = 0; i < Nx; i++)
//            for (int n = 0; n < N; n++)
////                m.Fphi[i][n] = (n < N) ? 1.f/fabs(((fabs(m.x[i]) < 1e-8) ? 1.f : m.x[i])) : .0f;
//                m.Fphi[i][n] = (n < 5) ? 5.f - 1.f*n : .0f;
        /// аналитическое решение
        for (int i = 0; i < Nx; i++)
            for (int j = 0; j < Ny; j++)
                m.phi[i][j] = U(m.x[i], m.y[j]);
        emit dataReady();
        emit NumerSolReady(false);
    }
}
///
/// \brief getSolSLAE
/// \param p
/// \param res
///
void getSolSLAE(CPoint p[3], CPoint& res)
{
    float d = p[0].x*(p[2].y-p[1].y)-p[1].x*p[2].y+p[1].y*p[2].x+p[0].y*(p[1].x-p[2].x);
    float A =-(p[0].y*(p[2].z-p[1].z)-p[1].y*p[2].z+p[1].z*p[2].y+p[0].z*(p[1].y-p[2].y))/d;
    float B = (p[0].x*(p[2].z-p[1].z)-p[1].x*p[2].z+p[1].z*p[2].x+p[0].z*(p[1].x-p[2].x))/d;
    float C = (p[0].x*(p[1].z*p[2].y-p[1].y*p[2].z)+p[0].y*(p[1].x*p[2].z-p[1].z*p[2].x)+p[0].z*(p[1].y*p[2].x-p[1].x*p[2].y))/d;

    res.z = C + A*res.x + B*res.y;
}
///
/// \brief get_pinning_dist
/// \param x
/// \param y
/// \return
///
float get_pinning_dist(float x, float y)
{
    float result = 1.f;
    float Dx = Lx/(modulation[0]+1);
    float Dy = Ly/(modulation[1]+1);
    float Xj, Yi;
    float wx = 0.05, wy = 0.05;
//    for (int i = 0; i < modulation[1]; i++)
//    {
//        Yi = (i == 0) ? 0.0 : Yi + Dy;
//        float arg1 = (fabs(y - Yi) - .5f)/wy;
//        result *= tanh(arg1);
//    }
    for (int j = 0; j < modulation[0]; j++)
    {
        Xj = (j == 0) ? 0.0 : Xj + Dx;
        float arg2 = (fabs(x - Xj) - 1.5*Dx)/wx;
        result *= tanh(arg2);
    }
    return result;
}
