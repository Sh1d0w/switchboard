#pragma once

#include <QJSValue>
#include <QNetworkAccessManager>
#include <QHash>
#include <QObject>
#include <QPointer>
#include <QSet>
#include <QSysInfo>
#include <QTimer>
#include <QUrl>
#include <QVariantList>
#include <QVariantMap>
#include <functional>

#include "chatmodel.h"
#include "threadmodel.h"

class QNetworkReply;
class QJSEngine;

// The app's connection to switchboardd: REST for commands, one SSE stream (all projects)
// for live events. Holds the state the window shows; QML only lays it out.
class Backend : public QObject {
    Q_OBJECT
    Q_PROPERTY(bool connected READ connected NOTIFY connectedChanged)
    Q_PROPERTY(QString error READ error NOTIFY errorChanged)
    Q_PROPERTY(QVariantList projects READ projects NOTIFY projectsChanged)
    Q_PROPERTY(QString projectId READ projectId NOTIFY projectChanged)
    Q_PROPERTY(QVariantMap project READ project NOTIFY projectChanged)
    Q_PROPERTY(QVariantList threads READ threads NOTIFY threadsChanged)
    Q_PROPERTY(ThreadModel *threadModel READ threadModel CONSTANT)
    Q_PROPERTY(QString threadId READ threadId NOTIFY threadSelected)
    Q_PROPERTY(QVariantMap thread READ thread NOTIFY threadChanged)
    Q_PROPERTY(QVariantList todos READ todos NOTIFY todosChanged)
    Q_PROPERTY(QVariantMap stats READ stats NOTIFY statsChanged) // the open chat's context and speed
    Q_PROPERTY(QVariantList models READ models NOTIFY modelsChanged)
    Q_PROPERTY(QVariantList machines READ machines NOTIFY machinesChanged)
    Q_PROPERTY(QVariantList providers READ providers NOTIFY modelsChanged)
    Q_PROPERTY(QVariantList inbox READ inbox NOTIFY inboxChanged)
    Q_PROPERTY(QVariantList artifacts READ artifacts NOTIFY artifactsChanged)
    Q_PROPERTY(QVariantMap artifact READ artifact NOTIFY artifactChanged)
    Q_PROPERTY(QString buildLog READ buildLog NOTIFY buildLogChanged)
    Q_PROPERTY(QVariantList connections READ connections NOTIFY connectionsChanged)
    // What the open chat's agent is doing right now ("Thinking", a tool title), for the indicator.
    Q_PROPERTY(QString activity READ activity NOTIFY activityChanged)
    // Why the project's main chat can't open (e.g. no default model), or empty.
    Q_PROPERTY(QString mainError READ mainError NOTIFY mainErrorChanged)
    Q_PROPERTY(ChatModel *chat READ chat CONSTANT)

public:
    explicit Backend(const QString &baseUrl, const QString &tokenFile, QObject *parent = nullptr);

    bool connected() const { return m_connected; }
    QString error() const { return m_error; }
    QVariantList projects() const { return m_projects; }
    QString projectId() const { return m_projectId; }
    QVariantMap project() const { return m_project; }
    QVariantList threads() const { return m_threadModel.rows(); }
    ThreadModel *threadModel() { return &m_threadModel; }
    QString threadId() const { return m_threadId; }
    QVariantMap thread() const { return m_threads.value(m_threadId).toMap(); }
    QVariantMap stats() const { return m_stats; }
    QVariantList todos() const { return m_todos; }
    QVariantList models() const { return m_models; }
    QVariantList machines() const { return m_machines; }
    QVariantList providers() const { return m_providers; }
    QVariantList inbox() const { return m_inbox; }
    QVariantList artifacts() const { return m_artifacts; }
    QVariantMap artifact() const { return m_artifact; }
    QString buildLog() const { return m_buildLog; }
    QVariantList connections() const { return m_connections; }
    QString activity() const { return m_activity; }
    QString mainError() const { return m_mainError; }
    ChatModel *chat() { return &m_chat; }
    QUrl origin() const { return QUrl(m_base); }

