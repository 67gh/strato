# Hollow Knight — diagnostic des saccades sur Galaxy A15 — 21 décembre 2026

## Appareil et build testés

- Samsung Galaxy A15 (`SM-A155F`), MediaTek MT6789 (Helio G99), 8 threads CPU,
  GPU Mali-G57 MC2, 4 Go de RAM, écran 1080x2340 à 60 Hz, Android 17 (SDK 37).
- Strato `v2026.10.05-ffb10155-master-47a6e3e31ef8`, commit
  `47a6e3e31ef8592b7f1a470f3f2c6c8f3a51473f`, build débuggable.
- Session analysée : `1797882714068-22763-368b02a1` (PID 22763), Hollow Knight,
  du 21/12/2026 20:51:54 au 21/12/2026 21:00:50 heure locale (WAT, UTC+1).
  L'émulation est ensuite tuée par le système à 21:00:50.

## Mesures de la session

`performance_summary.json` et `timeline.jsonl` (537 échantillons sur 536 s) :

- FPS moyens 32,4 (médiane 27, min 0, max 61,9) ; p5 = 18,0 ; p10 = 20,9 ;
  p25 = 25 ; p50 = 27 ; p75 = 40,0 ; p90 = 56,9 ; p95 = 60.
- Répartition du temps : < 15 FPS : 15 s ; 15–25 : 106 s ; 25–35 : 262 s ;
  35–45 : 49 s ; >= 45 : 100 s.
- CPU de l'émulateur : moyenne 236 % d'un cœur (max 325,5 %), RSS 452–1020 Mio
  (médiane ~690 Mio), 37 à 109 threads hôtes.
- Évolution : ~60 FPS pendant le menu, le titre et le chargement jusqu'à ~90 s
  (avec une chute ponctuelle à 0–5 FPS pendant le chargement) ; le gameplay
  commence vers 140–180 s autour de 40–50 FPS, puis se dégrade progressivement
  à 25–30 FPS (240–300 s) avec des pics descendants à 12–18 FPS en fin de
  session. Dernières 60 s : moyenne 23,8 FPS (médiane 26, min 8).

Extrait des buckets de `performance_summary.json` : intervalle de frame
n = 17123, total 524,3 s, p50 <= 33,6 ms, p95/p99 <= 134,2 ms ; compilation
shader 460 échantillons / 105 ms cumulés ; pipelines 233 / 1,24 s cumulés ;
attente de fence 0 ; IPC 226 744 / 27,6 s cumulés ; SVC 2 833 612 /
4 613,8 s cumulés.

## Causes identifiées

### 1. Trace native de diagnostic active pendant toute la session (cause logicielle majeure)

La préférence `diagnostic_native_trace` est activée par défaut :
`diagnostic_options.cfg` vaut `0 1 1` (validation désactivée, capture shaders
activée, trace native activée).

- `session_trace_status.json` : budget de 32 Mio atteint avec seulement
  187 246 événements écrits (`attempted_bytes` = 33 554 351), mais le compteur
  continue pendant toute la session :
  - `queue_drops` = 208 188 073
  - `producer_contention_drops` = 35 231 182
  - `budget_drops` = 16 445 281
  - `known_loss` = true
- `recorder_status.json` : 222 470 338 événements générés au total,
  34 973 777 perdus, sur environ 402 s.
- `session_trace.jsonl` ne couvre que les frames 0–114 (chargement/titre),
  dominé par `gpu_method` (48 858 entrées) et les événements `svc_*` /
  `native_call_*`. Le budget de 32 Mio était donc déjà épuisé pendant le
  chargement, mais l'instrumentation est restée active tout le gameplay.
- `flight_recorder.jsonl` (10 240 événements) ne couvre que 155 ms en fin de
  session : `gpu_method` 5002, `gpu_method_batch` 1525, `gpu_method_full` 692,
  nombreux `svc_*` / `svc_result`, `draw_attempt` 38.
- Mécanisme : dans `diagnostic_recorder.cpp`, `Event()` prend un spinlock global
  `ringLock` pour chaque événement accepté et recopie une entrée d'environ
  256 octets avec `clock_gettime` et `gettid`, même lorsque le budget de trace
  est épuisé. `gpfifo.cpp` émet des événements `gpu_method*` pour chaque méthode
  GPU tant que `SessionTraceEnabled()` est vrai ; `nce.cpp` émet 8 événements
  `svc_*` par SVC (et `BeginActivity`/`EndActivity` en ajoutent 2) tant que la
  trace est active. Comme `traceEnabled` restait vrai, ce coût a été payé sur
  toute la durée de la session, alors que plus aucun événement de trace ne
  pouvait être conservé.
