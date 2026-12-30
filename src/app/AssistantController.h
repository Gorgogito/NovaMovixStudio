#pragma once

#include "AiController.h"
#include "ProjectController.h"
#include "ai/ChatServer.h"

#include <QObject>
#include <QPointer>
#include <QtQml/qqmlregistration.h>

#include <memory>

// Asistente: una orden escrita se convierte, con un modelo de Ollama de este equipo, en un programa que
// usa las funciones de src/app/asistente. El programa se ejecuta sobre una copia del proyecto; lo que
// hizo se enseña en palabras y solo se aplica si el usuario lo acepta (un paso de deshacer).
class AssistantController : public QObject {
    Q_OBJECT
    QML_ELEMENT
    Q_PROPERTY(ProjectController* project READ project WRITE setProject NOTIFY projectChanged)
    Q_PROPERTY(AiController* ai READ ai WRITE setAi NOTIFY aiChanged)
    // "checking", "ready" u "off" (y entonces, por qué).
    Q_PROPERTY(QString serverState READ serverState NOTIFY serverChanged)
    Q_PROPERTY(QString serverMessage READ serverMessage NOTIFY serverChanged)
    Q_PROPERTY(QStringList models READ models NOTIFY serverChanged)
    Q_PROPERTY(QString model READ model WRITE setModel NOTIFY modelChanged)
    Q_PROPERTY(bool busy READ busy NOTIFY changed)
    Q_PROPERTY(QString order READ order NOTIFY changed)       // la última orden
    Q_PROPERTY(QStringList steps READ steps NOTIFY changed)   // lo que cambiará
    Q_PROPERTY(QStringList reply READ reply NOTIFY changed)   // lo que contesta
    Q_PROPERTY(QString error READ error NOTIFY changed)
    Q_PROPERTY(bool canApply READ canApply NOTIFY changed)
    Q_PROPERTY(bool applied READ applied NOTIFY changed)
    Q_PROPERTY(QString code READ code NOTIFY changed)

public:
    explicit AssistantController(QObject* parent = nullptr);

    ProjectController* project() const { return m_project; }
    void setProject(ProjectController* project);
    AiController* ai() const { return m_ai; }
    void setAi(AiController* ai);
    QString serverState() const { return m_serverState; }
    QString serverMessage() const { return m_serverMessage; }
    QStringList models() const { return m_models; }
    QString model() const { return m_model; }
    void setModel(const QString& model);
    bool busy() const { return m_busy; }
    QString order() const { return m_order; }
    QStringList steps() const;
    QStringList reply() const { return m_reply; }
    QString error() const { return m_error; }
    bool canApply() const { return !m_busy && !m_applied && (m_proposal || !m_after.isEmpty()); }
    bool applied() const { return m_applied; }
    QString code() const { return m_code; }

    Q_INVOKABLE void checkServer();
    Q_INVOKABLE void ask(const QString& order);
    Q_INVOKABLE void cancel();
    // Aplica lo propuesto y lanza después las tareas de IA que incluya. Si el proyecto cambió desde que
    // se pidió, no aplica nada.
    Q_INVOKABLE bool apply();
    Q_INVOKABLE void discard();

    // Para las pruebas.
    void setAddress(const QUrl& url) { m_chat.setAddress(url); }
    const movix::core::Project* proposal() const { return m_proposal.get(); }
    QStringList after() const { return m_after; }

signals:
    void projectChanged();
    void aiChanged();
    void serverChanged();
    void modelChanged();
    void changed();
    void subtitlesRequested(); // la orden pidió subtítulos: se abre su diálogo

private:
    void onAnswer(const QString& text);
    void finish(const QString& error);
    void clearResult();

    QPointer<ProjectController> m_project;
    QPointer<AiController> m_ai;
    movix::ai::ChatServer m_chat;
    QString m_serverState = QStringLiteral("checking");
    QString m_serverMessage;
    QStringList m_models;
    QString m_model;

    bool m_busy = false;
    int m_repairs = 0;
    QString m_order;
    QList<movix::ai::ChatMessage> m_messages; // la conversación en curso
    QList<movix::ai::ChatMessage> m_past;     // las últimas órdenes y sus programas («ahora más grande»)
    std::shared_ptr<const movix::core::Project> m_base; // el proyecto con el que se preguntó
    movix::core::FramePos m_playhead = 0;
    std::vector<movix::core::Id> m_selection;
    std::unique_ptr<movix::core::Project> m_proposal;
    QStringList m_steps, m_reply, m_after;
    QString m_code, m_error;
    bool m_applied = false;
};
