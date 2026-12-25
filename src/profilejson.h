#pragma once
#include <QDateTime>
#include <QDebug>
#include <QDir>
#include <QFileInfo>
#include <QJsonArray>
#include <QJsonDocument>
#include <QJsonObject>
#include <QLockFile>
#include <QSaveFile>

namespace Profile {
inline void protect(const QString &path)
{
    const QFileInfo file(path);
    const auto dir = file.absoluteDir();
    if (dir.dirName() == "WavePlayer" && dir.exists())
        QFile::setPermissions(dir.path(), QFile::ReadOwner | QFile::WriteOwner | QFile::ExeOwner);
    if (file.exists() && !file.isSymLink())
        QFile::setPermissions(path, QFile::ReadOwner | QFile::WriteOwner);
}

// Apply only edits made in this instance, including explicit deletions.
inline QJsonObject merge(const QJsonObject &base, const QJsonObject &local, QJsonObject disk)
{
    for (auto it = base.begin(); it != base.end(); ++it)
        if (!local.contains(it.key()))
            disk.remove(it.key());
    for (auto it = local.begin(); it != local.end(); ++it) {
        const auto key = it.key();
        const QJsonValue before = base.value(key), value = it.value();
        if (before == value)
            continue;
        if (value.isObject() && disk.value(key).isObject() && !value.toObject().contains("pos")
            && !value.toObject().contains("choice"))
            disk[key] = merge(before.toObject(), value.toObject(), disk.value(key).toObject());
        else if (key == "scan_dirs" || (key == "recent_files" && !value.toArray().isEmpty())) {
            auto list = disk.value(key).toVariant().toStringList();
            const auto items = value.toVariant().toStringList();
            const auto old = before.toVariant().toStringList();
            for (int i = items.size() - 1; i >= 0; --i) {
                if (old.contains(items[i]) && (i || old.value(0) == items[i]))
                    continue;
                list.removeAll(items[i]);
                list.prepend(items[i]);
            }
            disk[key] = QJsonArray::fromStringList(key == "recent_files" ? list.mid(0, 20) : list);
        } else
            disk[key] = value;
    }
    return disk;
}

template <class Finish> inline bool save(const QString &path, QJsonObject &base, const QJsonObject &local, Finish finish)
{
    QDir().mkpath(QFileInfo(path).absolutePath());
    protect(path);
    QLockFile lock(path + ".lock");
    if (!lock.tryLock(1000)) {
        qWarning() << "Profil je zauzet" << path;
        return false;
    }
    QFile input(path);
    QJsonObject disk;
    if (input.exists()) {
        if (!input.open(QIODevice::ReadOnly))
            return false;
        const auto doc = QJsonDocument::fromJson(input.readAll());
        if (!doc.isObject()) {
            // Oštećen fajl se čuva sa strane, a ova instanca upisuje sve što zna.
            input.close();
            const QString stem = path + ".corrupt-" + QDateTime::currentDateTime().toString("yyyyMMdd-hhmmss");
            QString backup = stem;
            for (int i = 2; QFileInfo::exists(backup); ++i)
                backup = stem + "-" + QString::number(i);
            if (!QFile::rename(path, backup)) {
                qWarning() << "Oštećen profil, upis preskočen" << path;
                return false;
            }
            qWarning() << "Oštećen profil je sačuvan kao" << backup;
            disk = base;
        } else
            disk = doc.object();
    }
    auto result = merge(base, local, disk);
    finish(result);
    const auto bytes = QJsonDocument(result).toJson(QJsonDocument::Compact);
    QSaveFile out(path);
    if (!out.open(QIODevice::WriteOnly) || !out.setPermissions(QFile::ReadOwner | QFile::WriteOwner)
        || out.write(bytes) != bytes.size() || !out.commit()) {
        qWarning() << "Upis profila nije uspeo" << path << out.errorString();
        return false;
    }
    base = local;
    return true;
}
}
