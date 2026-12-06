# ImpTalk v1 — specyfikacja

> Protokół między węzłami a Imp Nexus w Imp Lab. Specyfikacja ma wystarczyć do napisania węzła albo Imp Nexus od zera,
> bez czytania kodu. Opis działania w Imp Lab (ekrany, zdarzenia, karta) jest w [urządzeniach](devices.md#łącze-z-imp-nexus-imptalk),
> wprowadzenie do BLE w [BLE w skrócie](devices.md#ble-w-skrócie). English: [imptalk.en.md](imptalk.en.md).

## Spis treści

1. [Wstęp](#1-wstęp)
2. [Zasady ogólne](#2-zasady-ogólne)
3. [Typy wiadomości](#3-typy-wiadomości)
4. [Kryptografia](#4-kryptografia)
5. [Dołączanie](#5-dołączanie)
6. [Wiadomości](#6-wiadomości)
7. [Zachowanie stron](#7-zachowanie-stron)
8. [Łącza](#8-łącza)
9. [Części zarezerwowane](#9-części-zarezerwowane)
10. [Wersja i zgodność](#10-wersja-i-zgodność)
11. [Wektory testowe](#11-wektory-testowe)

## 1. Wstęp

- **Imp Nexus** to w tej specyfikacji rola: strona, która przyjmuje węzły, odbiera ich wiadomości i na nie
  odpowiada. W Imp Lab jest to urządzenie Imp Nexus ([urządzenia](devices.md#imp-nexus)).
- ImpTalk przenosi odczyty, zdarzenia i informacje węzła do Imp Nexus oraz potwierdzenia i polecenia Imp Nexus do
  węzła. Imp Nexus jest zasilany z sieci i słucha stale; węzeł może być na baterii, więc to on zaczyna każdą wymianę:
  nadaje wiadomość, a potem przez chwilę słucha odpowiedzi.
- Format wiadomości nie zależy od łącza ([łącza](#8-łącza)). Każda wiadomość mieści się w **51 B**, czyli
  w ramce LoRa przy SF12/125 kHz, więc ten sam format nadaje się też dla łącza o małej ramce.
- Każda wiadomość po dołączeniu jest **podpisana** kluczem pary węzeł–Imp Nexus. Wiadomości **nie są szyfrowane**:
  każdy w zasięgu może je przeczytać, ale nie podrobić ani powtórzyć.
- Ta specyfikacja opisuje **ImpTalk w wersji 1**. Domyślne czasy i limity podane przy zachowaniu stron to ustawienia
  firmware'u Imp Lab; inna implementacja może mieć inne, jeśli zachowuje opisane zasady.

## 2. Zasady ogólne

- Liczby wielobajtowe w kolejności **little endian** (najmłodszy bajt pierwszy). `u8`, `u16`, `u32` bez znaku,
  `i8`, `i32` ze znakiem (uzupełnienie do dwóch).
- Pierwsze dwa bajty każdej wiadomości: **wersja** (`u8`, 1) i **typ** (`u8`). Odbiorca najpierw
  sprawdza oba; wiadomość innej wersji albo nieznanego typu pomija.
- Teksty są w ASCII, bez znaku końca; długość wynika z pola długości albo z końca danych. Dozwolone znaki
  podaje każde pole.
- Wszystkie pola mają stałą długość, poza wyraźnie opisanymi listami. Wiadomość o długości innej niż wynika
  z jej pól jest odrzucana.

## 3. Typy wiadomości

| Typ | Nazwa | Kierunek | Podpisana | Potwierdzana | Długość |
|---|---|---|---|---|---|
| 1 | odczyty | węzeł → Imp Nexus | tak | tak | 21–51 B |
| 2 | prośba o dołączenie | węzeł → Imp Nexus | nie (brak klucza) | nie | 20–35 B |
| 3 | polecenie | Imp Nexus → węzeł | tak | odpowiedź statusem | 23 B |
| 4 | status | węzeł → Imp Nexus | tak | nie | 40 B |
| 5 | zdarzenia | węzeł → Imp Nexus | tak | tak | 29–50 B |
| 6 | potwierdzenie | Imp Nexus → węzeł | tak | — | 19 B |
| 7 | informacje o węźle (część) | węzeł → Imp Nexus | tak | tak, każda część | 21–51 B |
| 8–127 | zarezerwowane dla przyszłych typów wspólnych | | | | |
| 128–254 | zarezerwowane dla własnych typów wiadomości typów węzłów ([9](#9-części-zarezerwowane)) | | | | |
| 0, 255 | nieużywane | | | | |

Dane dołączenia (`JOIN_INFO`) i odpowiedź Imp Nexus (`JOIN_SET`) nie są wiadomościami w eterze: przechodzą przez
połączenie GATT przy dołączaniu ([5](#5-dołączanie)).

## 4. Kryptografia

- **Klucz pary (32 B).** Przy dołączaniu każda strona tworzy nową parę kluczy **X25519** (RFC 7748) i wysyła
  drugiej stronie klucz publiczny (32 B). Obie wyliczają:

  ```text
  sekret = X25519(własny klucz prywatny, klucz publiczny drugiej strony)        32 B
  klucz  = HKDF-SHA256(salt = node_uuid (16 B),
                       IKM  = sekret,
                       info = "implab imptalk v1" | klucz publiczny Imp Nexus | klucz publiczny węzła,
                       L    = 32)
  ```

  HKDF według RFC 5869. W `info` jest 17 bajtów tekstu ASCII, potem 32 B klucza Imp Nexus i 32 B klucza węzła,
  zawsze w tej kolejności po obu stronach. Klucze prywatne nie są zachowywane po dołączeniu.
- **Znacznik pary (2 B)** = pierwsze 2 bajty `HMAC-SHA256(klucz, "implab imptalk tag")` (18 bajtów ASCII).
  Jest jawny i stały dla pary; mówi tylko, **czyja** to wiadomość (np. węzeł innego Imp Nexus w zasięgu z tym samym
  `node_id`). **Nie jest zabezpieczeniem.**
- **Podpis (8 B)** = pierwsze 8 bajtów `HMAC-SHA256(klucz, wszystkie bajty wiadomości przed podpisem)`, czyli
  łącznie ze znacznikiem. Podpisana wiadomość kończy się więc tak:

  ```text
  ... treść | znacznik (2) | podpis (8)
  ```

- **Sprawdzanie** po stronie odbiorcy, w tej kolejności:
  1. długość, wersja i typ;
  2. `node_id` (bez sprawdzenia podpisu, żeby znaleźć klucz);
  3. znacznik: inny niż pary = wiadomość nie dla nas, pomijana po cichu;
  4. podpis, porównywany w stałym czasie: zły przy naszym znaczniku = wiadomość zmieniona, uszkodzona albo
     podrobiona (Imp Nexus zgłasza `E3901`);
  5. licznik ([7](#7-zachowanie-stron)): nie większy niż ostatni przyjęty = powtórka (Imp Nexus zgłasza `E3902`).
- Typ jest podpisany razem z resztą, więc wiadomości nie da się podać za wiadomość innego typu.

## 5. Dołączanie

Dołączanie wymaga krótkiego połączenia, więc opisuje je łącze; w ImpTalk 1: BLE (GATT). Kolejność:

1. **Węzeł bez klucza** nadaje **prośbę o dołączenie** (typ 2) w rozgłaszaniu, w którym można się z nim połączyć.
2. **Imp Nexus** w oknie dołączania (w Imp Lab: *Add node*, 2 min) pokazuje prośby: kod typu węzła i `node_uuid`.
   Kod typu w prośbie nie jest podpisany, więc jest tylko etykietą; który to węzeł, pokazuje `node_uuid`. Prośbę
   bez poprawnego kodu typu Imp Nexus pomija.
3. Po wyborze użytkownika Imp Nexus **łączy się** z węzłem i w usłudze ImpTalk:
   - **odczytuje `JOIN_INFO`**: dane dołączenia (niżej); mogą być dłuższe niż jeden odczyt, wtedy Imp Nexus czyta je
     w częściach (odczyt z przesunięciem, *long read*);
   - **zapisuje `JOIN_SET`**: swój klucz publiczny (32 B) i nadany `node_id` (`u16`), razem 34 B;
   - **rozłącza się**.
4. Obie strony wyliczają klucz pary ([4](#4-kryptografia)). Węzeł zapisuje `node_id` i klucz, przestaje nadawać
   prośbę i wysyła **informacje o węźle** (typ 7), potem zwykłe wiadomości.

**Dane dołączenia (`JOIN_INFO`):**

| Bajt | Pole | Typ | Opis |
|---|---|---|---|
| 0 | wersja | `u8` | 1 |
| 1 | liczba typów | `u8` | 1–8 |
| 2 | typy | `u8` × liczba | typy wiadomości, które węzeł **może wysyłać**, np. 1, 4, 5, 7 |
| 2+n | klucz publiczny węzła | 32 B | X25519 |
| 34+n | `node_uuid` | 16 B | stały identyfikator węzła |
| 50+n | lista wielkości | tekst, 1–160 B | do końca danych (niżej) |

- Imp Nexus przyjmuje potem od węzła **tylko zadeklarowane typy**; inne pomija.
- **`node_uuid`**: losowy UUID w wersji 4, tworzony przy pierwszym starcie węzła i zachowywany przy wgrywaniu
  nowego firmware'u (nowy tylko po pełnym wymazaniu pamięci). Ponowne dołączenie z tym samym `node_uuid` zachowuje
  `node_id` węzła u Imp Nexus. Zapomniany węzeł dostaje przy dołączeniu nowy `node_id`; numery nie są używane ponownie.
- **Kod typu węzła**: `AUTOR-RESZTA`, gdzie autor to 2–6 wielkich liter (`A`–`Z`), a reszta to wielkie litery,
  cyfry, `-` i `_`; razem najwyżej 16 znaków, np. `IL-TH1`. Autor `IL` jest zarezerwowany dla Imp Lab
  ([typy węzłów](devices.md#typy-węzłów-i-ich-nazwy)).
- **Lista wielkości** określa znaczenie numerów w odczytach:

  ```text
  wpis[;wpis]...        wpis = czujnik[:typ]/wielkość/miejsca
  i2c0-38:AHT10/temperature/2;i2c0-38/relative_humidity/1;sys/mcu_temperature/1;sys/uptime/0
  ```

  - `czujnik` i `wielkość`: 1–23 znaki `a`–`z`, `0`–`9`, `_`, `-`, `.`; `typ` czujnika (opcjonalny, przy jego
    pierwszym wpisie): 1–15 znaków `A`–`Z`, `a`–`z`, `0`–`9`, `-`, `_`; `miejsca`: jedna cyfra 0–6 (miejsca po
    przecinku). Najwyżej 5 wpisów; bez `;` na końcu.
  - **Numer czujnika** w odczytach = miejsce nazwy czujnika wśród różnych nazw w kolejności listy (0, 1, …);
    **numer wielkości** = miejsce wpisu wśród wpisów tego czujnika. W przykładzie: `i2c0-38` to czujnik 0
    (temperatura 0, wilgotność 1), `sys` to czujnik 1 (temperatura układu 0, czas pracy 1).
  - Nazwy czujników: `i2c<magistrala>-<adres hex>`, `1w-<numer>`, `gpio-<port>`, `adc-<kanał>`, `sys` dla
    diagnostyki ([architektura](architecture.md#model-danych)). Wielkości z katalogu:

    | Wielkość | Jednostka |
    |---|---|
    | `temperature` | °C |
    | `relative_humidity` | %RH |
    | `mcu_temperature` | °C (układ węzła) |
    | `uptime` | s (czas od startu węzła) |

    Wielkości spoza katalogu mają przedrostek `x_`.
  - Węzeł z nowym firmware'em, który ma inną listę, musi dołączyć ponownie.

## 6. Wiadomości

Każda tabela podaje bajty od początku wiadomości. Wszystkie podpisane wiadomości kończą się znacznikiem (2 B)
i podpisem (8 B), jak w [4](#4-kryptografia).

### 6.1 Odczyty (typ 1)

| Bajt | Pole | Typ | Opis |
|---|---|---|---|
| 0 | wersja | `u8` | 1 |
| 1 | typ | `u8` | 1 |
| 2 | `node_id` | `u16` | |
| 4 | licznik | `u32` | licznik węzła ([7](#7-zachowanie-stron)) |
| 8 | `age_s` | `u16` | sekundy od pomiaru do wysłania (węzeł nie ma zegara; Imp Nexus liczy czas pomiaru) |
| 10 | liczba wartości | `u8` | 0–5 |
| 11 | wartości | 6 B × liczba | czujnik (`u8`), wielkość (`u8`), wartość (`i32`) |
| 11+6n | znacznik, podpis | 2 B + 8 B | |

- **Wartość** to liczba całkowita ze skalą: rzeczywista = wartość / 10^miejsca (z listy wielkości). Np. 2137
  przy `temperature/2` to 21,37 °C.
- **Błąd czujnika** to wpis z wielkością **255** i kodem błędu jako wartością (`1101` brak czujnika, `1201` błąd
  odczytu, `1202` poza zakresem; [kody](architecture.md#kody-błędów-i-poleceń)), w każdej wiadomości, dopóki błąd
  trwa. Brak takiego wpisu = brak błędu.

### 6.2 Prośba o dołączenie (typ 2)

| Bajt | Pole | Typ | Opis |
|---|---|---|---|
| 0 | wersja | `u8` | 1 |
| 1 | typ | `u8` | 2 |
| 2 | `node_uuid` | 16 B | |
| 18 | długość kodu | `u8` | 1–16 |
| 19 | kod typu węzła | tekst | np. `IL-TH1` ([5](#5-dołączanie)) |

Bez znacznika i podpisu (nie ma jeszcze klucza).

### 6.3 Polecenie (typ 3)

| Bajt | Pole | Typ | Opis |
|---|---|---|---|
| 0 | wersja | `u8` | 1 |
| 1 | typ | `u8` | 3 |
| 2 | `node_id` | `u16` | |
| 4 | licznik Imp Nexus | `u32` | własny licznik Imp Nexus dla tego węzła |
| 8 | polecenie | `u8` | niżej |
| 9 | argument | `i32` | |
| 13 | znacznik, podpis | 2 B + 8 B | razem **23 B** |

| Kod | Polecenie | Argument | Węzeł |
|---|---|---|---|
| 1 | `ping` | 0 | odpowiada statusem |
| 2 | `set_interval` | sekundy między odczytami, 2–3600 | zapisuje odstęp i odpowiada statusem |
| 3 | `forget` | 0 | odpowiada statusem, usuwa klucz i `node_id`, prosi o dołączenie od nowa |

- Węzeł przyjmuje polecenie tylko z licznikiem **większym** niż ostatnie przyjęte (licznik trzyma we flashu).
  To samo polecenie ponownie (zgubiona odpowiedź) dostaje tę samą odpowiedź **bez ponownego wykonania**. Niższy
  licznik = powtórka, pomijana.
- Polecenie odebrane w oknie odbioru oznacza też potwierdzenie ostatniej wiadomości węzła.
- Nieznane polecenie: status z wynikiem `3401`; zła wartość: `3402`; błąd zapisu we flashu: `2201`.

### 6.4 Status (typ 4)

Odpowiedź węzła na każde polecenie, nadawana od razu po nim, w oknie odbioru; odczyty idą dalej w swoim odstępie.

| Bajt | Pole | Typ | Opis |
|---|---|---|---|
| 0 | wersja | `u8` | 1 |
| 1 | typ | `u8` | 4 |
| 2 | `node_id` | `u16` | |
| 4 | licznik | `u32` | licznik węzła, jak w odczytach |
| 8 | licznik polecenia | `u32` | polecenie, na które to odpowiedź |
| 12 | wynik | `u16` | 0 = wykonane (`S0000`), inaczej kod błędu |
| 14 | firmware | 4 × `u8` | major, minor, patch, tweak |
| 18 | czas pracy | `u32` | sekundy od startu węzła |
| 22 | odstęp | `u16` | sekundy między odczytami |
| 24 | zasilanie | `u8` | 0 sieć, 1 bateria |
| 25 | napięcie baterii | `u16` | mV, 0 = brak pomiaru |
| 27 | RSSI polecenia | `i8` | dBm, jak węzeł je usłyszał |
| 28 | bieżący błąd | `u16` | kod błędu czujnika, 0 = brak |
| 30 | znacznik, podpis | 2 B + 8 B | razem **40 B** |

Status nie jest potwierdzany: Imp Nexus może w odpowiedzi wysłać następne polecenie.

### 6.5 Zdarzenia (typ 5)

| Bajt | Pole | Typ | Opis |
|---|---|---|---|
| 0 | wersja | `u8` | 1 |
| 1 | typ | `u8` | 5 |
| 2 | `node_id` | `u16` | |
| 4 | licznik | `u32` | licznik węzła |
| 8 | `age_s` | `u16` | sekundy od najstarszego wpisu |
| 10 | priorytet | `u8` | 0 zwykły, 1 wysoki, 2 krytyczny |
| 11 | liczba wpisów | `u8` | 1–4 |
| 12 | wpisy | 7 B × liczba | kod (`u16`), flagi (`u8`), argument (`i32`) |
| 12+7n | znacznik, podpis | 2 B + 8 B | najwyżej **50 B** |

- **Kod** to zwykły kod wyniku jako liczba: `S0201` = 201, `E2504` = 2504 (kody `S` poniżej 1000). Może to być
  własny kod typu węzła ([9](#9-części-zarezerwowane)). Wszystkie wpisy wiadomości mają jej priorytet.
- **Flagi:** bit 0 = **stan się skończył** (koniec stanu z początkiem i końcem, np. za gorąco: ten sam kod drugi raz,
  z flagą). Bity 1–7 zarezerwowane: nadawca wpisuje 0, odbiorca je pomija.
- **Argument** zależy od kodu. Kody węzła Imp Lab:

  | Kod | Znaczenie | Argument |
  |---|---|---|
  | `S0201` | węzeł wystartował | przyczyna startu (niżej) |
  | `E2501` | restart przez watchdog | przyczyna startu |
  | `E2502` | restart po awarii | przyczyna startu |
  | `E2503` | restart przy niskim napięciu | przyczyna startu |
  | `E2504` | za gorąco (początek i koniec) | temperatura układu w dziesiątych częściach °C |
  | `E2202` | mało pamięci (początek i koniec) | wolne bajty |
  | `E3103` | wiadomości bez potwierdzenia | liczba pominiętych przypadków od poprzedniego |
  | `S0301` | raport łącza | bajty od najmłodszego: RSSI Imp Nexus u węzła (`i8`), RSSI węzła u Imp Nexus (`i8`), wysłane (`u8`), bez odpowiedzi (`u8`) od poprzedniego raportu; węzeł wysyła raport, zanim liczby przekroczą 255 (Imp Lab: po 240 wiadomościach) |

  Przyczyna startu: 0 nieznana, 1 włączenie zasilania, 2 przycisk reset, 3 programowa, 4 watchdog, 5 awaria,
  6 niskie napięcie, 7 inna. Znaczenie i progi: [zdarzenia węzła](devices.md#imptalk-w-imp-lab). Imp Nexus
  zapisuje kod, którego nie zna, z samą liczbą (`arg=N`), więc nowe kody nie wymagają zmian w Imp Nexus.

### 6.6 Potwierdzenie (typ 6)

| Bajt | Pole | Typ | Opis |
|---|---|---|---|
| 0 | wersja | `u8` | 1 |
| 1 | typ | `u8` | 6 |
| 2 | `node_id` | `u16` | |
| 4 | licznik potwierdzanej wiadomości | `u32` | |
| 8 | RSSI | `i8` | dBm, jak Imp Nexus usłyszał tę wiadomość |
| 9 | znacznik, podpis | 2 B + 8 B | razem **19 B** |

Nie ma własnego licznika: pasuje tylko do bieżącej wiadomości węzła, której licznik nigdy się nie powtarza, więc
nagrane potwierdzenie nie pasuje do żadnej późniejszej. Węzeł przyjmuje tylko potwierdzenie z licznikiem swojej
ostatniej wiadomości.

### 6.7 Informacje o węźle (typ 7)

Węzeł wysyła je po dołączeniu i przy każdym starcie, przed odczytami. Wszystkie pola tworzą jedną **listę pól**,
którą węzeł tnie na **części** po najwyżej 31 B; każda część to osobna wiadomość z własnym licznikiem.

| Bajt | Pole | Typ | Opis |
|---|---|---|---|
| 0 | wersja | `u8` | 1 |
| 1 | typ | `u8` | 7 |
| 2 | `node_id` | `u16` | |
| 4 | licznik | `u32` | licznik węzła |
| 8 | numer części | `u8` | od 0 |
| 9 | liczba części | `u8` | 1–6 |
| 10 | dane | 1–31 B | kolejny kawałek listy pól |
| 10+n | znacznik, podpis | 2 B + 8 B | najwyżej **51 B** |

- Imp Nexus skleja części w kolejności. Część poza kolejnością odrzuca i czeka na część 0. Każda część jest
  potwierdzana; bez potwierdzenia węzeł wysyła całość ponownie przed następnymi odczytami.
- **Lista pól**: kolejno `klucz (u8) | długość (u8) | wartość`. **Nieznane klucze odbiorca pomija**, więc pola mogą
  dochodzić bez zmiany układu. Pole o złej długości albo ucięte unieważnia całą listę.

  | Klucz | Pole | Wartość | Wymagane |
  |---|---|---|---|
  | 1 | firmware | 4 B: major, minor, patch, tweak | tak |
  | 2 | kod typu węzła | tekst, zasady z [5](#5-dołączanie) | **tak** |
  | 3 | płytka | tekst, do 24 znaków, np. `xiao_esp32c6` | tak |
  | 4 | łącze | tekst, do 8 znaków, np. `BLE` | tak |
  | 5 | zasilanie | 3 B: rodzaj (`u8`, 0 sieć, 1 bateria), napięcie baterii przy starcie (`u16`, mV, 0 = brak) | tak |
  | 6 | odstęp odczytów | `u16`, sekundy | tak |
  | 7 | opis | tekst, do 64 znaków | nie |
  | 8 | build | tekst, do 40 znaków, np. identyfikator z gita `0123456789ab-dirty` | nie |

  Teksty: litery, cyfry, spacja i `_ . - / + ( ) %` (bez przecinka i cudzysłowu, bo trafiają do plików CSV).
  Nadawca wysyła wszystkie pola wymagane. Odbiorca odrzuca listę tylko bez kodu typu (klucz 2); brakujące
  pozostałe pola mają 0 albo pusty tekst.
- Kod typu z informacji (podpisany) obowiązuje, gdy różni się od kodu z prośby o dołączenie (niepodpisanej).
- Teksty własnych kodów typu węzła nie są przesyłane: są w tabeli typu węzła
  ([kody](codes.md#8-kody-własne-i-rozszerzenia)).

## 7. Zachowanie stron

- **Licznik węzła** (`u32`) rośnie o 1 przy każdej wiadomości węzła (typy 1, 4, 5, 7) i **nigdy się nie
  powtarza**, także po restarcie i utracie zasilania: węzeł zapisuje go we flashu z wyprzedzeniem (Imp Lab: co 32)
  i po starcie zaczyna za zapisaną wartością. Pominięte numery są dopuszczalne.
- **Imp Nexus** przyjmuje wiadomość węzła tylko z licznikiem **większym** niż ostatni przyjęty od tego węzła (jeden
  licznik dla wszystkich typów).
- **Po dołączeniu** (nowy klucz) oba liczniki zaczynają od nowa: pierwsza wiadomość węzła ma licznik **1**
  (licznik 0 Imp Nexus uzna za powtórzenie), pierwsze polecenie Imp Nexus też **1**, a węzeł zapomina licznik ostatniego
  polecenia poprzedniej pary.
- **Akceptowane ryzyko (Imp Lab):** Imp Nexus zapisuje ostatni przyjęty licznik węzła we flashu co 32 wiadomości, żeby
  nie zużywać flasha, więc po restarcie Imp Nexus najwyżej 32 nagrane wcześniej wiadomości węzła mogą zostać przyjęte
  ponownie. Wymaga to nagrania wiadomości i restartu Imp Nexus.
- **Okno odbioru.** Po każdej wiadomości, która czeka na odpowiedź (odczyty, zdarzenia, część informacji), węzeł
  słucha odpowiedzi Imp Nexus: potwierdzenia albo polecenia. Imp Lab: okno 1 s, Imp Nexus nadaje odpowiedź przez ten sam
  czas.
  - Bez odpowiedzi węzeł słucha ponownie: najwyżej **3 okna** z losową przerwą 0,5–2 s.
  - Po potwierdzeniu węzeł **przestaje nadawać** wiadomość; bez niego nadaje ją dalej aż do następnej.
  - Imp Nexus odpowiada ponownie na powtórzenie, które słyszy, gdy jego poprzednia odpowiedź już zeszła z eteru:
    najwyżej **3 razy** na wiadomość, niczego nie zapisując drugi raz.
- **Polecenia.** Imp Nexus trzyma jedno oczekujące polecenie na węzeł i nadaje je w oknie odbioru po wiadomości
  węzła, ponawiając przy kolejnych wiadomościach i ich powtórzeniach (Imp Lab: najwyżej 10 wysłań, potem `E3101`).
- **Kolejność wysyłania węzła** przed odczytami: informacje o węźle (gdy należne), raport łącza i inne
  zdarzenia z kolejki (najwyższy priorytet najpierw), potem odczyty. Zdarzenie krytyczne wychodzi od razu.
- **Czego odbiorca nie przyjmuje i co robi:**

  | Wiadomość | Imp Nexus | Węzeł |
  |---|---|---|
  | inna wersja, nieznany typ albo zła długość | pomija po cichu (nie wiadomo jeszcze, czyja jest) | pomija |
  | znany typ i długość, złe pola | pomija (jeden wpis w logu na węzeł) | pomija |
  | typ niezadeklarowany przy dołączaniu | pomija (jeden wpis w logu na węzeł) | — |
  | cudzy znacznik | pomija po cichu | pomija po cichu |
  | zły podpis | `E3901` (raz na godzinę na węzeł, potem `repeats`) | pomija |
  | licznik nie większy niż ostatni | `E3902` (jak wyżej); powtórzenie tej samej wiadomości przez węzeł nie jest zgłaszane | polecenie: ta sama odpowiedź albo pominięcie |

## 8. Łącza

ImpTalk 1 ma jedno łącze: BLE.

### 8.1 BLE

- **Usługa ImpTalk** i jej charakterystyki mają stałe UUID, wylosowane raz (UUID w wersji 4):

  | | UUID |
  |---|---|
  | usługa ImpTalk (też w Service Data każdej wiadomości) | `9d2c641c-0000-447b-a1c1-5e9bc690641c` |
  | `JOIN_INFO` (odczyt) | `9d2c641c-0001-447b-a1c1-5e9bc690641c` |
  | `JOIN_SET` (zapis) | `9d2c641c-0002-447b-a1c1-5e9bc690641c` |

- **Wiadomości** idą w **extended advertising** (BLE 5) jako jeden wpis **Service Data – 128-bit UUID** (typ AD
  `0x21`):

  ```text
  długość AD (1) | 0x21 | UUID usługi (16, little endian) | długość (1) | wiadomość | długość (1) | wiadomość ...
  ```

  - Bajty UUID w eterze idą od końca: `1c 64 90 c6 9b 5e c1 a1 7b 44 00 00 1c 64 2c 9d`.
  - Długość wiadomości 0 albo sięgająca za koniec wpisu = reszta wpisu uszkodzona (wiadomości przed nią są ważne,
    każda jest podpisana).
- **Węzeł** nadaje **jedną** wiadomość na wpis. Prośbę o dołączenie nadaje w rozgłaszaniu, z którym można się połączyć;
  pozostałe wiadomości w rozgłaszaniu bez połączeń (Imp Lab: odstęp 100–150 ms), powtarzając bieżącą wiadomość do
  potwierdzenia albo do następnej.
- **Imp Nexus** nadaje odpowiedzi (potwierdzenia, polecenia) dla wielu węzłów w **jednym** wpisie; węzeł bierze wiadomość
  ze swoim `node_id`. Dane wpisu Imp Nexus mają najwyżej **227 B**, żeby całe rozgłaszanie zmieściło się w 229 B, które
  węzeł Imp Lab domyślnie odbiera: 8 poleceń albo 10 potwierdzeń naraz. Odpowiedź, która się nie mieści, czeka.
- **Okno odbioru** węzła to pasywne skanowanie.
- **Dołączanie:** połączenie GATT jak w [5](#5-dołączanie); Imp Nexus jest stroną centralną, węzeł peryferyjną.

## 9. Części zarezerwowane

| Co | Używane | Zarezerwowane |
|---|---|---|
| typ wiadomości | 1–7 | 8–127 przyszłe typy wspólne; 128–254 własne typy typów węzłów; 0 i 255 nieużywane |
| kod polecenia | 1–3 | 4–255 |
| klucz pola informacji o węźle | 1–8 | 9–255 (nieznane są pomijane) |
| flagi wpisu zdarzenia | bit 0 | bity 1–7 (nadawca 0, odbiorca pomija) |
| priorytet zdarzeń | 0–2 | 3–255 (wiadomość odrzucana) |
| przyczyna startu | 0–7 | 8–255 (Imp Nexus pokazuje jako nieznaną) |
| kody własne typu węzła | `E28xx`, `S08xx`, `E2950`–`E2999` | ([kody](codes.md#8-kody-własne-i-rozszerzenia)) |

## 10. Wersja i zgodność

- Numer w pierwszym bajcie każdej wiadomości i w danych dołączenia to wersja ImpTalk. Rośnie **tylko przy
  zmianie niezgodnej**, której stara strona nie zrozumie. Zgodne rozszerzenia nie zmieniają wersji: nowe pole
  informacji o węźle, nowy kod zdarzenia albo polecenia, nowy typ z zakresu zarezerwowanego, nowe łącze.
- Imp Nexus obsługuje każdy węzeł, który mówi obsługiwaną wersją, niezależnie od numeru firmware'u węzła
  ([zasady wersji](architecture.md#wersje-firmwareu-protokołu-i-wydania)).
- ImpTalk 1 to wersja wydana z Imp Lab 0.1.0. Każda niezgodna zmiana podbija wersję i ma opisane zasady
  zgodności.

## 11. Wektory testowe

Wektory wyliczyła niezależna implementacja w czystym Pythonie, napisana z opisu formatu
([`scripts/imptalk-vectors.py`](../scripts/imptalk-vectors.py)); kod Imp Lab musi dać dokładnie te same bajty
(test `test_vectors` w `tests/lib/imptalk`). Własna implementacja jest zgodna, gdy też je daje. Bajty w hex,
w kolejności wysyłania.

**Dane wejściowe.** Klucze prywatne z RFC 7748, rozdział 6.1 (Alice to Imp Nexus, Bob to węzeł); przy prawdziwym
dołączaniu klucze są za każdym razem nowe.

```text
klucz prywatny Imp Nexus   77076d0a7318a57d3c16c17251b26645df4c2f87ebc0992ab177fba51db92c2a
klucz publiczny Imp Nexus  8520f0098930a754748b7ddcb43ef75a0dbf3a0d26381af4eba4a98eaa9b4e6a
klucz prywatny węzła     5dab087e624a8a4b79e17f8b83800ee66f3bb1292618b6fd1c2f8b27ff88e0eb
klucz publiczny węzła    de9edb7d7b7dc1b4d35b61c2ece435373f8343c85b78674dadfc7e146f882b4f
node_uuid                315caf816c1e4a2b9d3f0123456789ab   (315caf81-6c1e-4a2b-9d3f-0123456789ab)
```

**Klucz i znacznik pary:**

```text
klucz pary     1f67de6a5bfebf4bf2c7f69069dda6e2929d4eedc0d41772aebc02783aaefceb
znacznik pary  3722
```

**Wiadomości** (węzeł 3):

| Wiadomość | Dane | Bajty |
|---|---|---|
| 1 odczyty (33 B) | licznik 70000, `age_s` 5, czujnik 0: wielkość 0 = 2137, wielkość 1 = −482 | `010103007011010005000200005908000000011efeffff37229e270399b304e4ea` |
| 1 odczyty z błędem (27 B) | licznik 70001, czujnik 1: wielkość 255 = 1201 (`E1201`) | `010103007111010000000101ffb104000037228fed835d6629f4fc` |
| 2 prośba o dołączenie (25 B) | `node_uuid` jak wyżej, `IL-TH1` | `0102315caf816c1e4a2b9d3f0123456789ab06494c2d544831` |
| 3 polecenie (23 B) | licznik Imp Nexus 7, `set_interval` 60 | `0103030007000000023c0000003722ee064abe534ffe4e` |
| 4 status (40 B) | licznik 70002, polecenie 7 wykonane, firmware 0.1.0.0, czas pracy 3600 s, odstęp 60 s, sieć, RSSI −60, bez błędu | `010403007211010007000000000000010000100e00003c00000000c4000037226ceeea430d2913a9` |
| 5 zdarzenia (36 B) | licznik 70003, `age_s` 12, priorytet wysoki: `S0201` argument 1; `E2504` koniec, argument 701 | `01050300731101000c000102c9000001000000c80901bd0200003722d6f012671c16a8d1` |
| 6 potwierdzenie (19 B) | wiadomość 70000, RSSI −63 | `0106030070110100c137221623c16f83c3b5aa` |

**Informacje o węźle:** firmware 0.1.0.0, `IL-TH1`, `xiao_esp32c6`, `BLE`, sieć, odstęp 10 s, opis
`temperature and humidity (AHT10)`.

```text
lista pól (76 B)
  0104000100000206494c2d544831030c7869616f5f657370333263360403424c45050300000006020a0007207465
  6d706572617475726520616e642068756d69646974792028414854313029
część 0 (51 B), licznik 70004
  010703007411010000030104000100000206494c2d544831030c7869616f5f6573703332633604034237220497b5f9ef76d1a9
część 1 (51 B), licznik 70005
  010703007511010001034c45050300000006020a00072074656d706572617475726520616e6420687537221063ea6b768d535a
część 2 (34 B), licznik 70006
  010703007611010002036d6964697479202841485431302937229e2745e0a90971f9
```

**Dołączanie:** `JOIN_INFO` (typy 1, 4, 5, 7, klucz węzła, `node_uuid`, lista wielkości IL-TH1) i `JOIN_SET`
(klucz Imp Nexus, `node_id` 3).

```text
JOIN_INFO (144 B)
  010401040507de9edb7d7b7dc1b4d35b61c2ece435373f8343c85b78674dadfc7e146f882b4f315caf816c1e4a2b9d
  3f0123456789ab693263302d33383a41485431302f74656d70657261747572652f323b693263302d33382f72656c
  61746976655f68756d69646974792f313b7379732f6d63755f74656d70657261747572652f313b7379732f757074
  696d652f30
JOIN_SET (34 B)
  8520f0098930a754748b7ddcb43ef75a0dbf3a0d26381af4eba4a98eaa9b4e6a0300
```

**BLE.** Wpis węzła z odczytami jak wyżej; wpis Imp Nexus z potwierdzeniem i poleceniem jak wyżej (dwie wiadomości
dla pokazania układu: jednemu węzłowi Imp Nexus wysyła samo polecenie, bo ono też potwierdza).

```text
wpis węzła (50 B)
  1c6490c69b5ec1a17b4400001c642c9d21010103007011010005000200005908000000011efeffff37229e270399b3
  04e4ea
wpis Imp Nexus (60 B)
  1c6490c69b5ec1a17b4400001c642c9d130106030070110100c137221623c16f83c3b5aa170103030007000000023c
  0000003722ee064abe534ffe4e
cała struktura AD Imp Nexus (62 B)
  3d211c6490c69b5ec1a17b4400001c642c9d130106030070110100c137221623c16f83c3b5aa1701030300070000
  00023c0000003722ee064abe534ffe4e
```

Długie ciągi są podzielone na wiersze tylko dla czytelności.
