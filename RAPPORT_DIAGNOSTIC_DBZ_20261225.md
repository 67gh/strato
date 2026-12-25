# Diagnostic DBZ Sparking! ZERO — 25 décembre 2026 (Strato v9)

## Archive et environnement

- Archive jointe **non modifiée** :
  `/data/user/0/ai.antigem/files/home/.antigem/uploads/4eeb8d283d974b3f/diagnostic-1798186395354-19875-e004d1a5-23370175.zip`
  (4 262 460 octets, 234 entrées, sha256
  `a61b1abb730c33cc4e28fcea64c1463fd4ac72f781d37ae4d89922ce2b51b89d`),
  extraite dans
  `/data/user/0/ai.antigem/files/usr/tmp/diag_25_new/`.
- Session : `1798186395354-19875-e004d1a5`, `DRAGON BALL: Sparking! ZERO`,
  title ID `010035F022078000`, PID 19875.
- Appareil : Samsung `SM-G991U1` (Galaxy S21 Ultra, `o1q`), Snapdragon
  `SM8350`, 8 cœurs, 8 Go de RAM (7,72 Go), Android 15 (SDK 35).
- Strato : `v2026.12.24-c3410b508336-master-74f6a79a5df0`, **versionCode 9**,
  commit `74f6a79a5df07906dea41dab17281181f2692e5d` — c'est bien le build CI
  `51749494794` contenant le correctif de namespace `48eb285b` et les
  diagnostics renforcés. Le diagnostic constitue donc la **validation réelle
  sur S21 du lot 25/12**.
- Pilote : **Turnip Amaral 26.3.0-devel v4.1 OneUI-v4.1**
  (`libvulkan_freedreno.so`), Adreno 660, Vulkan 1.3.359. Changement par
  rapport aux lots précédents (T22-hotfix). 8 lignes `AdrenoUtils`
  (dont 4 « Unknown Format 0 ») dans `logcat.log` vers 3,6 s, sans
  conséquence visible.
- Réglages effectifs (les réglages par jeu sont ignorés car
  `custom_settings_enabled=false`) : `isDocked=true`,
  `forceTripleBuffering=true`, `disableFrameThrottling=false`,
  `executorSlotCountScale=4`, `executorFlushThreshold=256`,
  `forceMaxGpuClocks=true`, `disableShaderCache=false`,
  `frameGenerationMode=0`, `enableFastGpuReadbackHack=true`,
  `logLevel=1`, `validationLayer=false`.
- Options de diagnostic `2 1 1` : la couche de validation Vulkan reste
  indisponible (`diagnostic_features.json`), RenderDoc indisponible, capture
  shaders active, trace native active, watchdog actif. `vulkan.json` n'est
  pas fourni dans ce lot.

## Cycle de vie et validation des correctifs

- Session `started_at_utc=2026-12-25T08:13:15.354Z`,
  `ended_at_utc=2026-12-25T08:14:14.045Z` (**58,691 s**).
- `status=finished`, `finish_reason=ui_exit_timeout`,
  `native_crash.bin` vide (0 octet), `interrupted_without_finish=false`
  dans `manifest.json`. `collector.json` : `errors=[]`, sous-systèmes
  `logcat` et `timeline` `status=stopped`, `exit_code=0`,
  `updated_at_utc=08:14:14.048Z`.
