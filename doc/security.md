# Imp Lab — bezpieczeństwo

*[English version](security.en.md)*

> Część [architektury](architecture.md).

## Założenia

- **Bezpieczeństwo jest wyjątkiem od zasady KISS** — nie jest upraszczane kosztem ochrony, ale też nie jest
  komplikowane: sprawdzone standardy (TLS, HMAC, X25519), implementacje z Zephyr (mbedTLS / PSA Crypto), **żadnej
  własnej kryptografii**, każdy mechanizm odpowiada na konkretne zagrożenie.
- **Kod jest publiczny, więc w firmware nie ma żadnych wspólnych sekretów.** Sekrety urządzenia powstają na nim
  (klucze, UUID).
- **Dane na urządzeniu należą do użytkownika**: Imp Nexus nie usuwa ich sam i nie ma zdalnej operacji usuwania.
- **W logach i zdarzeniach nigdy nie ma danych wrażliwych**: PIN-u, hasła, klucza API ani żadnego sekretu.
  Zapisywane jest tylko, że coś się stało, np. „błędny PIN”, „błędne hasło”, bez wpisanej wartości. Logi i zdarzenia
  leżą na karcie, którą każdy może wyjąć, i pokazuje je ekran *Logs*.
- **Fizyczny dostęp do urządzenia:** flash nie jest szyfrowana. Osoba z dostępem do płytki może odczytać:
  - hasło Wi-Fi, zapisane bez szyfrowania, bo jest potrzebne do łączenia,
  - hasło własnej sieci (dodatek), też zapisane bez szyfrowania,
  - klucz prywatny certyfikatu strony lokalnej (dodatek),
  - klucze ImpTalk węzłów (na Imp Nexus i na węźle); z nimi da się podrobić odczyty węzła albo polecenia Imp Nexus,
  - hash PIN-u z solą; krótki PIN da się z niego odgadnąć próbując wszystkich kombinacji.

  Na samym urządzeniu przed zgadywaniem chroni blokada po błędnych próbach.

## Mechanizmy na urządzeniu

