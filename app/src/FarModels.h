#pragma once

#include <QHash>
#include <QObject>
#include <QSet>
#include <QString>

#include "ctrleda/io/ModelFile.h"

class QNetworkAccessManager;

// Fetches 3D models of library packs one by one, when a part needs them (ctrleda::io::FarModel): the program goes on
// without the model and hears arrived() when it is here.
class FarModels : public QObject {
    Q_OBJECT
public:
    static FarModels& instance();
    // Lets the model files ask for their models here. Called once at the start.
    static void serve();
    int busy() const { return static_cast<int>(m_coming.size()); }

signals:
    void arrived();                       // some models came; several at once are said once
    void failed(const QString& reason);

private:
    explicit FarModels(QObject* parent);
    void fetch(const ctrleda::io::FarModel& model, int tries = 0);

    QNetworkAccessManager* m_net;
    QSet<QString> m_coming;               // by the file they will be
    QHash<QString, qint64> m_failed;      // when it may be asked for again after it went wrong
    bool m_telling = false;
};
