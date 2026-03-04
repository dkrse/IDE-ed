# Vývoj softvéru s AI — čo sa zmenilo a čo ľudia vidia zle

## Starý svet (pred AI)

Softvérový vývoj bol remeslo. Programátor musel:

1. **Vedieť syntax** — pamätať si API, funkcie, parametre
2. **Písať mechanicky** — boilerplate, gettery, settery, error handling
3. **Googliť** — Stack Overflow, dokumentácia, blog posty
4. **Debugovať ručne** — print, breakpoint, strace, valgrind
5. **Písať testy ručne** — vymýšľať edge cases, písať assertions
6. **Dokumentovať ručne** — README, API docs, changelog

**80% času bola mechanická práca.** Len 20% bolo skutočné myslenie — architektúra, dekompozícia problému, rozhodnutia.

Výsledok: senior developer napísal ~100–200 riadkov produkčného kódu denne. Nie preto že by bol pomalý, ale preto že 80% dňa robil niečo iné než myslel.

## Nový svet (s AI)

AI eliminuje mechanickú prácu. Nie čiastočne — **takmer úplne.**

| Činnosť | Predtým | Teraz |
|---------|---------|-------|
| Napísať funkciu | 15–60 min | 10–30 sekúnd |
| Nájsť bug | hodiny | minúty |
| Napísať testy | hodiny | minúty |
| Refaktoring | dni | minúty–hodiny |
| Dokumentácia | hodiny | minúty |
| Naučiť sa nové API | dni–týždne | minúty–hodiny |
| Boilerplate | hodiny | sekundy |
| Code review | 30–60 min | minúty |

**Čo zostáva na človeku:**
- Definovať problém
- Posúdiť kvalitu riešenia
- Robiť architektonické rozhodnutia
- Vedieť kedy je niečo zle
- Vedieť čo chýba

Tých 20% myslenia sa stalo 90% práce. A to je zásadná zmena.

## Čo sa zmenilo konkrétne

### 1. Rýchlosť vývoja

Aplikácia ed — 6 400 riadkov C, 7 modulov, SSH integrácia, file browser s drag & drop, tabbed editor, terminál, settings persistence — vznikla za **~2 dni**.

Tradičný odhad pre jedného seniora: **3–4 týždne**.

To nie je 2× zrýchlenie. To je **10×**. A toto číslo sa každým mesiacom zvyšuje, pretože:
- Modely sa zlepšujú (väčší kontext, lepšie porozumenie kódu)
- Tooling sa zlepšuje (Claude Code, Cursor, Copilot)
- Človek sa učí lepšie formulovať požiadavky

### 2. Kvalita kódu

Paradoxne, AI-generovaný kód je často **lepší** než kód priemerného programátora:

- **Konzistentné konvencie** — AI nezmení štýl uprostred projektu
- **Bezpečnosť** — AI pozná OWASP, vie o injection, quoting, race conditions
- **Error handling** — AI pridá error handling aj tam, kde by človek zabudol
- **Dokumentácia** — AI generuje dokumentáciu prirodzene, nie ako afterthought

Nie je to lepšie než kód **najlepšieho** seniora. Ale je to lepšie než kód **väčšiny** programátorov. A je to konzistentné — AI nemá zlý deň, neponáhľa sa pred deadlinom, nezabudne edge case lebo je piatok poobede.

### 3. Testovanie

Tradičné testovanie:
- Napíš kód → napíš testy → nájdi bugy → oprav → repeat

S AI:
- Povedz čo chceš → AI napíše kód + testy → ty kontroluješ výsledok

AI je obzvlášť dobrý na:
- **Edge cases** — vygeneruje testy na boundary conditions ktoré by ťa nenapadli
- **Regression testy** — po oprave bugu automaticky vytvorí test
- **Fuzz testing** — vygeneruje náhodné vstupy
- **Integračné testy** — rozumie celému flow, nielen jednotlivej funkcii

### 4. Údržba

Tradičná údržba bola najdrahšia fáza — 60–80% celkových nákladov na softvér.