| Obszar | Mechanizm |
|---|---|
| Sekrety | przechowywane w podsystemie `settings`; zapis odporny na utratę zasilania; nigdy nie logowane ani wyświetlane |
| Ustawienia | chronione PIN-em (ten sam PIN loguje do lokalnej strony): 4–8 cyfr, opcjonalny (brak domyślnego). We flash tylko sól (16 B) i hash PBKDF2-HMAC-SHA256 (4000 iteracji), porównywany w stałym czasie. Po każdych 3 błędach przerwa od 30 s, dwa razy dłuższa przy każdej kolejnej serii, do 1 h. Licznik błędów jest we flash ([ustawienia i PIN](devices.md#ustawienia-i-pin)) |
| Wi-Fi | hasło we flash bez szyfrowania, nigdy niewyświetlane po zapisaniu ani niezapisywane w logach; nazwa sieci (SSID) też nie trafia do logów ani zdarzeń (zdradza miejsce urządzenia); *Off* = brak połączenia, prób i skanowania. Własna sieć (dodatek): WPA2-Personal, bo WPA3 w sterowniku ESP32 wymaga jego szyfrowania przez mbedTLS i więcej RAM-u; hasło 12 znaków losowanych na Imp Nexus (generator PSA, losowanie z odrzucaniem, 56 znaków, około 70 bitów), we flash bez szyfrowania jak hasło Wi-Fi, pokazywane tylko na ekranie Wi-Fi za PIN-em, nigdy w logach i zdarzeniach; *New password* odcina dołączone urządzenia; sieć zamknięta: Imp Nexus nie przekazuje ruchu dalej i nie ogłasza bramy, więc ani on, ani urządzenia przez niego nie wychodzą do internetu; w zdarzeniach tylko liczba urządzeń, bez adresów MAC (adresy dołączonych urządzeń są tylko w RAM, żeby liczyć je poprawnie, i znikają po wyłączeniu sieci) ([Wi-Fi](devices.md#wi-fi)) |
| Strona lokalna | dodatek firmware'u (`web.conf`), domyślnie poza buildem; tylko HTTPS (TLS 1.2 i 1.3, ECDHE-ECDSA z AES-128-GCM); certyfikat self-signed tworzony na Imp Nexus, klucz ECDSA P-256 we flash bez szyfrowania (jak hasło Wi-Fi), nigdy w logach, zdarzeniach ani na karcie; odcisk SHA-256 na ekranie i w logu przy starcie strony (bez ekranu tylko tam) do porównania z przeglądarką; nowy certyfikat tylko na żądanie, z PIN-em (zdarzenie `web_certificate`). Logowanie PIN-em Imp Nexus z blokadą jak na ekranie; błędny PIN to zdarzenie `pin_wrong E6901 attempt=N by=web ip=…`. Sesja: losowy token 32 B w ciasteczku `Secure; HttpOnly; SameSite=Strict`, porównywany w stałym czasie, nigdy w logach. Jedna sesja naraz: inne urządzenie dostaje odmowę (`web_busy E6903 ip=…`, najwyżej raz na minutę z jednego adresu), a jego PIN nie jest nawet sprawdzany; zmiana PIN-u kończy sesję. Pobierać można tylko pliki z listy (ścisłe ścieżki, inne dają 404); wersja firmware dopiero po zalogowaniu. Ustawienia na stronie: każda zmiana musi mieć nagłówek `X-Implab: 1`, którego strona innej witryny nie może dodać (CORS), więc nie zmieni ustawień przez przeglądarkę w sieci Imp Nexus, także bez PIN-u; hasła są tylko zapisywane, nigdy odsyłane; usunięcie PIN-u wymaga `pin_remove=yes` ([komunikacja](communication.md#endpointy)). Bez PIN-u tryb otwarty: potwierdzenie przy włączeniu, stałe ostrzeżenie na liście Warnings i baner na stronie (`web_enabled E6904 auth=none`). Jedno połączenie naraz; domyślnie wyłączona, bez ekranu zawsze włączona (`CONFIG_IMPLAB_WEB_ALWAYS_ON`), przy Wi-Fi *Off* nieosiągalna. Klient, który przestaje odbierać (przeglądarka w tle, telefon, który zniknął), nie blokuje strony innym: połączenie bez postępu wysyłania przez `CONFIG_IMPLAB_WEB_SEND_TIMEOUT_S` (15 s) jest zamykane; wolny klient, który odbiera, zostaje (test `test_stalled_client` w [`tests/lib/web`](../tests/lib/web/)). **Akceptowane ryzyko:** uzgadnianie TLS nowego połączenia trzyma serwer do 10 s (`NET_SOCKETS_TLS_CONNECT_TIMEOUT`), więc ktoś w sieci Imp Nexus, kto otwiera połączenia i nic nie wysyła, może spowalniać stronę; wymaga to dostępu do tej sieci (we własnej sieci jej hasła). **Ograniczenie:** Imp Nexus nie sprawdza dat certyfikatów (`CONFIG_MBEDTLS_HAVE_TIME_DATE` wyłączone): dla strony bez znaczenia ([strona lokalna](devices.md#strona-lokalna)) |
| Tryb konfiguracji | tylko Imp Nexus bez ekranu (`CONFIG_IMPLAB_SETUP`); BOOT przytrzymany przez 5 s w czasie pracy: otwarta sieć `implab-xxxx-setup` (inna nazwa niż własna sieć z hasłem) i ustawienia strony (Wi-Fi, PIN) bez logowania przez 10 minut, bez plików karty; zapisane Wi-Fi zostaje, dopóki użytkownik czegoś nie zapisze; koniec po *Finish*, po czasie albo przy restarcie; zdarzenia `setup_started by=boot` i `setup_ended reason=saved\|timeout` w dzienniku bezpieczeństwa; dioda miga wtedy wzorem trybu ([pierwsza konfiguracja](devices.md#pierwsza-konfiguracja)). Fizyczny dostęp do przycisku oznacza właściciela: tak wraca się też po zapomnianym PIN-ie. **Akceptowane ryzyko:** przez te 10 minut każdy w zasięgu może dołączyć do otwartej sieci i zmienić Wi-Fi albo PIN bez logowania (także podsłuchać ruch sieci, ale strona i tak idzie przez HTTPS); ogranicza to fizyczny dostęp, widoczna dioda i koniec po *Finish* albo po czasie |
| Klienci lokalni | PIN Imp Nexus na lokalnej stronie (wyżej) |
| Operacje wrażliwe | z ekranu ([ustawienia i PIN](devices.md#ustawienia-i-pin)); na stronie lokalnej tylko ustawienia Wi-Fi i PIN, z tym samym logowaniem (wyżej) |
| Węzły | wiadomości podpisane kluczem ustalonym przy dołączaniu (X25519 + HKDF-SHA256, HMAC-SHA256 obcięty do 8 B) i przyjmowane tylko z rosnącym licznikiem; polecenia Imp Nexus do węzła tak samo (podpis kluczem węzła, licznik Imp Nexus we flash), więc nagranego polecenia nie da się powtórzyć; odrzucone podpisy i odtworzone wiadomości mają kody `E3901` i `E3902` (zdarzenie `node_refused`), a znacznik pary oddziela wiadomości cudzych węzłów od podejrzanych; klucze nigdy w logach, zdarzeniach ani plikach. **Akceptowane ryzyko:** w czasie 2-minutowego okna dołączania inne urządzenie w zasięgu może podać się za węzeł; wymaga to otwartego okna, wybrania go przez użytkownika na ekranie i bliskości. **Akceptowane ryzyko:** Imp Nexus zapisuje ostatni przyjęty licznik węzła co 32 wiadomości, więc po jego restarcie najwyżej 32 nagrane wiadomości węzła mogą zostać przyjęte ponownie; wymaga to nagrania i restartu Imp Nexus ([ImpTalk](imptalk.md#7-zachowanie-stron)). Odczyty nie są szyfrowane (temperatura i wilgotność nie są tajne) ([ImpTalk](devices.md#łącze-z-imp-nexus-imptalk), [dołączanie](devices.md#dołączanie-węzła)) |
| Aktualizacje | w 0.1.0 firmware wgrywa się tylko przez USB (zadanie **Flash**), bez zdalnej aktualizacji ([aktualizacje](firmware.md#aktualizacje-firmware)) |
| Kod firmware | kanarki stosu (`CONFIG_STACK_CANARIES`) i sprzętowa ochrona stosu, gdzie płytka ją ma (na XIAO ESP32-C6: RISC-V PMP); analiza statyczna kodu ([analiza statyczna](firmware.md#analiza-statyczna)); ostrzeżenia kompilatora jako błędy |
| Dane na karcie | nigdy automatyczne formatowanie (`CONFIG_FS_FATFS_MOUNT_MKFS=n`); Imp Nexus nie ma operacji formatowania, kartę formatuje się tylko w komputerze |
| Logi i zdarzenia | bez danych wrażliwych (wyżej); w szczegółach zdarzenia zostają tylko litery, cyfry, spacja i `_ . = : / -`, pozostałe znaki są zamieniane na `_`, więc wpis nie rozbije pliku CSV (bez przecinków, cudzysłowów i końców wierszy); test `implab.security.secrets` ([`tests/security`](../tests/security/)) przy każdym zadaniu **Test** przechodzi przez PIN, hasła Wi-Fi i własnej sieci, nazwę sieci, sesję strony i klucze węzłów i szuka ich w każdej linii logu, w zdarzeniach, w `EVENTS.CSV`, w logu dla karty i w dzienniku bezpieczeństwa we flash |
| Dziennik bezpieczeństwa | pierścień `CONFIG_IMPLAB_SECLOG_ENTRIES` wpisów (domyślnie 128, na XIAO ESP32-C6 64: mniej kluczy w ustawieniach, krótszy start) w `implab/seclog/…` ([`lib/seclog`](../lib/seclog/)); wpisy mają format 1 (z kodem zdarzenia), a wpis o innej długości (nieznany układ) nie jest czytany; zdarzenia audytowe to `boot` (z wersją firmware, więc widać też aktualizacje), `time_set`, `card_inserted`, `card_removed`, `setting_changed`, `pin_set`, `pin_removed`, `pin_wrong`, `pin_locked`, `node_joined`, `node_removed`, `web_certificate`, `web_enabled`, `web_disabled`, `web_login`, `web_logout`, `web_busy`, `web_download`, `wifi_ap_started`, `wifi_ap_joined`, `settings_newer`, `card_newer`, `node_refused`, `node_firmware` (zmiana firmware węzła), `setup_started`, `setup_ended` (tabela w [`lib/events/events.c`](../lib/events/events.c)). Do dziennika trafia też **każde zdarzenie z kodem rodzaju 9**, niezależnie od tej tabeli (złota zasada), np. `node_event E2950` od węzła. Każdy wpis trafia w chwili zdarzenia **jednocześnie** do zdarzeń na karcie (`EVENTS.CSV`, do odczytu po wyjęciu karty) i do małego dziennika we **flashu Imp Nexus** (pierścień ostatnich wpisów, z kolejnymi numerami), żeby ślad został także wtedy, gdy ktoś zabierze kartę. Dziennik we flashu przetrwa wgranie firmware i aktualizację (osobna partycja ustawień), ma własny numer formatu i nowszy firmware nigdy go nie kasuje. Zwykłe zdarzenia pracy (odczyty, ostrzeżenia progowe, cisza węzła) są tylko na karcie. Dziennik widać na ekranie (*Logs → Security*) i na stronie lokalnej (`GET /local/v1/seclog`, z PIN-em po zalogowaniu, nie w trybie konfiguracji); *Info* na stronie nie pokazuje `hw_id` (identyfikator płytki z MAC). **Akceptowane ryzyko:** osoba z fizycznym dostępem i komputerem może wymazać cały flash albo wgrać własny firmware, a z nimi dziennik |
| Kody bezpieczeństwa | zdarzenia związane z bezpieczeństwem i podejrzane zachowania mają w każdym obszarze rodzaj 9 (`Ex9xx`), więc dają się wyłowić po samym numerze, np. do alertu albo raportu; kody: `E6901` (błędny PIN), `E6902` (blokada), `E3901` (zły podpis wiadomości węzła) i `E3902` (odtworzona wiadomość), te dwa najwyżej raz na godzinę na węzeł i kod, żeby obcy nadajnik nie zapchał dziennika; tak samo `wifi_ap_joined` najwyżej raz na godzinę na urządzenie, z `repeats=K` pominiętych dołączeń ([własna sieć](devices.md#wi-fi)) ([kody](architecture.md#kody-błędów-i-poleceń)) |

## Dobre praktyki

- **Ustaw PIN i nie zostawiaj Imp Nexus bez nadzoru** w miejscu dostępnym dla obcych. Bez PIN-u każdy przy
  ekranie zmieni ustawienia, a strona jest otwarta dla każdego w sieci Imp Nexus. Osoba z fizycznym dostępem i komputerem może wymazać flash razem z dziennikiem
  bezpieczeństwa ([dziennik bezpieczeństwa](#mechanizmy-na-urządzeniu)).
- **Imp Nexus w pełni offline** (własna sieć, bez serwera): ze stroną łącz się z urządzenia, które w tym czasie nie ma
  internetu. W telefonie wyłącz dane komórkowe, w komputerze odłącz kabel i inne sieci. Sieć Imp Nexus jest zamknięta
  (bez bramy i przekazywania ruchu), więc urządzenie w niej jest wtedy odcięte od internetu tak jak Imp Nexus. To
  **dodatek** do zabezpieczeń, a nie kolejny ich poziom: hasło sieci, PIN, TLS i jedna sesja działają tak samo, także
  gdy urządzenie ma internet ([własna sieć](devices.md#wi-fi)).

## Testy bezpieczeństwa

**Automatycznie, przy każdym zadaniu Test:** brak sekretów w logach, zdarzeniach, logu dla karty i dzienniku
bezpieczeństwa we flash (`implab.security.secrets`), odrzucanie zmienionych i powtórzonych wiadomości węzłów i poleceń (`implab.lib.imptalk`,
`implab.lib.nodes`), PIN i jego blokada (`implab.lib.config`), sesja strony lokalnej (`implab.lib.web`).

**Ręcznie, przed każdym wydaniem** (i po zmianach w danym miejscu). Wynik: wszystkie punkty spełnione, a każde
odstępstwo zapisane z opisem.

1. **Logi bez sekretów, na płytce.** Z otwartym monitorem: ustaw, zmień i podaj błędny PIN; połącz Wi-Fi; włącz
   własną sieć i połącz telefon; zaloguj się na stronę; dołącz węzeł. Przeszukaj log z monitora, `EVENTS.CSV`
   i `LOG/*.LOG` z karty: nie ma cyfr PIN-u, nazwy sieci, haseł, adresów MAC telefonu ani tokenu.
2. **Blokada PIN-u.** Trzy błędne PIN-y dają przerwę 30 s, kolejne trzy 60 s. Odłącz zasilanie w czasie blokady:
   po starcie blokada trwa dalej. To samo przez stronę lokalną (`pin_wrong E6901 ... by=web`).
3. **Strona lokalna z komputera** (adres z ekranu Wi-Fi):
   - odcisk certyfikatu w przeglądarce jest taki sam jak na ekranie Imp Nexus (bez ekranu: jak w logu,
     `certificate SHA-256 …`);
   - `curl -k https://<ip>/local/v1/files` bez logowania daje odmowę, bez listy plików i wersji firmware;
   - po zalogowaniu plik spoza listy, np. `/local/v1/file?path=../FORMAT.TXT` albo `?path=%2e%2e/FORMAT.TXT`,
     daje 404;
   - `openssl s_client -connect <ip>:443 -tls1_1` nie łączy się (tylko TLS 1.2 i 1.3);
   - drugie urządzenie w czasie sesji dostaje odmowę (`web_busy E6903`), zmiana PIN-u na Imp Nexus kończy sesję.
4. **BLE z telefonu** (np. nRF Connect):
   - ogłoszenia węzła mają tylko wpis Service Data z UUID ImpTalk, bez nazwy urządzenia; jawne z założenia są kod
     typu i `node_uuid` w prośbie o dołączenie oraz wartości odczytów (podpisane, nieszyfrowane), nic więcej;
   - połączenie z węzłem poza dołączaniem: odczyt `JOIN_INFO` jest zabroniony, zapis do `JOIN_SET` odrzucony;
   - przy zamkniętym oknie dołączania Imp Nexus nie pokazuje żadnej prośby.
5. **Zanik zasilania w złej chwili:** w czasie zmiany PIN-u, dołączania węzła i zapisu na kartę. Po starcie
   ustawienia są całe, a Imp Nexus przyjmuje odczyty węzła (licznik węzła nie wraca do starszej wartości).
6. **Karta SD:** wyjęta w czasie zapisu (Imp Nexus pracuje dalej, `card_removed`); karta nowszego formatu (nic nie
   jest zapisane, `card_newer`); ręcznie zmieniona linia `EVENTS.CSV` (zła suma kontrolna) jest odrzucana przy
   odczycie.
7. **Starszy firmware na nowszych ustawieniach:** `settings_newer` w zdarzeniach, Imp Nexus działa dalej.

## Zgłaszanie podatności

Zgłoszenia przez prywatne zgłaszanie podatności na GitHubie, bez publicznych zgłoszeń i bez podawania
adresu e-mail.

Imp Lab traktuje bezpieczeństwo poważnie: urządzenia zbudowane na podstawie tego repo działają w domach i sieciach
ich użytkowników.

### Jak zgłosić

**Prosimy nie zgłaszać podatności w publicznych zgłoszeniach (issues).**

Zgłaszaj je prywatnie przez GitHub: na stronie repo otwórz **Security → Report a vulnerability**
(prywatne zgłaszanie podatności na GitHubie). Podaj:

- czego dotyczy problem (wersja firmware albo commit, płytka, komponent),
- jak go odtworzyć,
- co może dzięki niemu osiągnąć atakujący.

Odpowiedź dostaniesz najszybciej, jak to możliwe. Gdy poprawka jest gotowa, zostaje wydana, a podatność jest opisana
w komunikacie bezpieczeństwa (security advisory), z podziękowaniem dla zgłaszającego, chyba że woli pozostać anonimowy.

### Wspierane wersje

Poprawki bezpieczeństwa trafiają tylko do najnowszego wydania.
