# TotK — softlock de démarrage par famine de l'ordonnanceur — 21 décembre 2026

## Session analysée

Export `diagnostic-1797832290896-21084-a82f85e7-beaf0758.zip` : TotK (0100F2C0115B6000),
démarré à 05:51:30 UTC sur Samsung SM-G991U1 (Snapdragon 888, Adreno 660, Turnip
« PurpleVK T22-hotfix », Vulkan 1.4.325) — même appareil que les sessions de 05:15/05:16.

Gel très précoce : `fps: 0` pendant toute la session, premier watchdog à 12,9 s avec
**3 threads invités à 99 % CPU (T6, T7, T15)**, log coupé à 43,4 s, export à 05:52:25
(session inactive au moment de l'export). Contrairement aux sessions précédentes,
aucune phase syncpoint n'est atteinte : **1 seul submit GPU** dans toute la session
(2 entrées, `incrementWithValue` seuil 0), zéro attente de syncpoint, zéro incrément
3D — le jeu meurt au démarrage, avant le premier rendu.

## Chaîne causale (preuves dans les journaux)

1. **t=4,2 s** : T8 (handle 0xD02A, prio 47) appelle `SendSyncRequest` vers le handle
   0xD011 — d'après le flight recorder, un `fssrv::IStorage::Read` (le thread de
   chargement des fichiers).
2. **t=4,55 s** : le handler de service se termine correctement — les événements
   `ipc_result fssrv::IStorage` et `ipc_call end` sont enregistrés sur le tid de T8.
   Mais contrairement à T7 (qui enchaîne avec `svc_result returned`), **pas de
   `svc_result` pour T8** : le SVC guest ne revient jamais.
3. Le blocage est dans le destructeur de `SchedulerScopedLock` (svc.cpp SendSyncRequest) :
   `InsertThread(state.thread)` puis `WaitSchedule()` — T8 attend d'être en tête de la
   file du core 1 pour reprendre. `thread_activity` le confirme : état S,
   `futex_wait_queue_me`, activité `SvcSendSyncRequest` ouverte depuis 39,3 s au
   snapshot (43,5 s), `last_change` à 4,6 s.
4. Le watchdog montre **T8 dans la file du core 1** (`T6(p47) T5(p47) T8(p47) T16(p52)`)
   — il est bien en file, mais jamais programmé : **T6 (p47, même core) tourne en boucle
   JIT à 99 %** depuis ~4,5 s (pile invité identique sur les échantillons : même
   trampoline 0x804E4C2A0… que T48 dans la session du 30/11 — worker du système de jobs
   attendant des jobs).
5. Pourquoi T6 ne cède jamais : Strato ne préempte que les threads à
   `priority == preemptionPriority` (59 pour les cores 0-2, 63 pour le core 3 —
   convention HOS : **numéro bas = priorité haute**). T6/T8 sont en priorité 47 :
   purement coopératifs. Une boucle JIT sans syscall ne rend jamais la main →
   T6 monopolise le core 1 indéfiniment.
6. Pourquoi le load-balancing ne sauve pas T8 : fin de log en spam
   `Load Balancing T8: C1 (Early)` — `GetOptimalCoreForThread` rend la main tôt quand
   `affinityMask.count() == 1` : **le jeu a épinglé T8 au core 1** (affinité mono-cœur),
   migration impossible. T8 starve 39 s.
7. Conséquence en cascade : la réponse IStorage n'est jamais livrée → le pipeline de
   chargement s'arrête → les workers du système de jobs (T6, T7, T15) tournent en boucle
   en attendant des jobs qui n'arrivent jamais → gel total avant la première frame.

Sur du matériel réel (noyau préemptif), T8 aurait été exécuté à la prochaine timeslice
(~1-10 ms), la réponse aurait été livrée, les jobs auraient circulé et T6 aurait arrêté
de tourner. **Le gel est un défaut d'émulation, pas un deadlock du jeu.**

Note : la session du 05:16 (T48 à 95 % pendant 95 s, gel « job-land » à 119 s) appartient
à la même famille — un worker en spin qui bloque la progression du système de jobs. Le
correctif syncpoint (48da61e4) traite la cause de ce gel-là ; celui-ci traite la famine
qui l'aggrave et qui produit ce troisième gel au démarrage.

## Correctif (`kernel/scheduler.cpp`, non commité au 21/12/2026)

Préemption uniforme par timeslice, comme sur HOS :