    // Where the app connects: this machine's daemon, or a server chosen in Settings.
    struct Server {
        QString url, tokenFile;
        bool remote = false;
    };
    static Server chosenServer();
    static Server localServer();
    Q_PROPERTY(QString serverUrl READ serverUrl CONSTANT)
    Q_PROPERTY(bool remoteServer READ remoteServer CONSTANT)
    // where the control plane runs has been chosen (first launch asks)
    Q_PROPERTY(bool setupDone READ setupDone NOTIFY setupDoneChanged)
    QString serverUrl() const { return m_base; }
    bool remoteServer() const { return chosenServer().remote; }
    static bool setupDone();
    // this computer's name, for its token on a server
    Q_INVOKABLE QString deviceName() const { return QSysInfo::machineHostName(); }
    // first launch: run the control plane here (the packaged switchboardd service)
    Q_INVOKABLE void runHere(const QJSValue &callback);
    // Checks the server and token, saves them and restarts the app on that server; the
    // callback gets an error message when the check fails.
    Q_INVOKABLE void connectTo(const QString &url, const QString &token, const QJSValue &callback);
    Q_INVOKABLE void useThisMachine(); // forget the chosen server, restart on the local one
    QByteArray token();
    void setEngine(QJSEngine *engine) { m_engine = engine; }

    Q_INVOKABLE void refresh();
    Q_INVOKABLE void loadConnections();
    // Opens the browser to create and install the Switchboard GitHub App.
    Q_INVOKABLE void connectGitHub();
    Q_INVOKABLE void reloadProject() { loadProject(); }
    Q_INVOKABLE void selectProject(const QString &id);
    Q_INVOKABLE void selectThread(const QString &id);
    // push/pr: permission given by this message ("push it", "open a PR").
    Q_INVOKABLE void sendMessage(const QString &text, bool push = false, bool pr = false);
    Q_INVOKABLE void openMain(); // the project's one chat (its orchestrator)
    Q_INVOKABLE void toggleProject(const QString &projectId);
    Q_INVOKABLE void toggleArchive(const QString &projectId);
    Q_INVOKABLE void setArchiveQuery(const QString &projectId, const QString &query);
    Q_INVOKABLE void archiveThread(const QString &threadId, bool archived);
    // for good, with everything they made (on the server and its machines)
    Q_INVOKABLE void deleteThread(const QString &threadId);
    Q_INVOKABLE void deleteProject(const QString &projectId);
    Q_INVOKABLE void stop(bool tree);
    Q_INVOKABLE void setModel(const QString &modelId);
    Q_INVOKABLE void answer(const QString &inboxId, const QString &text);
    Q_INVOKABLE void openArtifact(const QString &id, int version = 0);
    Q_INVOKABLE void closeArtifact();
    Q_INVOKABLE void saveArtifact(const QString &content, int baseVersion);
    Q_INVOKABLE QString blobUrl(const QString &sha) const;
    Q_INVOKABLE void openBlob(const QString &sha, const QString &name);
    // Downloads a blob to the local cache (token in a header) and calls back with its
    // file:// URL. Used for video, which Qt Multimedia fetches outside QML's network guard.
    Q_INVOKABLE void fetchBlob(const QString &sha, const QString &name, const QJSValue &callback);
    Q_INVOKABLE bool openLink(const QString &url);
    Q_INVOKABLE QString modelLabel(const QString &modelId) const;
    // the name of the machine a chat runs on ("" for this server's own)
    Q_INVOKABLE QString machineName(const QString &machineId) const;
    // "Chat title, project name" for lists that span projects
    Q_INVOKABLE QString chatLabel(const QString &threadId) const;
    // what the user has picked or typed on a question so far (kept while its card is rebuilt)
    Q_INVOKABLE QVariantMap askDraft(const QString &inboxId) const { return m_drafts.value(inboxId); }
    Q_INVOKABLE void setAskDraft(const QString &inboxId, const QVariantMap &draft) { m_drafts.insert(inboxId, draft); }
    Q_INVOKABLE void loadMachines();
    Q_INVOKABLE QVariantMap modelInfo(const QString &modelId) const;
    // Generic call for dialogs: callback(error, data).
    Q_INVOKABLE void request(const QString &method, const QString &path, const QVariant &body, const QJSValue &callback);

signals:
    void connectedChanged();
    void setupDoneChanged();
    void errorChanged();
    void projectsChanged();
    void projectChanged();
    void threadsChanged();
    void memoryChanged(); // the open project's memory was written
    void statsChanged();
    void threadSelected(); // a different chat was opened
    void threadChanged();  // the open chat's data changed (status, model)
    void todosChanged();
    void modelsChanged();
    void machinesChanged();
    void inboxChanged();
    void artifactsChanged();
    void artifactChanged();
    void artifactSaved(int version);
    void artifactSaveFailed(const QString &error, int latestVersion);
    void messageFailed(const QString &text, const QString &error);
    void buildLogChanged();
    void connectionsChanged();
    void activityChanged();
    void mainErrorChanged();
    void toast(const QString &message);

private:
    using Callback = std::function<void(const QString &error, const QVariant &data)>;
    void call(const QString &method, const QString &path, const QVariant &body, Callback cb = {});
    void setError(const QString &e);
    void setConnected(bool c);
    void openStream();
    void closeStream();
    void onStreamData();
    void handleEvent(const QVariantMap &ev);
    void loadThreads(std::function<void(bool ok)> done = {});
    void switchProject(const QString &id);
    void findMain(bool open);
    void startStream();
    QString mainOf(const QString &projectId) const;
    QString stateOf(const QVariantMap &thread, int attention) const;
    void scheduleTree();
    void rebuildTree();
    void loadThreadHistory(const QString &id, qint64 since, QVariantList acc, int gen);
    void loadModels();
    void waitForLocal(int tries, std::function<void(const QString &)> done);
    void pruneCache();
    void loadInbox();
    void loadArtifacts();
    void loadProject();
    bool readToken();
    void cacheBlob(const QString &sha, const QString &name, std::function<void(const QString &path)> done);

