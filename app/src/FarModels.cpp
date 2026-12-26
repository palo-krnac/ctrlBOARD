#include "FarModels.h"

#include <QCoreApplication>
#include <QDateTime>
#include <QNetworkAccessManager>
#include <QNetworkProxyFactory>
#include <QNetworkReply>
#include <QNetworkRequest>
#include <QSaveFile>
#include <QTimer>
#include <QUrl>

FarModels& FarModels::instance() {
    static auto* one = new FarModels(QCoreApplication::instance());
    return *one;
}

FarModels::FarModels(QObject* parent) : QObject(parent), m_net(new QNetworkAccessManager(this)) {
    QNetworkProxyFactory::setUseSystemConfiguration(true);
}

void FarModels::serve() {
    FarModels* here = &instance();
    // A model may be asked for from another thread; fetching belongs to the one of the window.
    ctrleda::io::ModelFile::wanted = [here](const ctrleda::io::FarModel& model) {
        QMetaObject::invokeMethod(here, [here, model] { here->fetch(model); }, Qt::QueuedConnection);
    };
}

void FarModels::fetch(const ctrleda::io::FarModel& model, int tries) {
    const QString path = QString::fromStdString(model.path);
    const qint64 now = QDateTime::currentMSecsSinceEpoch();
    if (m_coming.contains(path) || (m_failed.contains(path) && now < m_failed.value(path))) return;
    const QUrl url(QString::fromStdString(model.url));
    if (url.scheme() != QLatin1String("https") && !(url.scheme() == QLatin1String("http") && url.host() == QLatin1String("127.0.0.1"))) return;
    m_coming.insert(path);
    QNetworkRequest request(url);
    request.setTransferTimeout(60000);
    request.setRawHeader("Range", QStringLiteral("bytes=%1-%2").arg(model.offset).arg(model.offset + model.size - 1).toLatin1());
    request.setRawHeader("Accept-Encoding", "identity");   // a range of the file itself, not of something packed
    QNetworkReply* reply = m_net->get(request);
    // A server that knows no ranges would send the whole file.
    connect(reply, &QNetworkReply::metaDataChanged, this, [reply] {
        const int status = reply->attribute(QNetworkRequest::HttpStatusCodeAttribute).toInt();
        if (status == 200) reply->abort();
    });
    connect(reply, &QNetworkReply::finished, this, [this, reply, model, path, tries] {
        reply->deleteLater();
        m_coming.remove(path);
        const int status = reply->attribute(QNetworkRequest::HttpStatusCodeAttribute).toInt();
        const QByteArray bytes = reply->readAll();
        // The file there may have been replaced by a newer one since the list was read: its models lie elsewhere.
        const bool other = status == 416 || (status == 206 && (!reply->rawHeader("Content-Range").endsWith('/' + QByteArray::number(qulonglong(model.whole))) ||
                                                              (!model.version.empty() && reply->rawHeader("ETag") != QByteArray::fromStdString(model.version))));
        QString problem;
        if (other) {
            problem = tr("The library pack has a new version: update it to get the 3D models that are not here yet.");
        } else if (status != 206 || reply->error() != QNetworkReply::NoError || bytes.size() != qsizetype(model.size)) {
            problem = tr("A 3D model cannot be fetched: %1").arg(reply->errorString());
        } else {
            QSaveFile file(path);
            if (!file.open(QIODevice::WriteOnly) || file.write(bytes) != bytes.size() || !file.commit()) problem = tr("%1 cannot be written.").arg(path);
        }
        // A server closes a connection that has carried many files, and a line drops now and then.
        if (!problem.isEmpty() && !other && status != 200 && status < 400 && reply->error() != QNetworkReply::NoError && tries < 3) {
            QTimer::singleShot(400 * (tries + 1), this, [this, model, tries] { fetch(model, tries + 1); });
            return;
        }
        if (!problem.isEmpty()) {
            m_failed.insert(path, QDateTime::currentMSecsSinceEpoch() + (other ? 24 * 3600000 : 5 * 60000));
            emit failed(problem);
            return;
        }
        m_failed.remove(path);
        if (m_telling) return;
        m_telling = true;
        QTimer::singleShot(150, this, [this] {
            m_telling = false;
            emit arrived();
        });
    });
}
