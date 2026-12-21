# TotK — softlock « threads en attente » : syncpoints incrementWithValue — 20 décembre 2026

## Source du diagnostic

Export de diagnostic `diagnostic-1796023892712-8975-79165b11-927090ea.zip` (session du
30/11/2026 07:31 UTC, The Legend of Zelda: Tears of the Kingdom, titre
0100F2C0115B6000, pid 8975, 107 threads hôtes). L'analyse porte sur
`hang_snapshot.json`, `thread_activity.json`, `flight_recorder.jsonl`,
`emulation.log` (68 s de session) et `timeline.jsonl`.

## Symptômes observés

- `fps: 0` pendant toute la session (`timeline.jsonl`) — aucune image présentée, le
  jeu reste bloqué au chargement.
- Déclencheur du hang snapshot : `no_completion_or_present_10s`, soupçon
  `guest_wait_loading_or_idle`, `proven_cause: false`.
- Toutes les threads invités dorment (état hôte S, CPU 0 %) sauf **T48** (hôte 0xD06F,
  priorité 44) : état R, **94 à 131 % CPU**, aucun appel natif pendant les 3 dernières
  secondes enregistrées. Les 3 échantillons de pile invités du watchdog sont
  identiques (SP/FP inchangés) : boucle JIT serrée sur un drapeau mémoire `[X21] = 0`
  (LDRH/LDAXR/CBZ — spinlock invité, pas un bug JIT).
- Le thread GPFIFO (9063) est à l'arrêt normal (futex), sa pile watchdog identique
  aux autres threads inactifs.
- `native_crash.bin` vide — pas de crash natif.

## Chaîne causale (preuves dans les journaux)

1. Le thread principal HOS-3 (9064) attend via nvhost ctrl le **syncpoint 1, seuil
   2353** (`SyncpointWaitEventImpl: fence: ( id: 1, threshold: 2353 ), timeout: -1`
   à 43,406 s), après un polling `timeout: 0` à 43,366 s. Il ne se réveillera jamais.
2. Les seuils attendus progressaient normalement (2 → 4 → … → 2344 → 2347 → 2350 →
   **2353 bloqué**), par pas de ~3 par lot — chaque attente précédente était satisfaite.
3. Le syncpoint 1 reçoit ses incréments par **deux chemins** :
   - les méthodes `syncpointAction` du **moteur 3D invité** dans les pushbuffers
     (`maxwell_3d.cpp:266 « Increment syncpoint: 1 »`, 272 journalisés + messages
     supprimés par rate limiting) → incrémentent le **compteur hôte** (action différée
     vidée par `CommandExecutor::Submit`) ;
   - les soumissions `SubmitGpfifo` avec **`incrementWithValue: 1`** (drapeaux observés
     sur les 273 soumissions : `fenceWait: 0, fenceIncrement: 0, incrementWithValue: 1`,
     seuil invité 1 ou 2) → dans Strato, `IncrementSyncpointMaxExt` ne met à jour que
     la comptabilité `counterMax` du SyncpointManager, **jamais le compteur hôte**.