S AI:
- **Bug fixing** — opíš symptóm, AI nájde príčinu a opraví
- **Refaktoring** — "prerobí toto na async" — hotové za minúty
- **Migrácia** — "prepiš z GTK3 na GTK4" — AI pozná obe API
- **Onboarding** — nový človek nemusí čítať 100 000 riadkov, AI mu vysvetlí architektúru

**Údržba prestáva byť problém** — pretože prerobenie od nuly je často rýchlejšie než údržba legacy kódu. Keď vieš presne čo chceš (pretože máš fungujúci starý systém), AI to napíše znova za zlomok pôvodného času.

### 5. Dokumentácia

Dokumentácia bola vždy neglektovaná — "napíšeme ju neskôr" (nikdy).

S AI je dokumentácia **vedľajší produkt vývoja**, nie extra práca:
- Changelog sa generuje z diff-ov
- Architektúra sa popisuje z kódu
- Diagramy sa vytvárajú z porozumenia štruktúry
- README sa aktualizuje priebežne

V projekte ed máme 850 riadkov dokumentácie (architecture, changelog, diagrams, README) — všetko vzniklo automaticky počas vývoja, nie ako separátna fáza.

## Čo ľudia vidia zle

### 1. "AI nahradí programátorov"

**Zle.** AI nahradí **mechanickú prácu** programátorov. To je ako povedať že kalkulačka nahradila matematikov. Nenahradila — eliminovala počítanie a uvoľnila čas na myslenie.

Programátori, ktorí sú len "typisti kódu" — tí áno, tí sú nahraditeľní. Ale programátori, ktorí vedia **definovať problémy** a **posúdiť riešenia** — tí sú cennejší než kedykoľvek predtým.

### 2. "AI kód je nekvalitný, treba ho kontrolovať"

**Čiastočne pravda, ale zle interpretované.** Áno, AI robí chyby. Ale:
- Ľudia robia **viac** chýb na riadok kódu
- AI chyby sú **konzistentné** a **predikovateľné** — naučíš sa kde AI zlyháva
- Code review AI kódu je **rýchlejšie** než code review ľudského kódu — AI kód je jednotvárny, žiadne "kreatívne" riešenia

Správny prístup nie je "kontrolovať každý riadok". Správny prístup je **testovať výsledok** — funguje to? Spĺňa to požiadavky? Sú edge cases pokryté?

### 3. "Treba sa naučiť prompt engineering"

**Zle.** Prompt engineering je prechodná disciplína. Čím sú modely lepšie, tým menej záleží na formulácii. Pred rokom si musel písať "You are an expert C programmer, think step by step...". Dnes napíšeš "pridaj Ctrl+G go-to-line" a funguje to.

Čo **skutočne** treba vedieť:
- **Dekompozícia problémov** — rozbiť veľký problém na menšie
- **Evaluácia výstupu** — vedieť či je riešenie dobré
- **Doménová znalosť** — rozumieť čo staviaš a prečo

Toto nie je prompt engineering. Toto je **inžinierske myslenie** — a to sa učí desaťročia, nie z kurzu.

### 4. "AI nedokáže robiť komplexné projekty"

**Zastarané.** Pred rokom to bola pravda — AI zvládla funkciu, možno modul. Dnes:
- ed: 6 400 riadkov, 7 modulov, SSH, async I/O — 2 dni
- Projekty s 50 000+ riadkami sa bežne stavajú s AI asistenciou
- Kontextové okná rastú (200K tokenov) — AI vidí celý projekt naraz

Za rok to bude ešte výraznejšie. Limit nie je AI — limit je schopnosť človeka **definovať** čo chce.

### 5. "Junior developeri sa nemajú ako naučiť keď AI píše kód za nich"

**Najdôležitejší omyl.** Juniorov treba učiť **inak**, nie učiť to isté bez AI:

Predtým sa junior učil:
- Syntax → dátové štruktúry → algoritmy → frameworky → architekúra

Teraz by sa mal učiť:
- **Čo je problém** → **aké sú možné riešenia** → **ako overiť kvalitu** → **ako dekomponovať** → syntax (voliteľné)

Syntax je commodity. Vedieť napísať for-loop nie je skill — je to prerequisite ktorú AI eliminovala. Skutočný skill je vedieť **kedy** použiť for-loop vs map vs rekurziu vs stream a **prečo**.

