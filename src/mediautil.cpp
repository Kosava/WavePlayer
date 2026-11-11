#include "mediautil.h"

#include <QFile>
#include <QFileInfo>
#include <QRegularExpression>
#include <QtEndian>
#include <zlib.h>

using RE = QRegularExpression;

QString cleanSubtitleQuery(const QString &raw)
{
    QString q = raw;
    q.replace('.', ' ').replace('_', ' ');
    q.remove(RE(R"([\[\(][^\]\)]*[\]\)])"));   // [YTS.BZ], (2026)...
    static const RE tags(R"(\b(720p|1080p|2160p|4k|uhd|web|webrip|web-?dl|bluray|blu-?ray|brrip|bdrip|)"
                         R"(hdtv|hdrip|dvdrip|dvdscr|cam|ts|tc|x264|x265|h\.?264|h\.?265|hevc|avc|)"
                         R"(aac\d*[\. ]?\d*|ac3|eac3|atmos|dts|truehd|flac|mp3|remux|proper|repack|extended|unrated|)"
                         R"(yts|yify|rarbg|ettv|eztv|sparks|\d+ch|\d+\.\d+ch|5\.1|7\.1|2\.0)\b)",
                         RE::CaseInsensitiveOption | RE::UseUnicodePropertiesOption);
    q.remove(tags);
    q.remove(RE(R"([\-–—]+\s*\w*\s*$)", RE::UseUnicodePropertiesOption));   // "-GRUPA" na kraju
    q.replace(RE(R"((\b\d{4}\b)\s+[A-Z]{2,}\s*$)"), "\\1");                  // "2026 BONE" → "2026"
    const auto m = RE(R"((S\d{1,2}E\d{1,2}))", RE::CaseInsensitiveOption).match(q);
    if (m.hasMatch())
        q = q.left(m.capturedStart()) + " " + m.captured(1);   // ime + S01E01
    q.replace(RE(R"([\-–—]+)"), " ");
    return q.simplified();
}

QString seriesQuery(const QString &raw)
{
    QString q = raw;
    q.replace('.', ' ').replace('_', ' ');
    q.remove(RE(R"([\[\(][^\]\)]*[\]\)])"));
    q.replace(RE(R"([\-–—]+)"), " ");
    const auto m = RE(R"(S\d{1,2}E\d{1,2})", RE::CaseInsensitiveOption).match(q);
    if (m.hasMatch())
        q = q.left(m.capturedStart());
    q = q.simplified();
    return q.isEmpty() ? raw : q;
}

QString openSubtitlesHash(const QString &filePath)
{
    QFile f(filePath);
    const qint64 size = f.size();
    if (size < 131072 || !f.open(QIODevice::ReadOnly))
        return {};
    quint64 hash = quint64(size);
    auto addBlock = [&](qint64 offset) {
        f.seek(offset);
        const QByteArray block = f.read(65536);
        for (int i = 0; i + 8 <= block.size(); i += 8)
            hash += qFromLittleEndian<quint64>(block.constData() + i);   // prekoračenje = mod 2^64
    };
    addBlock(0);
    addBlock(std::max<qint64>(0, size - 65536));
    return QString("%1").arg(hash, 16, 16, QChar('0'));
}

ParsedName parseMediaFilename(const QString &fileName)
{
    const QString name = QFileInfo(fileName).completeBaseName();
    ParsedName p;
    auto spaced = [](QString s) {
        for (QChar c : {'.', '_', '-'})
            s.replace(c, ' ');
        return s.trimmed();
    };

    const auto ep = RE(R"([Ss](\d{1,2})[Ee](\d{1,2}))").match(name);
    if (ep.hasMatch()) {
        p.season = ep.captured(1).toInt();
        p.episode = ep.captured(2).toInt();
        p.title = spaced(name.left(ep.capturedStart()).remove(RE(R"([\.\-_\s]+$)")));
        return p;
    }
    const auto year = RE(R"([\.\s\-_](\d{4})[\.\s\-_])").match(name);
    if (year.hasMatch()) {
        p.year = year.captured(1).toInt();
        p.title = spaced(name.left(year.capturedStart()));
        return p;
    }
    QString t = name;
    for (QChar c : {'.', '_', '-', '[', ']', '(', ')'})
        t.replace(c, ' ');
    t.remove(RE(R"(\b(1080p|720p|2160p|4[kK]|[xXhH]\.?26[45]|BluRay|WEB|HDTV|BRRip|DVDRip|HEVC|AAC|DTS|REMUX)\b.*)",
                RE::CaseInsensitiveOption));
    p.title = t.trimmed();
    return p;
}

