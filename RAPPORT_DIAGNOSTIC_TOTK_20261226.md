# TotK sur Galaxy S21 — cache de compilation des étapes de shader (Strato v10)

## 1. Objet et résumé

L'utilisateur constate **2 FPS en monde ouvert** sur *The Legend of Zelda:
Tears of the Kingdom* (0100F2C0115B6000) sur Galaxy S21 Ultra (`SM-G991U1`,
Android 15, Adreno 660) avec Strato v9. L'analyse des sessions v9 du
25 décembre 2026 montre que les chutes de FPS coïncident avec la compilation de
nouveaux pipelines graphiques en cours de jeu (pic de compilation de pipelines
jusqu'à ~1 s par pipeline, CPU saturé).

Le commit `e67ce591` (« Cache compiled graphics shader stages across
pipelines ») introduit un cache en mémoire des étapes de shader compilées
(module Vulkan + métadonnées + dépendances constantes/textures) partagé entre
pipelines. Ce rapport documente le build CI v10, l'installation sur le S21 et
la **validation partielle** obtenue avant la déconnexion du téléphone.

> **Statut : validation complétée les 27–28 décembre 2026 (sections 6–8).**
> Le gain de démarrage et la réutilisation d'étapes de shader sont confirmés,
> le monde ouvert a été atteint et piloté, et les limites réelles de FPS sur
> le S21 ont été identifiées (bridage thermique matériel + surcoût des logs en
> niveau Debug + goulot CPU/GPFIFO). Les paragraphes 4.2 et 5 ci-dessous
> conservent l'état du 26/12 et sont corrigés par la section 6.

## 2. Build et installation

- Commit testé : `e67ce591` + bump CI `8a97dd0b` (HEAD `origin/master`).
- Run CI `51860441817` : **SUCCESS**.
- APK : `strato-mainline-release.apk`, 28 535 892 octets, sha256
  `01ad27caff2ced9d5a8a3dc2e15b8ef9cc8775b7b12a7ad6838411551ab65eaa` ;
  `release-commit.txt` = `8a97dd0b89bc1d68bed60e3f609ed0a2a2583bf3`.
- Installation : `adb install -r` → `Success`, données de l'application
  préservées (`input.bin` 2 530 octets, mapping manette virtuelle conservé).
- Version installée vérifiée : `versionCode=10`,
  `versionName=v2026.12.25-74f6a79a5df0-master-8a97dd0b89bc`.

## 3. Incident ROM corrigé avant le test

Le premier lancement v10 a utilisé un fichier de 526 970 136 octets
(`/sdcard/TOTK/...nsp`, copie de
`/sdcard/Gaming/sxs-the_legend_of_zelda_tears_of_the_kingdom_v720896.nsp`)
qui se présente comme TotK v1.4.3 mais qui n'est pas la ROM v1.0.0 utilisée
dans les baselines. Ce fichier plante au démarrage sur
`nn::os::detail::VammManager::InitializeIfEnabled()` :

```
WARNING GetInfo: Unimplemented case ID0: 28, ID1: 0
ERROR   Break: Exit Stack Trace (0)
ERROR   Kill: Killing HOS-1 in KProcess
```

La vraie ROM TotK v1.0.0 (17 150 647 554 octets) se trouvait dans la corbeille
My Files (`/sdcard/Android/.Trash/com.sec.android.app.myfiles/.../TOTK/`).
Elle a été restaurée par déplacement dans `/sdcard/TOTK/The Legend of Zelda
Tears of the Kingdom [0100F2C0115B6000][v0].nsp`, et le fichier v1.4.3 de
527 Mo a été supprimé de `/sdcard/TOTK/`. Le lancement suivant, sur la bonne
ROM v1.0.0, a démarré normalement.

## 4. Résultats du test v10

### 4.1 État du cache avant le lancement

Avant le test v10, le cache disque était dans l'état suivant :
`graphics_pipeline_cache/0100F2C0115B6000` = 12 octets (en-tête `count=0`)
et `.staging` = 702 912 octets (147 pipelines). Le premier lancement v10
(fichier v1.4.3) a fusionné ces 147 pipelines dans le cache principal.

### 4.2 Lancement réel TotK v1.0.0 (session `1798240885283-25286-41a75905`)

- `Launching ROM content://...TOTK/...v0.nsp` à 156 ms (démarrage Émulation).
- `Shader stage cache: 69 hits, 187 misses, 187 entries` à 325 ms
  (premier log après 256 lookups).
- `PipelineManager: Loaded 147 graphics pipelines in 180ms` à 346 ms.
- `Starting "The Legend of Zelda: Tears of the Kingdom" v1.0.0` à 950 ms.
- Timeline :
  - **t = 10,06 s** : **29,97 FPS** (frametime 33,37 ms), 193 draws,
    149 pipelines compilés, RSS 2,12 Go, 107 threads, CPU 113,7 % d'un cœur.
  - **t = 14,06 s** : **4,00 FPS** (frametime 250,25 ms), 1 189 draws,
    178 pipelines, CPU 219,2 % d'un cœur.
  - **t = 15,06 s** : **0 FPS**, 1 726 draws, 217 pipelines, RSS 2,22 Go,
    GPU alloué 503,7 Mo, CPU 254,8 % d'un cœur.
  - Capture d'écran vers t ≈ 16 s : écran noir de chargement, overlay
    « 9 FPS · 2157 MB ».
- Mêmes messages `Audio Core` à 3,16/3,24 s et
  `FreeMemory: Failed to free memory` à 5,76 s que dans les baselines v9
  (non liés au cache).
- Aucune erreur de corruption du cache pendant la fenêtre observée. Un crash
  natif invité est survenu par la suite dans des sessions ultérieures ; il est
  **préexistant** à v10 et analysé en section 6.2 (à ne pas imputer au cache
  d'étapes de shader).

### 4.3 Comparaison avec les baselines v9 (même appareil, même ROM v1.0.0)

| Mesure | v9 session 1 `1798227469347-28920` | v9 session 2 `1798227529201-29974` | v10 session `1798240885283-25286` |
|---|---|---|---|
| Pipelines chargés au démarrage | 2 053 en 16 605 ms | 0 en 0 ms | 147 en **180 ms** |
| `Starting` TotK v1.0.0 | 18,13 s | 1,21 s | **0,95 s** |
| Premier 30 FPS observé | t ≈ 32,1 s | t ≈ 14,1 s | t ≈ 10,1 s |
| Chute lors d'une rafale de compilation | 0 FPS à t ≈ 44,1 s (2 084 pipelines) | 0 FPS à t ≈ 25,1 s (23 pipelines) | 4 FPS à t ≈ 14,1 s (178 pipelines), 0 FPS à t ≈ 15,1 s (217 pipelines) |
| `shader` (cumulé) | 4 110 samples, 2 393 ms (p99 8,4 ms) | 4 samples, 0,8 ms | non finalisé (session interrompue) |
| `pipeline` (cumulé) | 2 055 samples, 114 201 ms (p50 0,26 ms, p95 537 ms, p99 1 074 ms) | 2 samples, 18,6 ms | non finalisé (session interrompue) |

Le chargement des pipelines en cache passe de ~8,1 ms/pipeline en v9
(16 605 ms / 2 053) à **1,22 ms/pipeline** en v10 (180 ms / 147), avec
69 réutilisations d'étapes de shader sur 256 lookups. Le démarrage est plus
rapide que les deux baselines. Cette mesure reste indicative : le cache
Vulkan de Turnip venait d'être réchauffé par le lancement v10 précédent sur
ces mêmes 147 pipelines, et les 2 053 pipelines de la baseline v9 n'avaient
pas été restaurés (cache principal ramené à 12 octets).

En revanche, **la chute de FPS lors de la compilation de nouveaux pipelines
n'est pas éliminée** : entre t ≈ 10 s et t ≈ 15 s, le compteur passe de 149 à
217 pipelines et le jeu tombe à 4 puis 0 FPS. Le cache d'étapes accélère la
traduction Maxwell/SPIR-V et la reconstruction des pipelines déjà connus,
mais la création des nouveaux pipelines Vulkan/Turnip reste coûteuse et
bloque le rendu par rafales. Le cache disque de pipelines n'était par ailleurs
rempli qu'avec 147 pipelines au début du test (le cache principal v9 avait
été réinitialisé à 12 octets), donc ce premier lancement v10 a dû compiler
les nouveaux pipelines à la demande.

## 5. Limite du test et suite

- Le S21 a cessé de répondre au réseau (ping et ADB) juste après la capture
  du 26/12 ~00:21 heure locale (23:21 UTC). La collecte complète de la session
  `1798240885283-25286-41a75905` et la poursuite en monde ouvert n'ont pas pu
  être faites.
- Un guetteur local (`watch_s21.py`) attend le retour du S21 pour archiver
  automatiquement cette session et la session intermédiaire
  `1798240744036-24552-c49feece`.
- À reprendre dès que le téléphone est de nouveau joignable :
  1. récupérer les sessions et `performance_summary.json` complets ;
  2. vérifier les lignes `Shader stage cache:` cumulées et le taux de hits ;
  3. piloter TotK en monde ouvert avec la manette virtuelle
     (`Strato Virtual Pad`) et mesurer FPS, `pipelines_compiled` et les temps
     `pipeline`/`shader` ;
  4. comparer au baseline et décider si une optimisation supplémentaire de
     la compilation des nouveaux pipelines est nécessaire.
- Le jeton GitHub utilisé pour les opérations CI/artefacts doit être révoqué.

## 6. Reprise des tests sur le S21 (27–28 décembre 2026)

### 6.1 Port ADB et pilotage

Le port ADB Wi-Fi du S21 change à chaque session ; il est **systématiquement
redécouvert avant tout test** (scan TCP 30000–60000 + `adb connect` +
vérification `adb devices -l`). Port effectif utilisé lors de cette reprise :
`192.168.1.110:37489` (`SM-G991U1`, Android 15, 8 Go).

Le jeu est piloté par la manette virtuelle `Strato Virtual Pad`
(`/data/local/tmp/uinput_pad`, PID 21280, `/dev/input/event9`) reliée à la file
`/data/local/tmp/pad.cmd` (le helper conserve son offset de lecture, l'ajout de
commandes ne rejoue pas l'historique) : 3 appuis `key a 1` / `key a 0` après
l'écran titre chargent la sauvegarde et entrent dans « Great Sky Island ».
La carte TotK dans `MainActivity` est localisée dynamiquement via
`uiautomator dump` (ses coordonnées changent selon le défilement de la liste).

### 6.2 Crash invité préexistant et réglages de stabilité

Un crash natif invité reproductible a été observé sur **v9 et v10** (et sur un
test isolé du pilote T22) :

```
main.nso+0xD0E0C4 (0x800D180C4), instruction 0xF9401508, fault_addr=0x28
```

Preuves archivées : `native_crash.bin` (96 octets, en-tête `SRATOCR1`,
`guest=1`) et `nce_fallback.jsonl` dans
`/data/user/0/ai.antigem/files/usr/tmp/s21_v9_crash/` ; mêmes signatures sur
v9 `1798227469347-28920-3b484b41` et `1798227529201-29974-f0ad4f5e`.
**Ce crash est donc préexistant à `e67ce591`** et n'est pas causé par le cache
d'étapes de shader ni par le pilote T22.

Il est déclenché par la combinaison de réglages :
`executor_slot_count_scale=2`, `force_triple_buffering=false`,
`enable_fast_readback_writes=true`, `free_guest_texture_memory=true`.
Le rétablissement des quatre valeurs des sessions stables v5/v7 :

- `force_triple_buffering=true`
- `executor_slot_count_scale=4`
- `enable_fast_readback_writes=false`
- `free_guest_texture_memory=false`

supprime le crash : session `1798354564422-23742-a781916a` (T22-hotfix + ces
4 réglages) **vivante 379 s**, monde ouvert atteint, 6–7 FPS constants,
`pipelines_compiled=2449`, `draws=3 885 717`, `performance_summary` : `pipeline`
2 427 samples / 95,3 s, `shader` 1 936 samples / 1,26 s, `frame_interval`
4 376 samples / 369,6 s. Les préférences d'origine sont sauvegardées dans
`/data/user/0/ai.antigem/files/usr/tmp/s21_prefs_backup/`.

### 6.3 Effet cumulé du cache disque de pipelines

Le cache disque se réchauffe entre sessions (même ROM v1.0.0, même pilote) :

| Session | Pipelines chargés au démarrage | Temps de chargement | Comportement |
|---|---|---|---|
| `1798240885283-25286-41a75905` (26/12) | 147 | 180 ms | 30 FPS → 0 FPS pendant compilation à la volée |
| `1798354564422-23742-a781916a` | 565 | 577 ms | monde 6–7 FPS, ~2 449 pipelines |
| `1798355199895-7384-cd1ca2b3` | 2 427 | 3 270 ms | 4 165 pipelines, monde 7 FPS |
| `1798355492431-10672-4aaabae6` | **4 152** | **6 104 ms** | écran de chargement **30 FPS** puis monde ~3–7 FPS |

Le cache d'étapes de shader v10 et le cache disque de pipelines suppriment
bien les à-coups de compilation au chargement : ~4 150 pipelines sont désormais
chargés en ~6 s et l'écran de chargement passe de 3–5 FPS à 30 FPS. **Le plafond
de FPS en monde ouvert n'est plus la compilation des shaders**, mais le bridage
thermique et le coût CPU du rendu/journalisation (sections 6.4–6.5).

### 6.4 Bridage thermique : facteur dominant sur les FPS absolus

Le S21 est fortement bridé thermiquement en jeu :

- `thermal_pwrlevel=9` (plage 0..9), `devfreq/cur_freq=315000000` Hz
  alors que `max_clock_mhz=840` ;
- GPU `Adreno660v2` à 78–82 °C, batterie 36–46 °C, `Thermal Status: 4` en
  charge ;
- `force_max_gpu_clocks=true` (`adrenotools_set_turbo`) **ne lève pas ce clamp** ;
- `gpu_busy_percentage` ~32–45 % à 7 FPS : le GPU n'est pas saturé malgré
  315 MHz, ce qui indique une limite CPU/pipeline plutôt qu'un manque brut de
  puissance GPU à ce moment-là.

À froid (28/12 07:14 WAT, `Thermal Status: 0`, GPU 443 MHz, batterie 33,9 °C,
cache chaud 4 245 pipelines, `log_level=1`, `is_docked=true`), session
`1798438755664-20521-a0a90e9f` :

- écran titre : 30 FPS à t = 13 s ;
- **monde ouvert : 18–25 FPS de t = 35 s à t = 128 s** (CPU 243–341 % d'un
  cœur, RSS 2,48–3,11 Go) ;
- à t ≈ 139 s : `Thermal Status: 3`, `thermal_pwrlevel=9`, GPU 315 MHz,
  49,1 °C GPU / 41,9 °C batterie → **0 FPS**, compteur `draws` figé à 899 051
  (le guest tourne en boucle de synchronisation `WaitForAddress`/
  `SignalToAddress`, cf. 6.5).

Ces mesures expliquent l'écart entre les « 2 FPS » signalés par l'utilisateur
(en régime thermique établi) et les 20–25 FPS observés à froid : **les FPS
absolus ne sont comparables qu'à état thermique égal**, et le téléphone en
charge reste confiné à 315 MHz dès qu'il chauffe.

### 6.5 Profilage CPU et surcoût de la journalisation

À `log_level=1` (Debug), le logcat est inondé de traces de chemins critiques :
`skyline/kernel/svc.cpp:1279/1292/1339` (`WaitForAddress`, `SignalToAddress`)
avec jusqu'à ~180 messages supprimés par seconde et par site par le
rate-limiter. Deux threads de l'application consacrent l'essentiel de leur
temps à cette journalisation : `Sky-Logger` (writer asynchrone) et
`diagnostic-logc` (snapshot `logcat -d` relancé toutes les 2 s, jusqu'à 4 Mio
par poll, avec déduplication).

Profil `simpleperf` (8 s, 1 193 samples, via
`run-as org.stratoemu.strato simpleperf record -p <pid> -f 99`) :

- `libskyline.so` 30,88 % des samples, `[kernel.kallsyms]` 21,19 %,
  `libart.so` 14,22 %, `[JIT app cache]` 10,90 %, `libc.so` 8,89 % ;
- premier symbole natif : `AudioCore::AudioRenderer::I3dl2ReverbCommand::Process`
  (53 samples, ~4,4 % du total ; l'ensemble `AudioCore::AudioRenderer` ~7,6 %) ;
- `skyline::AsyncLogger::Impl::Run()` et `skyline::diagnostics::EndActivity`
  présents, avec `java.util.Formatter`/JNI côté collecteur.

Ce profil a été relevé pendant la phase bloquée à 0 FPS (t ≈ 300 s) ; un
profil en fenêtre active 20–25 FPS est nécessaire avant toute optimisation
ciblée du chemin `GPFIFO`/audio. Les mesures antérieures de charge par thread
avaient surestimé les pourcentages (`HZ=100` vérifié par `getconf CLK_TCK`, et
le temps réel entre snapshots inclut les appels ADB) ; le nouvel échantillonneur
`/data/user/0/ai.antigem/files/usr/tmp/s21_thread_sample.py` utilise l'horloge
de l'appareil et `CLK_TCK`.

### 6.6 Limite mémoire

Les pics RSS au chargement (~4,3 Go) déclenchent `LOW_MEMORY` sur le processus
principal `org.stratoemu.strato` (`ApplicationExitInfo` #1 pid 7236 à 08:08:12,
#3 pid 23681 à 07:58:29) ; le processus d'émulation peut ensuite terminer en
`EXIT_SELF` (pid 7384 à 08:11:30) et une nouvelle session redémarrer. Ce n'est
pas un crash natif, mais une pression mémoire à surveiller sur 8 Go.

## 7. Corrections à apporter aux sections 4–5

- §4.2 : « aucun crash natif » est inexact (cf. §6.2 : crash invité
  préexistant, indépendant de v10).
- §4.3 / §5 : la validation n'est plus « partielle » ; le monde ouvert a été
  atteint et mesuré (§6.3–6.5).
- Les 4 réglages de stabilité et le pilote `Turnip Adreno Driver T22-hotfix
  (@Mr_Purple_666)-vT22hf` font partie du profil de référence pour toute
  comparaison future (`PurpleVK 25.3.0-devel git-ff008db792`).

## 8. Pistes de gain de FPS à valider

1. **`log_level=2` (Info) ou `3` (Warning)** : suppression des traces Debug du
   chemin `WaitForAddress`/`SignalToAddress`, donc moins de CPU pour
   `Sky-Logger` et `diagnostic-logc` et moins d'écritures logcat/chauffe. À mesurer
   à état thermique égal.
2. **Réduction du coût des logs en code (implémenté, validation en attente)** :
   commit `4d1db0a1` (« Lower hot guest synchronization SVC logs to Verbose »)
   passe les `LOGD` des SVC de synchronisation ultra-fréquents
   (`WaitForAddress`, `SignalToAddress`, `WaitProcessWideKeyAtomic`,
   `SignalProcessWideKey`, `SleepThread`/yields, `WaitSynchronization`) en
   `LOGV` (inactifs au niveau Debug par défaut), sans toucher aux traces
   `TRACE_EVENT` ni à l'enregistreur de diagnostics. CI `52240298216` en cours.
   Une réduction de la fréquence du snapshot `diagnostic-logcat` quand le volume
   est élevé reste une piste complémentaire.
3. **Mode portable (`is_docked=false`, 720p)** : ~2,25× moins de pixels que le
   mode docké 1080p, donc moins de chauffe et retard du clamp à 315 MHz ; à
   comparer au mode docké à froid et en régime établi.
4. **AudioCore / `GPFIFO`** : profiler en fenêtre active avant d'optimiser
   `I3dl2ReverbCommand::Process` ou le chemin de soumission des draws.
5. **Bisect des 4 réglages de stabilité** pour ne conserver que le ou les
   strictement nécessaires à l'absence du crash `main.nso+0xD0E0C4`.

> Le jeton GitHub utilisé pour les builds CI/artefacts reste exposé dans
> l'historique et `opencode.db` : **à révoquer par l'utilisateur**.

## 9. Validation v11–v12 et réduction du coût de journalisation (29–30 décembre 2026)

### 9.1 Niveau de log : correction d'interprétation

L'énumération réelle est `Verbose=0, Debug=1, Info=2, Warning=3, Error=4,
Disabled=5` (défaut = Info=2). Les essais « log_level=1 » du 29/12 étaient
donc en **Debug**, pas en Info : `emulation.log` contient ~148 118 lignes
DEBUG + 16 209 WARNING `rate_limited` (~36 Mo sur la session monde), et les
threads `Sky-Logger` (écriture asynchrone) et `diagnostic-logc` (snapshots
`logcat -d` toutes les 2 s) consomment ~0,8 cœur à eux seuls.

### 9.2 v11 en monde ouvert, `log_level=1` (Debug)

Session `1798522673852-4686-3d518c04`, configuration anti-crash stable
(`force_triple_buffering=true`, `executor_slot_count_scale=4`,
`enable_fast_readback_writes=false`, `free_guest_texture_memory=false`,
`is_docked=false`, `is_audio_output_disabled=true`, diagnostic `0 0 0`,
pilote Turnip T22-hotfix) :

- chargement du monde ~417 s après lancement (~60 s après appui sur
  « Load ») ;
- monde ouvert : **6–9 FPS**, CPU 3,2–3,7 cœurs, RSS 4,1–4,4 Go,
  `gpu_allocated_bytes` ~1,50 Go, `MemAvailable` ~1,0 Go, 54 threads
  invités, 4 625 pipelines compilés, aucun crash/OOM ; arrêt par
  `am force-stop` ;
- `performance_summary` : `frame_interval` 13 967 échantillons, `shader`
  3 241, `pipeline` 4 602, `ipc` 327 089, `svc` 6 885 802 ;
- profil simpleperf monde chaud (`-f 99 --duration 8`, 3 162 échantillons) :
  `unknown` (code JIT/traduit) 34,75 %, `libskyline.so` 23,05 %,
  `[kernel.kallsyms]` 22,65 %, `libc.so` 11,04 %, Turnip 2,60 % ;
  threads chauds : `GPFIFO` 80–93 %, `HOS-1` 78–86 %, `Sky-Logger`
  28–37 %, `diagnostic-logc` 19–53 %.
- Rappel : `VK_ERROR_DEVICE_LOST` (`tu_knl_kgsl.cc:1583 submit failed:
  Protocol error`) observé une fois sans cache disque au chargement
  (session `1798494361575-8318-88a32e13`), non réapparu avec le cache
  restauré ; cause exacte non déterminée.

### 9.3 v11 en monde ouvert, `log_level=5` (Disabled)

Session `1798523964373-12257-59ccad4c` :

- monde atteint **~14 s après l'appui sur « Load »** ;
- **7–8 FPS**, CPU ~311 % d'un cœur, RSS pic 4,90 Go puis 4,67–4,77 Go,
  `MemAvailable` ~0,97–0,98 Go, 4 626 pipelines ;
- `top -H` : `GPFIFO` 93 %, `HOS-1` 83 %, `Sky-CmdRecord` 31 %, plus de
  `Sky-Logger` ni de `diagnostic-logc` ;
- thermique toujours limitant : GPU 68,7 °C, `thermal_pwrlevel=9`,
  `Thermal Status: 4`, GPU 315 MHz à 59 % d'occupation, gros cœurs
  960 MHz.

La réduction du bruit de logs ne change donc pas le plafond en charge
secteur à chaud : le bridage thermique reste le facteur dominant des FPS
absolus en monde ouvert.

### 9.4 Correctif v12 du coût de l'enregistreur de diagnostics

Commit `680f6326` (initialement `0bb5386b`, rebasé) « Reduce diagnostic
recorder overhead on hot threads » :

- cache slot/tid en thread-local dans `DiagnosticRecorder` ;
- allocation d'IDs `NewId` par blocs thread-local ;
- `BeginActivity` fusionné avec ses arguments ;
- histogrammes shardés/relaxed dans `ThreadActivities`.

Tests hôtes : `tools/diagnostics_tests/run.py` et
`tools/thread_trace_tests/run.py` (5 variantes, ASan/UBSan) **PASS**.

### 9.5 Build CI v12 et statut de la validation TotK

- Run CI `52752553162` sur `33d5d175` **SUCCESS** (2026-12-30T13:06:51Z,
  job `163272888636`) ; bump CI `5c509893` (versionCode 12). APK
  `strato-mainline-release.apk` 28 539 708 octets, sha256
  `296fe5b98d8668dec3944c872ae644d1fe6ee6437e525106ba2feeb9587b7302`,
  installé sur le S21 (`versionName`
  `v2026.12.28-6891f59fb9a0-master-5c509893ca9e`).
- La v12 contient à la fois la réduction de surcoût de l'enregistreur
  de diagnostics (`680f6326`) et le correctif DBZ des texel buffers TIC
  (`33d5d175`).
- **Mesure monde ouvert TotK v12 non réalisée** : le S21 a d'abord été
  occupé par le test DBZ puis est devenu injoignable en ADB à partir du
  31/12 ~01:32 (l'AP Wi-Fi partagé `9835855768-2G` a aussi disparu le
  31/12 ~09:26 UTC, scan ZeroTier vide). Aucun gain FPS v12 sur TotK ne
  peut donc être affirmé pour l'instant ; la configuration stable et les
  baselines v11 restent la référence à comparer dès reconnexion.