- Le watchdog (126 relevés, dont 52 avec détail CPU par thread) montre la charge résiduelle : `GPFIFO` ~45,7 % d'un
  cœur en moyenne (max 80 %), `HOS-6` 39,1 %, `HOS-1` 29,4 %, `HOS-25` 22,3 %,
  `EmuMain` 20,0 %, `mulationProcess` 15,3 %, `HOS-27` 14,0 %,
  `mali-cmar-backend` 12,0 %, `Sky-CmdRecord` 7,5 %, `Sky-Present` 4,3 %.

Le GC Java a été vérifié dans `logcat.log` : GC concurrentes toutes les quelques
secondes, tas de 11–12 Mo, pauses d'environ 1 ms, total 70–187 ms. Ce n'est pas
la cause principale.

### 2. Bridage thermique / batterie faible (cause matérielle majeure)

Pendant le gameplay, `hk_perf_samples.log` montre :

- batterie à 6 %, en charge (`Charging`), courant +573 à +865 mA,
  température batterie ~38,9 °C, température AP ~89–91 °C ;
- POWERHAL bloque le GPU au minimum : `GPU-OPP Index: 37, Freq: 390000`,
  `CeilingIndex: 37, Limiter: 10` avec `FloorIndex: 37`, soit un plafond de
  390 MHz (la fréquence GPU la plus basse) pendant tout le gameplay.

Au repos et une fois l'émulation arrêtée (batterie 6–9 %, en charge), le
bridage disparaît (`CeilingIndex: 0, Limiter: 0, Priority: 9`) et le GPU reste
au repos à 390 MHz (fréquence minimale inactive). La limite POWERHAL observée
en jeu est donc liée à l'état batterie/thermique très dégradé (6 %, 39 °C
batterie, > 89 °C AP), pas à une limite permanente du noyau.

Cette combinaison (GPU plafonné au minimum + instrumentation de trace active)
explique la dégradation progressive : même avec un GPU non bridé, le trace
maintient plus de deux cœurs de CPU occupés par l'émulation et le polling
diagnostic.

### 3. Pression mémoire et mort de l'émulation en fin de session

`dumpsys activity exit-info org.stratoemu.strato` et les journaux système
montrent :

- `:emulationProcess` PID 22763 (RSS 628 Mio, PSS 725 Mio) :
  `reason=3 (LOW_MEMORY)` à 21:00:50.778 ;
- PID 6972 : `LOW_MEMORY` à 20:48:22.419 ;
- PID 3943 : `SIGNALED status=9` à 20:39:03 ;
- `lmkd` est actif (`init.svc.lmkd: running`, `persist.sys.lmk.reportkills=true`),
  la mémoire disponible est sous pression avec ~0,7–1 Go consommé par
  l'émulation sur 4 Go de RAM ; plusieurs processus système (dont clavier,
  services Samsung/Google/Facebook) sont tués par `am_low_memory` à 21:00:40–50.
- Un `PipRemoveHandler` termine la sortie PiP à 21:02:03 après la mort de
  l'émulation ; `org.stratoemu.strato.MainActivity` redémarre à 21:02:04.