### 6. "Firmy musia mať vývojársky tím"

**Čoskoro zastarané.** Dnes jeden človek s AI nahradí 5-osobový tím na väčšine projektov. Zajtra nahradí 10-osobový. Softvérové firmy ako entity — s HR, managementom, scrum mastermi, QA tímom — sú nadstavba z éry keď písanie kódu bolo pomalé a drahé.

Čo zostane:
- **Jednotlivci** ktorí riešia problémy (s AI ako nástrojom)
- **Malé tímy** (2–3 ľudia) na veľké systémy
- **Platformy** ktoré poskytujú AI ako službu

30-osobové vývojárske oddelenie je anachronizmus. Ešte existuje zo zotrvačnosti, ale ekonomický tlak to zmení rýchlo.

## Na čo sa zamerať

### Ak si programátor:

1. **Nauč sa definovať problémy** — nie "napíš CRUD app" ale "potrebujem systém kde používateľ XYZ môže robiť ABC s obmedzeniami DEF"
2. **Nauč sa hodnotiť kvalitu** — security review, performance profiling, UX posúdenie
3. **Nauč sa doménové znalosti** — fintech, healthtech, embedded, realtime — AI pozná syntax, ty musíš poznať doménu
4. **Prestaň sa učiť frameworky** — za rok budú iné. Nauč sa princípy (concurrent systems, distributed systems, security)
5. **Používaj AI denne** — nie ako experiment, ale ako primárny nástroj. Čím skôr sa adaptuje tvoj workflow, tým väčší náskok máš

### Ak si firma:

1. **Zmenši tímy** — 2 seniori s AI > 10 juniorov bez AI
2. **Zameraj sa na problém, nie na technológiu** — technológiu AI vygeneruje, problém musí definovať človek
3. **Prestaň predávať softvér** — predávaj riešenie problému. Softvér je implementačný detail
4. **Prehodnoť hiring** — nehľadaj "5 rokov React experience". Hľadaj ľudí ktorí vedia myslieť, dekomponovať, a komunikovať

### Ak si junior:

1. **Nepočítaj s tým že sa naučíš programovať a budeš zamestnaný** — to už nefunguje
2. **Nauč sa riešiť problémy** — programovanie je nástroj, nie cieľ
3. **Nauč sa čítať kód** — AI ho napíše, ty ho musíš pochopiť a posúdiť
4. **Špecialiuj sa doménovo** — "viem programovať" nie je skill. "Rozumiem finančným transakciám a viem navrhnúť settlement systém" — to je skill
5. **Buduj projekty** — nie TODO appky. Reálne problémy. ed vznikol z reálnej potreby editovať súbory cez SSH

## Kam to smeruje

**Krátkodobo (1–2 roky):**
- AI generuje celé moduly z opisu
- Code review sa automatizuje
- Testovanie sa automatizuje
- Dokumentácia je automatická

**Strednodobo (3–5 rokov):**
- Softvér sa generuje na mieru namiesto použitia generic aplikácií
- "Inštalácia softvéru" je anachronizmus — povieš čo potrebuješ, systém to vytvorí
- Údržba = regenerácia s novými požiadavkami

**Dlhodobo (5–10 rokov):**
- Softvér ako koncept zmizne — zostanú len **služby na riešenie problémov**
- Programovací jazyk je irelevantný — AI si vyberie optimálny
- Človek definuje **čo** a **prečo**, všetko ostatné je automatické

Softvérové firmy sa transformujú na **problem-solving služby**. Nie "máme 50 developerov", ale "rozumieme vášmu problému a vyriešime ho". Implementácia je komodita. Porozumenie problému je vzácny zdroj.

## Záver

Najdôležitejšia zmena nie je technologická. Je **ekonomická**. Cena vytvorenia softvéru padá exponenciálne. Keď niečo stálo 100 000 € a teraz stojí 5 000 € a o rok bude stáť 500 € — mení to celý ekosystém.

Kto prežije nie je ten kto vie najlepšie programovať. Je to ten kto vie najlepšie **definovať problémy** a **posúdiť riešenia**. A to je skill, ktorý sa buduje desaťročiami skúseností — nie kurzom na Udemy.
