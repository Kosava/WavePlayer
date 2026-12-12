#pragma once
// Čista logika za podešavanja reprodukcije (bez UI-a i mpv-a — pokrivena testom).

#include <QList>
#include <QPair>
#include <QString>

// Sledeća stavka playliste: -1 = nema (kraj). current = -1 → pušta se nešto van playliste.
// shuffle: nasumična stavka različita od trenutne (rnd = slučajan broj spolja, zbog testa).
int nextPlaylistIndex(int current, int count, bool loopAll, bool shuffle, quint32 rnd);

// engine.vo → mpv "vo" lista; x11 je uvek rezerva jer embedovanje (wid=) radi samo pod X11
QString mpvVideoOutput(const QString &vo);

// Traka (id, jezik) čiji jezik odgovara traženom ("en" = "eng" = "english"), osim excludeId; -1 = nema
int pickTrackByLang(const QList<QPair<int, QString>> &tracks, const QString &lang, int excludeId);