- **Compteurs natifs dans `timeline.jsonl`** : présents dès l'échantillon
  à 1 036 ms (seul l'échantillon initial à 37 ms est antérieur), jamais
  nuls ensuite, âge d'échantillonnage 0–1 000 ms :

  | Instant | draws | dispatches | pipelines_compiled | gpu_allocated_bytes | guest_threads | RSS |
  |---|---|---|---|---|---|---|
  | 1 036 ms | 0 | 0 | 52 | 26 738 688 | 0 | 427 515 904 |
  | 31 036 ms | 42 | 67 | 64 | 129 230 080 | 42 | 2 178 936 832 |
  | 45 037 ms | 7 041 | 3 772 | 64 | 243 574 400 | 42 | 2 542 780 416 |
  | 54 037 ms | 7 717 | 4 123 | 64 | 247 261 120 | 42 | 2 783 379 456 |
  | 56 037 ms | 8 232 | 4 126 | 67 | 306 297 280 | 4 | 2 819 788 800 |
  | 58 036 ms | 8 232 | 4 126 | 67 | 306 297 280 | 4 | 2 835 214 336 |

  `collector.json` ne liste plus comme indisponibles que
  `gpu_utilization_percent` et `ipc_command_ring` (les compteurs natifs et
  `draws`/`dispatches`/`pipelines_compiled`/`gpu_allocated_bytes` sont
  désormais livrés).
- **`thread_activity.json`** : snapshot à ~58,0 s, 55 threads suivis,
  `busy_slots=0`, **`lost_updates=0`**, `untracked_updates=0`,
  `paused=false`. Le correctif de verrou court supprime les pertes
  d'appariement observées les jours précédents (2–8).
- **Cache Vulkan en cours d'exécution** : `PipelineManager: Loaded 52
  graphics pipelines in 637ms` à 0,784 s ; cache initial écrit à 0,794 s
  (`0x6F70D` octets) ; écriture débouncée à 32,669 s après compilation de
  nouveaux pipelines (`52 → 64`, `0x719C5` octets) ; flush final à 56,018 s
  (`0x719C5` octets). La persistance runtime et le flush de fermeture
  fonctionnent.
- **Trace native bornée** : `budget_exhausted=true`, `attempted_bytes=33 554 277`
  (32 Mio), `written_events=185 858`, `budget_drops=1`, `queue_drops=514 930`,
  `producer_contention_drops=98 268`, `io_failed_events=0`,
  `status_write_failures=0`, `thread_snapshot_failures=0`. Le fichier
  `session_trace.jsonl` couvre les premiers **6,693 s** de la session
  (`ns` 132022293788802 → 132028986805674) : budget épuisé pendant le
  chargement, comme prévu ; il ne couvre ni le gameplay ni le crash.
- **Limite observée sur le recorder** : le dernier flush périodique
  (`recorder_status.json`, `reason=periodic`) est daté à ~50,9 s de session
  (`ns=132073214054876`, `draws=7 659`, `dispatches=4 123`,
  `submissions=completions=5 932`, `presents=530`, `total_events=1 147 980`,
  `dropped_events=110 468`, `overwritten_events=1 137 476`,
  `artifact_drops=2 130`). `flight_recorder.jsonl` s'arrête aux environs de
  50,9 s. Le crash à ~54,7 s et la sortie UI ne sont donc pas couverts par
  le flight recorder : le processus est tué par `Process.killProcess` après
  le timeout de `join(1500)` sans que `ShutdownRecorder()` natif ne
  s'exécute. Les compteurs natifs de `timeline.jsonl` restent, eux, à jour
  jusqu'à 58 s.

## 1. Déroulement de la session DBZ

- **Chargement initial (0–30 s)** : 0 FPS (sauf un échantillon à 3 FPS à
  4 s), aucun draw/dispatch, `pipelines_compiled=52` ; threads hôtes
  22 → 94, threads invités 0 → 42 ; RSS 0,14 → 2,18 Go ; CPU 148–361 % d'un
  cœur.
- **Gameplay (31–54 s)** : 25–30 FPS dans l'ensemble (creux isolés : 3 FPS
  à 31 s, 4 FPS à 35 s, 18–20 FPS à 43/47 s), `draws` 42 → 7 717,
  `dispatches` 67 → 4 123, `pipelines_compiled` 52 → 64, RSS 2,18 → 2,78 Go,
  `gpu_allocated_bytes` 129 → 247 Mo, CPU 160–235 %.
- **Crash applicatif à ~54,7 s** : dans `emulation.log` à 54 550 040 µs
  (soit +54,725 s en horodatage logcat), le thread `GPFIFO` (tid 20003)
  lève :

  ```
  ERROR | 54550040 | GPFIFO | Sampled texel buffer 5740 shader/TIC numeric type mismatch (formatWord=0x58D49203)
  ```

  Pile : `Textures::GetTexelBuffer` ← `maxwell3d::Pipeline::SyncDescriptors`
  ← `Maxwell3D::PrepareDraw` ← `Maxwell3D::Draw` ←
  `ChannelGpfifo::SendPure` ← `ChannelGpfifo::Process` ←
  `ChannelGpfifo::Run`.
- L'artefact rejeté capturé est
  `shader-tic_rejected-166c-9bfed77dd761c657.bin` (32 octets,
  `0392d45800c6350204000000000000000f000003000000000000000000000000`),
  soit `formatWord=0x58D49203` = format **R16G16B16A16**, composantes
  **Uint** (swizzle R,G,B,A). Le shader attend un autre type numérique que
  le type déclaré par le TIC (un TIC accepté capturé :
  `shader-tic-15df-b1ee261057402f9c.bin`, `0x70D7FF84` = R32G32 Float).
- `KProcess::Kill` tue `HOS-1` dans le processus invité (+54,725 s), puis
  Strato affiche le dialogue de crash `EmulationActivity`
  (`reportCrash()`, `MaterialAlertDialog`, ajouté à +54,844 s). L'utilisateur
  valide « OK » (pointer down/up à +57,040/+57,141 s) ; `returnFromEmulation`
  appelle `stopEmulation(false)`, le kill natif est journalisé à +57,178 s,
  puis `join(1500)` expire et la session est finalisée
  `finish("ui_exit_timeout")` à +58,691 s, soit **1,513 s** après le kill
  (conforme au timeout borné de 1,5 s). `native_crash.bin` vide et absence
  de `crash.log`/`native_failure.json` : exception C++ prise en charge par
  le chemin crash invité, pas un signal natif non géré.
- **Signature récurrente, pas une régression** : le même rejet
  `shader/TIC numeric type mismatch (formatWord=0x58D49203)` était déjà
  présent le 23/12 (`diag_new/diagnostic-2`, buffer 5740, à 59,1 s, build
  `39cad177adc9`, versionCode 5) et le 24/12 (`diag_24_new/diagnostic-1`,
  buffer 5762, à 70,7 s, build `c3410b508336`, versionCode 7, Turnip
  T22-hotfix). Le crash DBZ précède donc les correctifs du 25/12 et n'est
  pas causé par eux.
- Fin de session : threads hôtes 94 → 56, threads invités 42 → 4, FPS 0 à
  57–58 s, CPU 24,6–43,4 %, RSS maximal **2 835 214 336 octets**
  (~2,64 Gio), `gpu_allocated_bytes` final 306 297 280 octets (~292 Mio).

## 2. Watchdog et snapshot de gel

`hang_snapshot.json` : `trigger=no_completion_or_present_10s`,
`suspect=guest_wait_loading_or_idle`, `proven_cause=false`, `paused=false`,
32 échantillons tous répondus (piles hôtes), 28 clés d'attente listées,
`thread_candidates=49` ; au snapshot le scheduler indique cœur 2 verrouillé,
cœur 0 en préemption T35(p36), cœur 3 en préemption priorité 63. Le
déclencheur correspond aux >10 s sans présentation du chargement initial
(0 FPS de 2 à 30 s) ; le jeu atteint ensuite 25–30 FPS, ce n'est donc pas un
gel ni un deadlock, et ce snapshot n'a aucun lien avec le crash TIC
ultérieur.

## 3. Bilan et suite

**Validé en conditions réelles sur S21 (build v9)** :
- compteurs natifs cumulés dans `timeline.jsonl` et JNI opérationnels ;
- `collector.json` sans erreur, liste d'indisponibles réduite ;
- `thread_activity.json` sans mise à jour perdue (`lost_updates=0`) ;
- finalisation fiable de la session sur sortie UI (`finished`,
  `ui_exit_timeout`, `interrupted_without_finish=false`) avec arrêt natif
  borné ;
- cache Vulkan runtime sauvegardé pendant l'exécution et au shutdown ;
- trace native plafonnée à 32 Mio (185 858 événements, ~6,7 s de collecte).

**Problèmes restants** :
1. **Crash DBZ récurrent** sur `GetTexelBuffer` : incompatibilité entre le
   type numérique attendu par le shader et le TIC `R16G16B16A16_UINT`
   (index 5740, `formatWord=0x58D49203`). Il faudrait capturer dans
   l'exception le type attendu par le shader et le hash du shader/pipeline
   actif pour déterminer s'il s'agit d'un shader invité qui lit un buffer en
   réinterprétation typeless ou d'une restriction Strato trop stricte.
2. **Flush du recorder manquant sur sortie UI tuée** : le dernier
   `flight_recorder.jsonl` s'arrête ~3,8 s avant le crash (~50,9 s au lieu
   de 54,7 s) car le processus est tué avant `ShutdownRecorder()`. Prévoir
   un flush synchrone des diagnostics avant `Process.killProcess` (JNI
   dédié ou appel dans `stopEmulation`) si l'on veut corréler les
   événements GPU jusqu'au crash.
3. Le téléchargement local de l'artefact APK v9 pour vérification sha256
   indépendante reste incomplet (23 937 024 / 28 525 772 octets, API
   artefacts inaccessible sans jeton) ; l'identité du build exécuté est
   confirmée par `device.json`.

**Sécurité** : le jeton GitHub partagé précédemment est à révoquer.