Ce phénomène n'explique pas les saccades tant que le processus vit, mais il
explique l'arrêt brutal de la session à 21:00:50 et la perte de la fin des
journaux (`logcat.log` s'arrête à 21:00:50, sans lignes BufferQueueProducer).

### 4. Réglages Strato actifs pendant le test

`settings.json` : `isDocked=true` (rendu 1080p docké), `forceTripleBuffering=true`,
`disableFrameThrottling=false`, `executorSlotCountScale=4` (défaut 6),
`executorFlushThreshold=256`, `gpuDriver=""` (pilote Mali système, PanVK
présent mais non sélectionné), `validationLayer=false`, `logLevel=2`.

Ces réglages aggravent la charge (surtout le rendu 1080p docké et la trace) mais
n'ont pas été testés isolément dans cette session.

## Correctif appliqué dans le code

Commit `43f360be` (ex-`02f9210b`, rebasé sur `47a6e3e3` puis poussé sur
`origin/master`) — « Stop diagnostic session trace after 32 MiB budget »
(`app/src/main/cpp/skyline/common/diagnostic_recorder.cpp`) :

- `traceEnabled` devient atomique et `traceRequested` / `traceBudgetExhausted`
  sont distingués.
- Dans `DrainTrace()`, dès que le budget de 32 Mio est atteint (ou qu'une entrée
  ne tient plus dans le budget restant), la trace est désactivée pour le reste
  de la session : plus aucun événement n'est mis en file dans `traceQueue` par
  `Event()`, et `SessionTraceEnabled()` renvoie false, ce qui coupe les
  événements `gpu_method*` et `svc_*` coûteux dans `gpfifo.cpp` et `nce.cpp`.
- Le pompage périodique de 250 ms s'arrête immédiatement quand la trace est
  inactive (après écriture unique de `session_trace_status.json`).
- `session_trace_status.json` expose désormais `active` et `budget_exhausted`
  en plus des compteurs existants.
- La capture des shaders, les rings flight recorder, la timeline et le watchdog
  restent inchangés.
- Vérification locale : compilation syntaxique `clang++ -std=c++20 -Wall -Wextra`
  propre (seul l'avertissement préexistant `resource` non utilisé subsiste).
  La suite hôte `tools/diagnostics_tests/run.py` passe intégralement (build
  recorder, runtime recorder, flood IPC, JSON/corrélation/compteurs/mappings,
  crash, inspection hors ligne, layouts/chaînes XML) après adaptation locale
  des options de liaison PIE propres à Android ; Vulkan reste simulé, aucun
  APK ni GPU Android n'est compilé/exécuté par ce test. Le build APK nécessite
  la CI GitHub Actions (pas de NDK/Gradle local).

## Validation A/B sur téléphone réel

APK installé encore sans le correctif : l'A/B a donc été fait en basculant
`diagnostic_native_trace` dans les préférences Strato (app arrêtée), ce qui
permet d'isoler le coût de la trace native.

| Session | Trace native | Durée mesurée | FPS moyen / médian | CPU moyen (1 cœur) | RSS max | GPU observé |
|---|---|---|---|---|---|---|
| Référence `1797882714068-22763-368b02a1` | activée (`0 1 1`) | 536 s | 32,4 / 27 | 236 % | 1020 Mio | 390 MHz (bridé) |
| A/B trace OFF `1797885211748-27898-37152bb0` | désactivée (`0 1 0`) | 260 s | 46,7 / 50 | 216 % | 1018 Mio | 767–846 MHz |
| A/B trace ON `1797885521257-5460-fcba4e88` | activée (`0 1 1`) | ~345 s | ~27–31 en jeu | 265–300 % | 947 Mio | 441 → 390 MHz |

Détails :

- **Trace OFF** : `session_trace.jsonl` vide (0 octet), `session_trace_status`
  `enabled=false`, `written_events=0`, `queue_drops=0`, `budget_drops=0`.
  FPS par tranches de 30 s : 47, 49, 55, 50, 47, 44, 43, 45, puis 38 en fin de
  session. CPU moyen 216 % (max 411 %). Le sampler montre le GPU entre 767 et
  846 MHz (`ceil=12:10`), AP ~88,75–90,5 °C, batterie ~21 %.
- **Trace ON** : budget 32 Mio déjà épuisé vers 86 s (`written_events=188 203`,
  `queue_drops=38 400 721`, `producer_contention_drops=8 808 843`,
  `budget_drops=4 556 724`), pourtant la collecte continue comme le montrent
  les compteurs en croissance ; ~31 FPS sur l'écran de sélection de profil
  (peu gourmand GPU) avec CPU ~265–300 %. Le sampler montre un bridage
  thermique plus sévère pendant cette session : GPU 441 puis 390 MHz
  (`ceil=35:10` puis `37:10`), AP 89,25 → 92,75 °C, batterie 39,3 °C.
  Le processus `:emulationProcess` est de nouveau tué en `LOW_MEMORY` au
  force-stop (PSS 772 Mo).
- **Limite de l'A/B** : la session trace ON a démarré avec le téléphone déjà
  chaud, donc son GPU était plafonné plus bas (390–441 MHz contre 767–846 MHz).
  Une partie de l'écart FPS est donc aussi d'origine thermique. En revanche,
  l'écart de charge CPU (~216 % contre 265–300 %) et les ~31 FPS en trace ON
  contre ~50 en trace OFF sur l'écran de sélection (faible charge GPU)
  confirment le surcoût propre à la trace, cohérent avec les compteurs
  d'événements et le watchdog (`GPFIFO` ~46 % d'un cœur).
- Batterie ~23 % en charge, AP ~92 °C en fin de test ; préférence
  `diagnostic_native_trace=false` laissée sur l'appareil en attendant l'APK
  corrigé (sauvegarde d'origine dans `prefs_backup_before_hk_ab.xml`).
- Le build CI du commit `43f360be` a été déclenché par le push sur `master`.
