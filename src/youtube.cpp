#include "youtube.h"
#include "i18n.h"

#include <QDebug>
#include <QJsonDocument>
#include <QJsonObject>
#include <QProcess>
#include <QRegularExpression>
#include <QStandardPaths>
#include <QTimer>

QList<QPair<QString, QString>> youtubeQualities()
{
    return {
        {tx("Samo zvuk"), "bestaudio/best"},
        {"360p", "bestvideo[height<=360]+bestaudio/best"},
        {"480p", "bestvideo[height<=480]+bestaudio/best"},
        {"720p", "bestvideo[height<=720]+bestaudio/best"},
        {"1080p", "bestvideo[height<=1080]+bestaudio/best"},
        {tx("Najbolji"), "bestvideo+bestaudio/best"},
    };
}

bool isYouTubeUrl(const QString &url)
{
    static const QRegularExpression re(R"(youtube\.com/watch\?v=|youtu\.be/|youtube\.com/playlist\?list=|youtube\.com/shorts/|music\.youtube\.com/)");
    return re.match(url).hasMatch();
}

QString formatYtDuration(int seconds)
{
    if (seconds <= 0)
        return "LIVE";
    const int h = seconds / 3600, m = (seconds % 3600) / 60, s = seconds % 60;
    return h ? QString("%1:%2:%3").arg(h).arg(m, 2, 10, QChar('0')).arg(s, 2, 10, QChar('0'))
             : QString("%1:%2").arg(m).arg(s, 2, 10, QChar('0'));
}

QString formatViews(qint64 count)
{
    if (count >= 1000000)
        return QString::number(count / 1e6, 'f', 1) + "M";
    if (count >= 1000)
        return QString::number(qRound64(count / 1e3)) + "K";
    return QString::number(count);
}

QList<YtResult> parseYtDlpLines(const QByteArray &output)
{
    QList<YtResult> out;
    for (const QByteArray &line : output.split('\n')) {
        const QJsonObject d = QJsonDocument::fromJson(line).object();
        if (d.isEmpty())
            continue;
        YtResult r;
        r.title = d["title"].toString(tx("Nepoznato"));
        r.id = d["id"].toString();
        r.url = d["url"].toString(d["webpage_url"].toString());
        if (!r.url.startsWith("http") && !r.id.isEmpty())   // flat-playlist ponekad vrati samo ID
            r.url = "https://www.youtube.com/watch?v=" + r.id;
        r.channel = d["channel"].toString(d["uploader"].toString());
        r.durationSeconds = int(d["duration"].toDouble());
        r.views = qint64(d["view_count"].toDouble());
        r.isLive = d["is_live"].toBool() || d["live_status"].toString() == "is_live";
        out << r;
    }
    return out;
}

bool YouTube::available() { return !QStandardPaths::findExecutable("yt-dlp").isEmpty(); }

void YouTube::search(const QString &query, int maxResults)
{
    run({QString("ytsearch%1:%2").arg(maxResults).arg(query), "--dump-json", "--flat-playlist", "--no-warnings", "--quiet"}, 20000);
}

void YouTube::playlist(const QString &url, int maxItems)
{
    // "--" pre URL-a: tekst koji počinje sa "-" ne sme da postane yt-dlp opcija (npr. --exec)
    run({"--dump-json", "--flat-playlist", QString("--playlist-end=%1").arg(maxItems), "--no-warnings", "--quiet", "--", url}, 30000);
}

void YouTube::run(const QStringList &args, int timeoutMs)
{
    if (!available()) {
        emit failed(tx("yt-dlp nije instaliran (sudo pacman -S yt-dlp)"));
        return;
    }
    if (m_proc)
        m_proc->kill();   // nova pretraga poništava staru
    auto *proc = new QProcess(this);
    m_proc = proc;
    QTimer::singleShot(timeoutMs, proc, [proc] { proc->kill(); });
    connect(proc, &QProcess::finished, this, [this, proc](int code, QProcess::ExitStatus status) {
        proc->deleteLater();
        if (proc != m_proc)
            return;   // zastareo proces
        m_proc = nullptr;
        const QList<YtResult> items = parseYtDlpLines(proc->readAllStandardOutput());
        if (status != QProcess::NormalExit && items.isEmpty())
            emit failed(tx("yt-dlp: isteklo vreme"));
        else if (code != 0 && items.isEmpty())
            emit failed("yt-dlp: " + QString::fromUtf8(proc->readAllStandardError()).left(200).trimmed());
        else
            emit results(items);
    });
    proc->start("yt-dlp", args);
}
