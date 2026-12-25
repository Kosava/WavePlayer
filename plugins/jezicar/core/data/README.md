# Jezičke baze

| Fajl | Sadržaj |
| --- | --- |
| `dijalekat.lex` | Ručno pisan leksikon ijekavica ⇄ ekavica |
| `dijalekat.provereno.tsv` | Dopunski parovi koje potvrđuju srpski i hrvatski pravopisni rečnik |
| `dijalekat.dvosmisleno` | Ekavske reči sa više ijekavskih oblika; prvi se koristi |
| `leksika.lex` | Hrvatski ⇄ srpski (razlike u rečima) |
| `obicne.txt` | Reči iste u oba jezika, koje se ne prikazuju kao nepoznate. Pravi ih `examples/obicne.rs` od pregledanih titlova; reč koja dobije zamenu treba izbaciti |
| `rod.lex` | Imenice kojima zamena menja rod, da se prilagode reči oko nje („taj gumb je bio” → „to dugme je bilo”); poslednje dve kolone su množina („putovnice” → „pasoši/pasoše”) |
| `leksika.dvosmisleno` | Srpske reči sa više hrvatskih prevoda |

## Format `.lex`

```
# komentar
> telj čita čita              čitatelj → čitalac, čitateljem → čitaocem, čitatelji → čitaoci
> fut bit radit govorit      bit ću → biću, radit će → radiće, govorit ćemo → govorićemo
> fut skuhat=skuvat          skuhat ću → skuvaću
= poslije | posle            tačan par, sme da ima razmake
f rijek rek                  ženski rod: rijeka/reka, rijeke/reke, rijeci/reci...
vi riješ reš +_,raz          riješiti/rešiti i razriješiti/razrešiti (_ je bez prefiksa)
> = vjerojatno | verovatno   važi samo sleva nadesno
> = zato što | zato što       čuva ceo izraz od pojedinačnih zamena u ovom smeru
```

Vrste reči: `adj adj0 adjm` (pridevi), `m ms mj ov ev` (muški rod), `f fi` (ženski),
`n nj` (srednji), `vi va vuj viv vat jeti pi pe` (glagoli). Tačni nastavci su u
`src/lexemes.rs`.

Posle izmene pokreni `cargo test -p jezicar-core`. Sve oblike ispisuje
`cargo run -p jezicar-core --example ispis dijalekat`.

### Imenice na -telj

Klasa `telj` prima osnovu bez nastavka `-telj` levo i bez `-lac` desno.
Koristi se samo za izabrane parove koji prate promenu čitalac, čitaoca, čitaoci.
Za genitiv množine oslanja se na neposrednu prethodnu reč poput „nekoliko”,
a za vokativ na „dragi”, „poštovani” ili „uvaženi”. Bez takvog konteksta
oblik na `-telja` prelazi u `-oca`, a oblik na `-telju` u `-ocu`.

Klasa `ati_ovati` menja nastavke oba glagola, npr. `> ati_ovati riskir rizik` daje „riskirate” → „rizikujete” i „riskirali” → „rizikovali”.

Klasa `irati` daje sve oblike glagola na `-irati`, i trpni pridev i glagolsku imenicu. Levo je osnova bez `-irati`, desno bez `-ati`:
`> irati kritiz kritikov` daje „kritiziraj” → „kritikuj”, a `> irati kontrol kontrolis` daje „kontrolirajući” → „kontrolišući”.
