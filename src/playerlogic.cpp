#include "playerlogic.h"

#include <QStringList>

int nextPlaylistIndex(int current, int count, bool loopAll, bool shuffle, quint32 rnd)
{
    if (count <= 0)
        return -1;
    if (shuffle && count > 1) {
        if (current < 0 || current >= count)
            return int(rnd % quint32(count));
        return (current + 1 + int(rnd % quint32(count - 1))) % count;   // svaka osim trenutne
    }
    if (current + 1 < count)
        return current + 1;
    return loopAll ? 0 : -1;
}

QString mpvVideoOutput(const QString &vo)
{
    // "wayland" bi otvorio poseban prozor umesto da crta u plejeru
    const QString v = (vo == "gpu-next" || vo == "x11") ? vo : QString("gpu");
    return v == "x11" ? v : v + ",x11";
}

static QString langGroup(const QString &lang)
{
    static const QList<QStringList> GROUPS = {
        {"sr", "srp", "scc", "srb", "serbian"}, {"hr", "hrv", "scr", "croatian"}, {"bs", "bos", "bosnian"},
        {"en", "eng", "english"},               {"de", "ger", "deu", "german"},  {"fr", "fre", "fra", "french"},
        {"es", "spa", "spanish"},               {"it", "ita", "italian"},        {"ru", "rus", "russian"},
        {"sl", "slv", "slovenian"},             {"mk", "mac", "mkd", "macedonian"}, {"pt", "por", "portuguese"},
        {"ja", "jpn", "japanese"},
    };
    const QString l = lang.trimmed().toLower().section('-', 0, 0);   // "sr-Latn" → "sr"
    for (const QStringList &g : GROUPS)
        if (g.contains(l))
            return g.first();
    return l;
}

int pickTrackByLang(const QList<QPair<int, QString>> &tracks, const QString &lang, int excludeId)
{
    const QString want = langGroup(lang);
    if (want.isEmpty())
        return -1;
    for (const auto &[id, trackLang] : tracks)
        if (id != excludeId && langGroup(trackLang) == want)
            return id;
    return -1;
}