    QNetworkAccessManager m_net;
    QString m_base, m_tokenFile, m_token;
    bool m_connected = false;
    QString m_error;
    QVariantList m_projects;
    QString m_projectId;
    QVariantMap m_project;
    QVariantMap m_threads; // id -> thread map
    QHash<QString, QVariantMap> m_drafts; // inbox id -> a question's unsent answer
    ThreadModel m_threadModel;
    QTimer m_treeTimer;
    QString m_threadId;
    QVariantList m_todos, m_models, m_providers, m_inbox, m_artifacts, m_machines;
    bool m_machinesLoading = false, m_machinesAgain = false;
    QVariantMap m_stats;
    QVariantMap m_artifact;
    QVariantList m_connections;
    QString m_activity;
    QString m_mainError;
    QSet<QString> m_collapsed, m_archiveOpen; // sidebar state per project
    QHash<QString, QString> m_archiveQuery;
    bool m_streamStarting = false;
    void setActivity(const QString &a) { if (a != m_activity) { m_activity = a; emit activityChanged(); } }
    QString m_buildLog;
    QTimer m_buildLogTimer;
    ChatModel m_chat;
    bool m_historyLoading = false;
    QVariantList m_historyBuffer; // live events for the open chat while its history loads

    QPointer<QNetworkReply> m_stream;
    QByteArray m_streamBuf;
    qint64 m_lastEventId = 0;
    int m_streamGeneration = 0;
    QTimer m_reconnect;
    int m_historyGeneration = 0;
    QJSEngine *m_engine = nullptr;
};