4. Le compteur hôte (seul lu par les attentes nvhost, via `UpdateMin` → `host.Load()`)
   avait atteint 2350 par le chemin 3D. Les **3 derniers incréments (1 + 2)** n'existaient
   que dans les soumissions `incrementWithValue` des 42,80/42,83 s (plus 33 soumissions
   supprimées par rate limiting jusqu'à 43,9 s, également `incrementWithValue`).
   2350 + 1 + 2 = 2353 : l'arithmétique correspond exactement au blocage.
5. Démonstration que le compteur hôte est resté < 2353 : si `counterMin >= seuil`,
   la formule `HasSyncpointExpired` (`(counterMax - T) >= (counterMin - T)` en
   non-signé) rendait `Success` immédiatement (cas `counterMax < T` : le repli non-signé
   donne un grand nombre >= la petite différence). `counterMax` (~400 max) était toujours
   < 2353, donc tout compteur hôte >= 2353 aurait débloqué l'attente. Le blocage prouve
   `compteur hôte < 2353` de façon définitive.
6. Conséquence en cascade : HOS-3 bloqué sur l'événement nvhost → le thread de
   chargement ne termine pas → T48 tourne en boucle sur le drapeau que ce thread
   aurait levé → tout le reste attend → softlock total. T48 est un **symptôme**, pas
   la cause (spinlock du système de jobs de TotK).

Écarts secondaires observés et écartés comme causes :

- La boucle HOS-34 sur l'événement 0xD048 (wait → signalé → reset, ~28/s) est le
  **thread audio** (`IAudioRenderer QuerySystemEvent: System Event Handle: 0xD048`) —
  comportement normal.
- Le spam `SendVibrationValues` toutes les 10 ms (HOS-22) est une boucle invité
  classique de contrôle vibration — non bloquant.
- `FreeMemory: Failed to free memory: Permission denied` (`memory.cpp:659`,
  `madvise(MADV_REMOVE)`, 7 occurrences après des `ExitThread`) — erreur non fatale de
  nettoyage, antérieure au blocage de plusieurs minutes, sans lien avec les syncpoints.
  À investiguer séparément (see « Pistes secondaires »).

## Correction

Sémantique matérielle : `incrementWithValue` est un **incrément côté pilote appliqué
quand la tâche est mise en file**, contrairement à `fenceIncrement` qui passe par une
commande pushbuffer exécutée par le GPFIFO. Le compteur hôte que lisent les attentes
nvhost doit donc observer les deux.

- `soc/host1x/syncpoint.h` / `syncpoint.cpp` — `Syncpoint::Increment(u32 amount = 1)` :
  incrémente d'un montant arbitraire en un `fetch_add`, réveille les waiters franchis
  (la boucle existante compare déjà la nouvelle valeur à chaque seuil trié).
- `services/nvdrv/devices/nvhost/gpu_channel.cpp` (`SubmitGpfifo`) — la part
  `incrementWithValue` du compteur est désormais aussi appliquée au **compteur hôte**
  du syncpoint de canal, au moment de la soumission (sous `channelMutex`, avant le
  push des GpEntry). La part `fenceIncrement` (+2 via pushbuffer) reste inchangée —
  aucun double comptage. `fenceWait` + `incrementWithValue` étant déjà rejeté
  `InvalidArgument` en début de fonction, aucun problème de sequencing.
- robustesse : un seuil invité énorme provoque un seul `fetch_add` (pas de boucle),
  les waiters se réveillent une fois.

Analyse de non-régression : les jeux déjà fonctionnels voient leur compteur hôte
avancer un peu plus vite (c'est la valeur que le jeu a demandée) ; les attentes
enregistrées se réveillent au bon seuil via `Increment` (callback immédiat si le
seuil est déjà franchi — `RegisterWaiter` fast path). La formule
`HasSyncpointExpired` (heuristique amont Skyline avec cas de succès anticipé) est
laissée intacte volontairement.

## Tests

`tools/syncpoint_tests/` (même convention que `tools/astc_tests`) :

- `syncpoint_test.cpp` — 6 groupes : réveil au seuil, `Increment(amount)` réveillant
  plusieurs waiters triés, enregistrement immediate-callback, `Wait` débloqué par un
  incrément multiple, **reproduction exacte du softlock TotK** (compteur à 2350,
  attente enregistrée à 2353, deux soumissions `incrementWithValue` 1 puis 2 → le
  waiter se réveille ; assertion séparée sur la comptabilité `counterMax` qui reste à 3
  — la divergence est attendue), concurrence 4 waiters × 1000 incréments.
- `run.sh` — ASan/UBSan sous g++ (poste de bureau) ; exécutable avec clang++ sans
  sanitiseurs si le runtime ASan est absent.
- Résultat local : **tous les tests passent** (clang++ C++20, `-Wall -Wextra -Werror`,
  3 exécutions consécutives pour exclure le flaky threading).

Aucun build APK complet n'a été réalisé sur cet appareil (ni NDK ni gradle) — la
compilation Gradle/NDK et le test en jeu restent à faire sur la machine de build.

## Vérification sur appareil (à faire)

1. Compiler l'APK, lancer TotK, laisser le chargement aller au-delà du point où la
   session du 30/11 restait bloquée (/menu, première zone).
2. Contrôler un nouvel export de diagnostic : plus de `hang_snapshot` avec
   `no_completion_or_present_10s` pendant le chargement, `fps > 0` dans
   `timeline.jsonl`, et dans `emulation.log` des
   `SyncpointWaitEventImpl: fence: ( id: 1, threshold: N )` au-delà de 2353.
3. Si un blocage persiste : vérifier dans `thread_activity.json` qu'aucune thread
   invitée ne reste à CPU élevé sans appels natifs, et rejouer l'analyse
   `hang_snapshot.json` (piles invités du watchdog).

## Addendum — sessions du 21 décembre 2026 (TotK + DBZ Sparking! ZERO)

Nouvel export groupé (`diagnostics-74da1717-….zip`) : deux sessions du 21/12/2026 sur
**Samsung SM-G991U1 (Snapdragon 888, Adreno 660), pilote Turnip « PurpleVK T22-hotfix »,
Vulkan 1.4.325** — appareil différent des sessions Mali précédentes.

### Constat principal : l'APK testé ne contenait pas le correctif

Preuves (fingerprint de build) :

1. `emulation.log` de TotK contient `* ASTC Support: 11111111111111` — la ligne n'existe
   que depuis le commit ASTC `b1641bf4` (20/12 20:47). Le build inclut donc ce commit.
2. Session DBZ : gel sur l'attente du syncpoint 1 ≥ 23195 avec **enregistrement effectif
   d'un waiter KEvent** (`Waiting on syncpoint event: 0 with fence: (1, 23195)` à
   75,85/75,95 s). Or avec le correctif, le compteur hôte (≈ 37 000 = 22 103 incréments
   3D + ≈ 15 700 incréments de valeur sur 7 502 soumissions) dépassait largement 23195
   et la formule `HasSyncpointExpired` (A < T < B, soustraction non-signée) aurait rendu
   `Success` immédiatement, **sans enregistrement**. L'enregistrement observé impose
   `counterMax < host < threshold`, soit exactement le régime « incréments 3D seuls »
   d'avant correctif (22 103 < 23 195). Le build testé **exclut** `48da61e4`.
3. Les chemins de build dans les journaux (`/home/runner/work/strato/…`) indiquent une
   compilation GitHub Actions : l'APK installé a été produit entre les deux commits.

### TotK (nouvelle session) : progrès + nouveau gel

- Le correctif ASTC + l'état de jeu différent ont porté TotK bien au-delà de l'ancien
  blocage : rendu dès 11 s, **30 fps stables de 58 à 120 s** (l'ancien gel à 2353 au
  chargement n'apparaît plus — mais sans le correctif syncpoint, ce progrès vient
  d'ailleurs : voir ci-dessous).
- Nouveau gel à t≈119,4 s : vague synchrone `WaitForAddress` (T1, T3, T5, T7, T8, T23,
  T25, T41, T44, T46-T52, T54, T55 — valeurs=1, timeout infini), T15/16/17 en
  `ArbitrateLock` derrière les mutex possédés par T23/T24 (eux-mêmes bloqués), et
  **T48 en spin JIT à 95 %** sur le drapeau invité 0x1A05C05800 (demi-mot bas = 0,
  pile identique aux trois échantillons du watchdog et à la session du 30/11).
- GPFIFO inerte (pile hôte = attente normale, `active: []`, cycles 8821 soumis = 8821
  complétés) : tout le travail GPU soumis a été traité. Les adresses attendues ne sont
  **mappées nulle part côté GPU** (gpu_mappings.json) : les signaux manquants viennent
  exclusivement de threads invités (SignalToAddress), jamais d'une libération de
  sémaphore GPU.
- Lecture importante : le thread principal sondait les syncpoints 8243→8252
  (timeout 0) juste avant le gel, alors que le compteur hôte (sans correctif) était à
  ≈ 7 779 (851 visibles + 6 928 supprimés par rate limiting) — **inatteignable**. Le
  gel « job-land » est très probablement en aval de ce retard de syncpoints : avec le
  correctif, les polls eussent réussi et la boucle de trames aurait pu poursuivre.
  À reconfirmer avec un build corrigé.

### DBZ Sparking! ZERO : même cause racine que l'ancien gel TotK

Gel à t≈76 s sur l'attente syncpoint 1 ≥ 23195 (HOS-25, waiter enregistré puis
bloqué), GPFIFO inerte, derniers submits `incrementWithValue` ≈ 76,3 s. Arithmétique
des incréments (346+21 757 incréments 3D ; 345+7 157 soumissions × seuil ≈ 2) : sans
correctif le compteur hôte plafonne à ≈ 22 103 < 23 195 — gel exact. **Ce gel devrait
disparaître avec `48da61e4`.**

### Diagnostic ajouté (non commité au 21/12/2026)

`SyncpointWaitEventImpl` journalise désormais le compteur hôte réel et le maximum de
comptabilité avec chaque attente (`host: {}, max: {}`), le garde d'identifiant étant
prévalué pour ne rien changer au comportement. `SyncpointManager::PeekSyncpointMaxValue`
(lit sans exiger de réservation, 0 sur identifiant invalide) a été ajouté pour cela.
Les prochains exports permettront de lire directement tout retard compteur/seuil.

### Action requise

1. **Recompiler/pusher l'APK depuis master (≥ `48da61e4`)** — les sessions testées
   tournaient sans le correctif syncpoint.
2. Rejouer TotK (chargement puis la zone où il gelait) et DBZ ; exporter à nouveau les
   diagnostics en cas de gel.
3. Si TotK gèle encore en « job-land » avec le correctif : les nouvelles lignes
   `host: {}`/`max: {}` diront si un retard de syncpoint subsiste ; sinon l'enquête
   portera sur le drapeau 0x1A05C05800 (qui le pose, et quel thread invité est censé
   réveiller T48).

## Pistes secondaires (non corrigées ici)

- `madvise(MADV_REMOVE)` échoue en « Permission denied » sur le backing du VMM
  (`kernel/memory.cpp:659`) : la mémoire libérée n'est pas relâchée, RSS stable à
  ~2,9 Gio dans cette session. Investiguer le type de backing (memfd/anonymous) et
  prévoir un repli (MADV_DONTNEED ou IGN) — sujet séparé, sans lien avec ce softlock.
- La formule `HasSyncpointExpired` non-signée (`(counterMax - T) >= (counterMin - T)`)
  rend `Success` quand `counterMin >= T` et `counterMax < T` (succès anticipé sans
  attente de fin GPU) — comportement amont conservé tel quel, mais à revisiter si des
  artefacts de rendu apparaissent après cette correction.
- Le chemin `host1x_channel.cpp` (NVDEC/VIC) utilise le même motif
  « comptabilité seule » pour `syncpointIncrs` ; sa validation posteriorie
  (`UpdateMin` + exception) le rend distinct et fonctionnel en pratique — laissé
  intact, à surveiller.
