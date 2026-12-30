#pragma once

#include <QObject>
#include <QProcess>
#include <QString>
#include <QStringList>

#include <memory>

class QTemporaryDir;

namespace movix::ai {

// Base de los motores que crean audio con un programa aparte (música, efectos de sonido): lo arrancan,
// siguen su avance, explican los fallos y guardan lo creado. Un encargo cada vez.
class ToolEngine : public QObject {
    Q_OBJECT
public:
    ~ToolEngine() override;

    bool busy() const { return m_process != nullptr; }
    void cancel(); // sin señal

signals:
    void progress(double value);
    void finished(const QStringList& files);
    void failed(const QString& message);

protected:
    ToolEngine(const QString& program, const QString& prefix, QObject* parent);

    QTemporaryDir& prepare(const QString& folder); // carpeta de trabajo nueva
    // `ready` = false si no se pudo preparar el encargo: termina con failed().
    void start(const QStringList& arguments, const QProcessEnvironment& environment, bool ready);

    virtual double read(const QString& line) = 0;                           // avance (0..1) según la salida
    virtual QStringList results(const QTemporaryDir& work) const = 0;       // archivos creados, en orden
    virtual bool save(const QString& from, const QString& to) const;        // por defecto, mover
    virtual QString message(bool started, bool noMemory) const = 0;

private:
    void onOutput();
    void onEnded(bool ok);
    void clear();

    QString m_program; // junto a la aplicación, sin extensión
    QString m_prefix;  // de los archivos que se guardan
    QProcess* m_process = nullptr;
    std::unique_ptr<QTemporaryDir> m_work;
    QString m_folder;
    QString m_log; // final de la salida, para explicar un fallo
    QByteArray m_line;
};

} // namespace movix::ai