// Raw/gzip inflate preko zlib-a; windowBits: 15+16 = gzip, -15 = raw deflate (zip)
static QByteArray inflate(const QByteArray &in, int windowBits)
{
    z_stream zs{};
    if (inflateInit2(&zs, windowBits) != Z_OK)
        return {};
    zs.next_in = reinterpret_cast<Bytef *>(const_cast<char *>(in.constData()));
    zs.avail_in = uInt(in.size());
    QByteArray out;
    char buf[65536];
    int rc;
    do {
        zs.next_out = reinterpret_cast<Bytef *>(buf);
        zs.avail_out = sizeof(buf);
        rc = ::inflate(&zs, Z_NO_FLUSH);
        out.append(buf, int(sizeof(buf) - zs.avail_out));
    } while (rc == Z_OK);
    inflateEnd(&zs);
    return rc == Z_STREAM_END ? out : QByteArray();
}

QByteArray gunzip(const QByteArray &data)
{
    if (data.size() < 2 || quint8(data[0]) != 0x1f || quint8(data[1]) != 0x8b)
        return {};
    return inflate(data, 15 + 16);
}

QByteArray firstSubtitleFromZip(const QByteArray &zip, QString *fileName)
{
    // Kraj centralnog direktorijuma (EOCD) → lista fajlova sa tačnim veličinama
    const int eocd = zip.lastIndexOf(QByteArray("PK\x05\x06", 4));
    if (eocd < 0 || eocd + 22 > zip.size())
        return {};
    const char *d = zip.constData();
    const int count = qFromLittleEndian<quint16>(d + eocd + 10);
    qint64 pos = qFromLittleEndian<quint32>(d + eocd + 16);
    static const QStringList SUB_EXTS = {".srt", ".ass", ".ssa", ".sub", ".vtt"};

    for (int i = 0; i < count && pos + 46 <= zip.size(); ++i) {
        if (qFromLittleEndian<quint32>(d + pos) != 0x02014b50)
            return {};
        const quint16 method = qFromLittleEndian<quint16>(d + pos + 10);
        const quint32 compSize = qFromLittleEndian<quint32>(d + pos + 20);
        const quint16 nameLen = qFromLittleEndian<quint16>(d + pos + 28);
        const quint16 extraLen = qFromLittleEndian<quint16>(d + pos + 30);
        const quint16 commentLen = qFromLittleEndian<quint16>(d + pos + 32);
        const quint32 localOffset = qFromLittleEndian<quint32>(d + pos + 42);
        const QString name = QString::fromUtf8(d + pos + 46, nameLen);
        pos += 46 + nameLen + extraLen + commentLen;

        if (!std::any_of(SUB_EXTS.begin(), SUB_EXTS.end(), [&](const QString &e) { return name.endsWith(e, Qt::CaseInsensitive); }))
            continue;
        if (localOffset + 30 > quint32(zip.size()))
            return {};
        const qint64 dataStart = localOffset + 30 + qFromLittleEndian<quint16>(d + localOffset + 26)
                                 + qFromLittleEndian<quint16>(d + localOffset + 28);
        const QByteArray raw = zip.mid(dataStart, compSize);
        const QByteArray content = method == 0 ? raw : method == 8 ? inflate(raw, -15) : QByteArray();
        if (content.isEmpty())
            continue;
        if (fileName)
            *fileName = QFileInfo(name).fileName();
        return content;
    }
    return {};
}

QString safeFileName(QString name)
{
    return name.replace(RE(R"([<>:"/\\|?*])"), "_");
}