1. `WaitSchedule` et `TimedWaitSchedule` : le timer de préemption (`PreemptiveTimeslice`
   = 10 ms) est armé pour **tout thread programmé**, plus seulement pour
   `priority == preemptionPriority`.
2. `UpdatePriority` : le timer n'est plus désarmé quand la priorité change (politique
   uniforme) ; le re-armement défensif reste.
3. `Rotate` : un signal périmé/dupliqué (thread plus en tête de file, non force-yieldé —
   possible quand timer de préemption et force-yield d'`InsertThread` se croisent)
   journalise `LOGE` et saute la rotation au lieu de lancer une exception. L'exception
   était mortelle : `Rotate` est appelé depuis le handler de signal (contexte JIT) et
   depuis les boucles `YieldPending` (nce.cpp:80/162, KThread.cpp:101) dont le catch
   tue le processus.
4. Commentaire dans `GuestSignalHandler` (aucun changement de comportement : `Rotate`
   ne peut plus lancer).

### Pourquoi c'est sûr

- Le timer est `CLOCK_THREAD_CPUTIME_ID` : il n'accumule du temps que pendant une
  **exécution réelle** du thread. Un thread bloqué (futex, attente d'événement) ne
  déclenche jamais — pas de tempête de signaux sur les threads inactifs.
- Tourner un thread **seul sur son core** est un no-op : la rotation le transfère à sa
  position de priorité et il reste le seul élément — la file le re-tête immédiatement,
  `WaitSchedule` retourne sans attente. Seuls les cores contents paient (un signal +
  une éplision par 10 ms de CPU par thread actif, ~0,1 %).
- Les threads coopératifs qui rendent la main par syscall restent identiques :
  `Rotate` désarme le timer (`DisarmPreemptionTimer`), il se ré-armera à la
  reprogrammation.
- `YieldPending` (signal reçu en contexte hôte) est consommé aux frontières SVC/hook —
  comportement existant, inchangé.
- Le timer existe déjà par KThread (créé sans condition dans le chemin d'exécution),
  l'armement universel n'introduit aucune nouvelle ressource.
- Sens de priorité vérifié (`IsHigherPriority(p, t) = p < t->priority`) : la rotation
  éplice T6 derrière ses pairs p47 et notifie le nouveau tête — la file suit un FIFO
  juste entre égales priorités, T8 obtient la main en ~10-20 ms au lieu de 39 s.

### Vérifications effectuées

- Revue ligne à ligne du diff (4 sites) et de tous les appelants de `Rotate`
  (nce.cpp:80/162, KThread.cpp:101, svc.cpp:324/332, handler de signal) et du timer
  (`ArmPreemptionTimer`/`DisarmPreemptionTimer`, `isPreempted`).
- Scénario du gel rejoué mentalement sur la file observée
  (`T6 T5 T8 T16`) : rotation de T6 → T5 puis T8 en tête → livraison IStorage.
- Aucun build APK possible sur cet appareil (ni NDK ni gradle) — la compilation et le
  test en jeu restent à faire.
- Pas de test automatisé : `Scheduler` dépend de KThread/NCE/DeviceState (stubs trop
  lourds pour un hôte hors projet) ; la validation est le retest sur appareil ci-dessous.

## Effets attendus au prochain export de diagnostics

- Le spam `Load Balancing T8: C1 (Early)` doit disparaître (T8 est programmé).
- TotK démarre au-delà de 4,2 s ; les spinners ne sont plus des gels permanents
  (le watchdog peut encore les signaler brièvement pendant les phases de spin légitimes).
- Si un gel survit : les lignes `host:`/`max:` des waits syncpoint (ajoutées le 20/12,
  non commitées) indiqueront un retard de syncpoint ; sinon vérifier dans
  `thread_activity.json` qu'aucun thread n'a d'activité SVC ouverte avec
  `last_change` vieux de plusieurs dizaines de secondes.

## Action requise

1. Committer/pusher les changements non commités : `kernel/scheduler.cpp` (ce
   correctif), `services/nvdrv/core/syncpoint_manager.h` +
   `services/nvdrv/devices/nvhost/ctrl.cpp` (diagnostic syncpoint host/max) et les
   rapports — puis rebuild de l'APK via la CI.
2. Rejouer TotK (démarrage + la zone du gel 05:16) et DBZ Sparking! ZERO.
3. Exporter à nouveau les diagnostics en cas de gel.
