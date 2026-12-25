# Diagnostic TotK / DBZ Sparking! ZERO — 22 décembre 2026

## Lots analysés

Archive jointe `diagnostics-5c12a001-bac6-4296-ae87-a0817b61f350.zip`
(exportée le 22/12/2026 à 05:21:41–46 UTC, non modifiée), contenant trois
sessions :

| Lot | Jeu | Session | Début UTC | Durée observée |
|---|---|---|---|---|
| `diagnostic-1.zip` | The Legend of Zelda: Tears of the Kingdom | `1797916592136-22607-e4b95bfc` | 05:16:32 | 233 s |
| `diagnostic-2.zip` | DRAGON BALL: Sparking! ZERO | `1797916506823-21836-a45fd6b3` | 05:15:06 | 73 s |
| `diagnostic-3.zip` | DRAGON BALL: Sparking! ZERO | `1797916303186-21350-9a9460dd` | 05:11:43 | 190 s |

Les trois sessions se suivent avec ~13 s d'écart (fin de l'une, lancement de
la suivante) et se terminent toutes sans `finish` explicite
(`interrupted_without_finish`, `native_crash.bin` vide) : elles ont
probablement été arrêtées manuellement entre les tests, ce n'est pas un crash
natif.

## Environnement commun

- Appareil : Samsung `SM-G991U1` (Galaxy S21 Ultra, `o1q`), Snapdragon
  `SM8350`, 8 cœurs, 8 Go de RAM (7,72 Go), Android 15 (SDK 35).
- Strato : `v2026.12.21-47a6e3e31ef8-master-f7230733c05a`, versionCode 5,
  commit `f7230733c05afb93336957cc4e7c377b925a0004` (inclut le correctif
  `43f360be` d'arrêt de la trace native après 32 Mio).
- Pilote : Turnip Adreno T22-hotfix (`vulkan.purple.so`, PurpleVK
  `25.3.0-devel git-ff008db792`, Vulkan 1.4.325, Adreno 660).
- Réglages : `isDocked=true`, `forceTripleBuffering=true`,
  `disableFrameThrottling=false`, `executorSlotCountScale=4`,
  `executorFlushThreshold=256`, `forceMaxGpuClocks=true`,
  `disableShaderCache=false`, `logLevel=1`, `validationLayer=false`.
- Options de diagnostic : `diagnostic_options.cfg = 2 1 1` (validation
  « Vulkan + synchronisation » demandée, capture shaders et trace native
  activées). La couche `VK_LAYER_KHRONOS_validation` n'étant pas disponible
  (`diagnostic_features.json` : `validation: unavailable`), le mode 2 n'a
  aucun effet ici.
- Mémoire disponible au lancement : ~4,13 Go (TotK), ~3,57 Go (DBZ-2),
  ~3,52 Go (DBZ-3).

## Confirmation du correctif de trace native

Les trois `session_trace_status.json` montrent le nouveau comportement attendu :

- `"enabled": true, "active": false, "budget_exhausted": true` ;
- `attempted_bytes ≈ 33 554 300–372` (32 Mio), `written_events ≈ 188 940–190 371` ;
- `budget_drops: 1` (arrêt immédiat au dépassement) ;
- pertes résiduelles uniquement pendant la phase initiale de collecte :
  `queue_drops` 162 009 à 372 173, `producer_contention_drops` 38 485 à
  102 155, contre 208 188 073 `queue_drops` et 35 231 182 contention sur
  l'ancienne session Hollow Knight avant correctif.

La trace s'arrête donc bien après les 32 Mio et n'alimente plus le coût
session entière. Les compteurs `recorder_status` restent modestes
(`total_events` 0,39 à 9,0 M selon la durée).

## 1. Tears of the Kingdom (`diagnostic-1`)

- **Performances** : après ~60 s de chargement (FPS 0–5 avec quelques pics),
  le jeu tient **30 FPS constants** : 29,8 en moyenne sur 60–120 s (min 21
  ponctuel), 30,0 sur 120–180 s (min 29) et 30,0 sur 180–233 s (min 29).
  Dernier échantillon : 29,97 FPS, frametime 33,37 ms. C'est le rythme cible
  habituel de TotK.
- **CPU** : moyenne 276 % d'un cœur sur la timeline (max 390,9 %), 109 threads
  hôtes en fin de session.
- **Mémoire** : RSS en forte croissance au démarrage puis très élevé :
  médiane 3 090 Mio, **pic à 3 818 Mio** vers ~83 s, ~3 030 Mio en fin de
  session. Sur 8 Go cela reste viable mais laisse peu de marge si d'autres
  applications sont ouvertes (risque LMK).
- **GPU / shaders** : 330 484 draw, 15 522 soumissions, 5 906 présentations
  (`recorder_status`) ; la trace initiale contient 304 `pipeline_shader` et
  221 `shader_compile`. Aucun crash natif.
- **Divers** : `IPrepoService::SaveReportWithUser` non implémenté (10 appels,
  sans impact visible), quelques appels `am::ISelfController` stubbés.
- Conclusion : TotK est stable à 30 FPS sur ce téléphone ; seul point de
  vigilance, l'empreinte mémoire de ~3–3,8 Go.

## 2. DRAGON BALL: Sparking! ZERO — tentative 1 (`diagnostic-3`)

- **Symptôme** : blocage complet, **0 FPS pendant 190 s** ; seuls 3 frames et
  3 présentations enregistrés, 0 draw, 0 dispatch. RSS stable autour de
  925–938 Mio, pas de pression mémoire, pas de crash natif.
- **Thread principal bloqué** : `HOS-3` (tid 21450, handle `0xD012`) tourne en
  **boucle utilisateur à 99 % d'un cœur** (`thread_activity` :
  `cpu_percent_one_core = 99,04`, état `R`, 12 119 appels SVC). Le watchdog
  signale en continu `where HOS-3 is running` avec les mêmes PC :
  `0x80BD0A2F8`, `0x80BD0A300`, `0x80BD0A358`, `0x80BCFFDB4`, et
  `0x8C08A6090` ; la pile invoquée remonte régulièrement par
  `0x801FD8EE8 → 0x8020EBC24 → ... → 0x803CA32F8 → 0x80BD02578 →
  0x80BD08B54 → 0x80BD08B00`.
- **Chronologie** : la trace démarre à `ns 702,04 s` (`session_start`) et le
  budget de 32 Mio est épuisé à `ns 714,29 s` (soit ~12,25 s après le début
  de la collecte, ~177 s avant la fin de la session). Les derniers événements
  tracés de `HOS-3` datent de `ns ≈ 705,24 s` (~3,2 s après le début de la
  collecte, frame 3). Ensuite `HOS-3` n'émet plus aucun SVC : il tourne en
  espace invité sans jamais rendre la main, tandis que les autres threads
  (`HOS-27`, `HOS-28`, `HOS-29`, etc.) continuent normalement (sleeps,
  `WaitProcessWideKeyAtomic`, transactions binder).
- **Watchdog** : `hang_snapshot.json` : `trigger =
  no_completion_or_present_10s`, `suspect = guest_wait_loading_or_idle`,
  `proven_cause = false`. Le snapshot montre 31 threads invités, la plupart
  endormis ; le scheduler ne fait tourner que quelques threads.
- **Interprétation** : ce n'est plus un surcoût de trace (celle-ci est bien
  arrêtée), ni un problème GPU (aucun draw après la frame 3) ni mémoire. C'est
  un **blocage côté invité** : le thread principal tourne en boucle active
  dans du code utilisateur, sans appel noyau, depuis ~3 s après le début de la
  collecte. L'analyse détaillée (section 4) montre une primitive de verrou
  utilisateur en attente active ; aucun bug du noyau Strato n'a pu être
  démontré, mais les mots mémoire des verrous n'ont pas été capturés.
- **Divers** : `IHidServer::StartSixAxisSensor` non implémenté (40 appels),
  `Shader Compiler (Shader): (STUBBED)` 8 fois, `nifm::IRequest` partiellement
  stubbé ; rien d'évidemment bloquant.

## 3. DRAGON BALL: Sparking! ZERO — tentative 2 (`diagnostic-2`)

- **Symptôme** : cette fois le jeu démarre : ~30 s de chargement à 0 FPS
  (threads invités actifs, watchdog `guest_wait_loading_or_idle`), puis
  **29–30 FPS** vers 36–45 s, une chute à 20 FPS vers 54 s, retour à 29,9 FPS
  vers 63 s, puis 0 FPS à 72–73 s avec chute du CPU à 17 % et du nombre de
  threads de 94 à 56 (probable fermeture/arrêt de l'émulation par
  l'utilisateur, cohérent avec l'absence de `finish`).
- **Performances pendant le jeu** : CPU moyen 213 % d'un cœur (max 319 %),
  RSS médian 2 098 Mio, **pic 2 727 Mio**.
- **Rendu** : 10 484 draw, 10 473 soumissions, 815 présentations.
- **Watchdog** : `no_completion_or_present_10s` pendant le chargement
  initial ; `HOS-42` signalé actif à ~11 s et ~32 s, puis plus de blocage
  jusqu'à la fin.
- Conclusion : DBZ peut fonctionner à ~30 FPS sur cette configuration ; le
  blocage de la tentative 1 est donc **intermittent** (plutôt qu'un échec
  systématique). La tentative 2 confirme aussi que la charge mémoire monte
  jusque ~2,7 Go.

## 4. Analyse approfondie du blocage DBZ (`diagnostic-3`)

Méthode : cartographie des modules invités d'après `emulation.log`, lecture
des fenêtres de code et des dumps de registres des rapports complets du
watchdog (#5, #35, #65), corrélation avec `session_trace.jsonl`,
`thread_activity.json` et `hang_snapshot.json`, puis revue du code noyau
Strato (`KProcess.cpp`, `svc.cpp`) comparé à Atmosphère. Les binaires invités
de DBZ n'étant pas disponibles sur le téléphone, la symbolisation exacte des
fonctions n'est pas possible.

### 4.1 Cartographie des modules invités

D'après le loader, `rtld.nso` `.text` est à `0x800001000` ; `main.nso` a son
`.patch` à `0x800005000` puis son `.text` de `0x800014000` à `0x8055B6000`
(rodata `0x8055B6000`–`0x807CE2000`, data au-delà) ; `subsdk0.nso` `.text`
`0x80B53D000`–`0x80B87C000` ; `sdk.nso` `.patch`
`0x80BBD7000`–`0x80BBD9000`, `.text` `0x80BBD9000`–`0x80C1B6000`. La région
`.patch` contient les trampolines NCE (SaveCtx/LoadCtx/trampoline SVC,
trampolines MRS/MSR), pas du code invité d'origine. Exemple confirmé :
`0x80BD0A320: b 0x80BBD7A70` cible un `mrs x8, tpidr_el0` patché, suivi de
`ldr x8,[x8,#504]; ldr w8,[x8,#432]` (lecture d'un handle/identifiant de
thread dans le TLS invité).

### 4.2 `HOS-3` (tid 21450, handle `0xD012`) : attente active multi-PC

- État : 99,0 % d'un cœur, état hôte `R`, `wchan 0`, `completed_calls=12119`,
  `lost_updates=0` ; scheduler du cœur 2 : `T3(p44) T7(p45) T8(p45)`.
- **Aucun SVC depuis le dernier `ArbitrateUnlock` (`0x1b`, `last_resource=27`,
  `last_result_raw=0`) terminé à `ns 705236549469`**, soit ~186,7 s avant le
  snapshot `thread_activity.json` (`ns 891973604345`) : `active: []`. Le
  dernier appel tracé de `HOS-3` est `SignalProcessWideKey(0x8C0714830, 1)`
  commencé à `ns 705236527` (juste avant cet `ArbitrateUnlock`).
- `HOS-3` n'est **pas bloqué sur un PC unique** mais boucle activement dans
  du code invité, sans SVC, via deux chemins récurrents :
  1. `main.nso` `0x801FD8EE0..0x801FD8F5C` appelle le helper `sdk.nso`
     `0x80BCFFDA4` (avec `x19=0xB806A7AA0`), qui compare `x8` à `x20`, appelle
     `0x80C199CD0(x19+24)`, puis en cas de succès écrit `[x19+16]=x20`,
     `[x19+8]=w8` et retourne 1 (retour 0 sinon) ; l'appelant teste ensuite
     `ldrb w8,[x19,#27]`.
  2. `main.nso` `0x801FD45E8`/`0x801FD41A0`/`0x801FD50F8`/`0x801FD8EE0`
     appellent `sdk.nso` `0x80BD0A2xx`/`0x80BD0A314` : prologue
     `sub sp,sp,#0x20; stp x29,x30,[sp,#16]; add x29,sp,#16; b 0x80BBD7A70`
     (lecture TLS patchée), puis boucle compare/LLSC `clrex` testant
     `tbz w8,#30` (bit `HandleWaitersBit` = `1<<30`, `0x40000000`), et en cas
     de contention appel au helper `0x80BD31AD0` (cible du `bl` à
     `0x80BD0A35C`). C'est la boucle d'une **primitive de verrouillage
     utilisateur** (type mutex Horizon) qui attend la libération d'un mot
     verrou sans repasser par le noyau.
- PC `sdk` récurrents : `0x80BCFFDB4`/`DCC`/`DD0`,
  `0x80BD0A2F0`/`2F4`/`2F8`/`300`/`31C`/`358`, `0x80BBD7A58`/`75DC`/`7A80`.
  Piles récurrentes : `0x801FD8EE8 → 0x8020EBC24 → ... → 0x803CA32F8 →
  0x80BD02578 → 0x80BD08B54 → 0x80BD08B00` (et `0x801FDxxx → ... →
  0x80001AAE8 → 0x800014BCC → 0x80BD02578 → 0x80BD08B54 → 0x80BD08B00`).
- Dumps watchdog : `X19=0xB806A7AA0` (objets/pointeurs `0x80864E4C8`,
  `0x80864E5C0`, et `0x8A074B8E0`/`0x8A074BAA0`/`0x8A074BAE0` à +32/+40/+48) ;
  `X21=0x8C08A6090` contient 1 ; `X22=0xB806A7C10` contient `0x101` ;
  `X23=0xB806A7BF8` vaut 0 (et `0xB806A7C28` contient le handle `0xD012`) ;
  `X26=0x809227A18` contient `0x612F3696` ; `X28=0x19A22351C8` pointe vers
  des chaînes (`/Engine/EngineMa...`). Au #65 (`PC 0x80BD0A31C`) :
  `X20=0x8092A84E8` (1), `X24=0x809227A18`, `X26=0xB806A7C84` (4),
  `X27=0xB806A7AA0`, `X28=0xB806A7C88` (4).

### 4.3 `T24` et `T23` : attentes conditionnelles

| Thread | Handle | Attente finale | Début `ns` | Âge au snapshot | État hôte |
|---|---|---|---|---|---|
| `T24` (tid 21477) | `0xD048` | `WaitProcessWideKeyAtomic(mutex 0x8C071482C, clé 0x8C0714830, timeout -1)` | 705249205719 | ~186,7 s | `S`, `futex_wait_queue_me` |
| `T23` (tid 21476) | `0xD047` | `WaitProcessWideKeyAtomic(mutex 0x8C0714D9C, clé 0x8C0714DA0, timeout -1)` | 705249173219 | ~186,7 s | `S`, `futex_wait_queue_me` |

Chronologie tracée :

- `T3` signale `0x8C0714830` (`SignalProcessWideKey`, count 1) à
  `ns 705236527` puis débloque le mutex à `705236549` ; `T24` n'appelle son
  premier `WaitProcessWideKeyAtomic` sur `0x8C0714830`/`0x8C071482C` que
  **0,8 ms plus tard**, à `ns 705237342` : il manque le signal et dort
  jusqu'à `705245597`.
- `T23` réveille alors `T24` : `SignalProcessWideKey(0x8C0714830, 1)` à
  `705245348`, `ArbitrateUnlock(0x8C071482C)` à `705245371`, puis
  `ArbitrateLock(handle 0xD048, 0x8C071482C, tag 0x8000)` complété à
  `705245414`. `T24` réacquiert le mutex et le libère (`ArbitrateUnlock`) à
  `705245601`, fait des `MapMemory` et signale/libère `0x8C0721350`,
  `0x8C07212C0`, `0x8C07212BC`. `T23` enchaîne `ArbitrateUnlock` (0x8c071482c)
  et `ArbitrateLock(T24, ...)` (tags `0x8000`/`0x10000`) jusqu'à
  `705246228` ; son dernier `ArbitrateLock` est à `705246246` (fin non tracée).
- Ensuite `T24` se met en attente finale sur `0x8C071482C`/`0x8C0714830` à
  `705249205719` et `T23` sur `0x8C0714D9C`/`0x8C0714DA0` à `705249173219`.
  Ces deux appels tombent dans un trou de trace ; l'état final provient de
  `thread_activity.json` / `hang_snapshot.json`. Le watchdog ne voit qu'un
  seul waiter par clé : `key 0x8C0714830: T24` et `key 0x8C0714DA0: T23` ;
  aucun thread n'est enregistré sur `0x8C071482C` en tant que propriétaire
  actif / autre waiter.
- `HOS-23` et `HOS-24` ont `cpu=0 %`, `lost_updates=0`, plus aucun réveil
  depuis ~186,7 s.

### 4.4 Trace native : budget et trous

Le budget de 32 Mio est épuisé à `seq 350949` (`ns 714291764726`, ~12,25 s
après `session_start`), avec `budget_exhausted=true`, `written_events=188940`,
`budget_drops=1`, `queue_drops=162009`,
`producer_contention_drops=38485`. Les trous de séquence observés sont :
`17633→21341` (3707), `41412→63707` (22294), `80090→141003` (60912),
`157386→202427` (45040), `218810→246352` (27541) et `262735→265251` (2515,
de `ns 705246428` à `705430587`). Le dernier événement tracé est
`ns 714291764726`. La fin de l'appel `SignalProcessWideKey` de `T3` et les
attentes finales de `T23`/`T24` tombent dans les pertes/après l'arrêt du
budget : la conclusion sur l'état final ne peut donc reposer que sur
`thread_activity`/`hang_snapshot`, pas sur la trace.

### 4.5 Revue noyau Strato / Atmosphère

- `KProcess::ConditionVariableSignal`/`ConditionVariableWait`,
  `MutexLock`/`MutexUnlock`, `WaitForAddress`/`SignalToAddress` et les SVC
  `ArbitrateLock`/`ArbitrateUnlock`/`WaitProcessWideKeyAtomic`/
  `SignalProcessWideKey` ont été comparés à
  `KConditionVariable::Wait`/`Signal`/`SignalImpl` d'Atmosphère.
- `syncWaiterMutex` est un `std::recursive_mutex` : l'appel réentrant à
  `MutexUnlock` depuis `ConditionVariableWait` n'est pas un auto-deadlock.
- Le handoff CAS(`0 → tag`)/pose du bit `HandleWaitersBit`/ajout au owner via
  `MutexLock`, l'écriture `nextOwner->waitTag | (hasWaiters ?
  HandleWaitersBit : 0)`, le transfert des waiters restants dans `MutexUnlock`
  et le retour immédiat d'`ArbitrateLock` lorsque `*mutex !=
  ownerHandle|HandleWaitersBit` correspondent à la sémantique Horizon.
- Le timeout utilisé par `T23`/`T24` est `-1` : le chemin `TimedWaitSchedule`
  de `ConditionVariableWait` n'est pas impliqué. Les résultats des appels SVC
  tracés sont 0 (`last_result_raw=0`).
- Aucune divergence Strato **démontrée** n'a été identifiée. La seule
  particularité notable est que `T24` s'est inscrit 0,8 ms après le signal de
  `T3` (course normale côté invité, rattrapée par le signal de `T23`), et que
  le mutex `0x8C071482C` est réutilisé par `T24` en attente finale alors que
  `T3` n'a plus émis de SVC depuis 186 s.

### 4.6 Interprétation et limites

Le tableau est celui d'un **livelock/attente active dans une primitive de
verrouillage en espace utilisateur** de `sdk.nso`/`main.nso` : `HOS-3` tourne
en boucle (`compare`/LLSC/`clrex`, test `HandleWaitersBit`, helper
`0x80BD31AD0`) sans jamais entrer dans le noyau, tandis que `T23` et `T24`
sont endormis sur des clés de variables conditionnelles. Cela n'est pas un
deadlock du noyau Strato (aucun thread n'est bloqué dans un mutex/CV noyau
avec un état incohérent visible, les autres threads progressent, le scheduler
et le watchdog fonctionnent). L'origine la plus probable est un état de mot
de verrou/carte d'objets invité incohérent (propriétaire obsolète, bit
`HandleWaitersBit` resté posé, ou machine à états d'un moteur en attente d'un
thread qui ne signalera plus), soit par un bug de logique invité, soit par une
course déclenchée par le timing de l'émulation. Un bug Strato **antérieur**
dans un `ArbitrateUnlock`/`SignalProcessWideKey` qui aurait laissé un mot de
mutex invité dans un état faux reste théoriquement possible, mais n'est pas
démontré par les données disponibles : les valeurs mémoire exactes des mots
mutex/clés (`0x8C071482C`, `0x8C0714830`, `0x8C0714D9C`, `0x8C0714DA0`) et
du mot verrou lu par `HOS-3` ne sont pas dans les watchdogs.

## Points d'attention / suite

1. Le correctif de trace `43f360be` est bien embarqué et actif dans ce build :
   les compteurs `active=false`, `budget_exhausted=true` et la forte baisse
   des pertes le confirment.
2. Le blocage DBZ (tentative 1) est une attente active invité de `HOS-3` dans
   une primitive de verrou utilisateur (`sdk.nso` `0x80BD0A314`/`0x80BCFFDA4`,
   bit `HandleWaitersBit`), doublée d'attentes CV de `T23`/`T24` ; la revue
   Strato/Atmosphère n'a pas révélé de bug noyau. Pour départager bug invité
   et corruption d'un mot de mutex, il faudrait un watchdog enrichi (dump des
   mots aux clés `0x8C071482C`/`0x8C0714830`/`0x8C0714D9C`/`0x8C0714DA0` et
   du mot lu par `HOS-3`, ou anneau noyau ciblé indépendant du budget de
   32 Mio), idéalement avec les NSO et build IDs de DBZ pour symboliser.
3. TotK : 30 FPS stables ; surveiller les ~3,0–3,8 Go de RSS.
4. Les sessions portent `validation mode 2` alors que la couche de validation
   Vulkan est absente ; laisser le mode 0 pour éviter une configuration
   trompeuse.

---

# Nouveau lot du 23 décembre 2026 — gel de TotK (`diagnostic-1`) et fin de DBZ (`diagnostic-2`)

Archive jointe du 23/12 extraite sans modification dans
`/data/user/0/ai.antigem/files/usr/tmp/diag_new/` (`diagnostic-1` = TotK,
`diagnostic-2` = DBZ).

Environnement : Samsung SM-G991U1 (S21 Ultra, SM8350, 8 Go, Android 15 /
SDK 35), Turnip T22-hotfix (`vulkan.purple.so`, Vulkan 1.4.325), Strato
`v2026.12.21-47a6e3e31ef8-master-39cad177adc9` (commit
`39cad177adc915fb928a53b1dfe8a6b2299af98d`, versionCode 5). Options de
diagnostic toujours `2 1 1` (couche de validation absente, sans effet).

Trace native : le correctif 32 Mio (`43f360be`) fonctionne
(`budget_exhausted=true`, `active=false`,
`attempted_bytes=33 554 287` pour TotK et `33 554 388` pour DBZ,
`written_events=186 867` / `186 806`, `queue_drops=163 540` / `313 875`,
`producer_contention_drops=81 355` / `63 444`). En revanche, 32 Mio sont
épuisés en ~10 s de collecte (trace jusqu'à ~61 548 s, soit ~10 s après le
début de session) : la période du gel (~64–107 s) n'est pas couverte.

## 1. TotK — gel actif (`diagnostic-1`)

- Session `1798051942303-24151-d793953c`, pid 24151, 23/12/2026
  18:52:22 UTC, 115 s observées.
- **FPS** : chargement jusqu'à ~35 s, puis ~30 FPS jusqu'à 65 s ;
  chute à **10 FPS à 66,054 s** puis **0 FPS jusqu'à 115 s**.
- **Processus** : CPU ~170–190 % d'un cœur en fin de capture (178,5 %),
  107 threads hôtes, RSS ~2,47 Go. `recorder_status` : 70 047 draws,
  1 410 dispatches, 4 772 submissions = 4 772 completions, 1 360
  presents.
- **`hang_snapshot.json`** : `trigger=no_completion_or_present_10s`,
  `suspect=guest_wait_loading_or_idle`, `proven_cause=false`, 32
  échantillons (threads hôtes endormis dans libc/futex).
  `core 1 (preemptive from priority 59)` contient dans l'ordre
  `T48(p44) T5(p48) T24(p51) T16(p52) T42(p53) T55(p53) T27(p54)` ; les
  cœurs 0, 2 et 3 sont vides. T48 (handle `0xD06F`, tid 24333, p44) est
  à ~97 % CPU en espace invité ; T5, T24, T16, T42, T55 et T27 sont à
  0 % (`futex_wait_queue_me`) et **absents de `syncWaiters`** : ils sont
  en file d'attente du scheduler derrière T48 sur C1.
- **Watchdog #30 (66,058 s) → #50 (106,709 s)** : HOS-48 (tid 24333)
  reste bloqué sur le PC `0x804E43820` pendant plus de 40 s, à 95–97 %
  CPU, `wchan=0`. État noyau : 2 threads running (HOS-48 et
  Sky-Watchdog), 105 sleeping. T5/T24/T16/T42/T55/T27 restent en
  `S`/futex.
- **Désassemblage ARM64 du SDK** :
  - variante A (`0x804E43820`) :
    `strh w23,[x22,#0x100]` (écriture de `ThreadLocalRegion::DisableCounter`),
    puis `ldaxr w8,[x21]` sur le mot verrou (`X21=0x180A57A178` =
    objet A + 0x18, valeur 1), `cbz w8,0x804E43840` ; si le mot est
    non nul : `strh wzr,[x22,#0x100]` puis boucle (`wfe`) ;
  - variante B (`0x804E42F44`) symétrique : `strh w19,[x28,#0x100]`,
    `ldaxr w8,[x26]`, `cbz w8,0x804E42F64`.
- **Objets et attentes** : A (`0x180A57A160`) et B (`0x180A58F530`)
  sont deux nœuds adjacents d'une liste doublement chaînée
  (`A.next = B+0x40`, `B.prev = A+0x40`), avec `+0x18 = 1` (mot verrou)
  et `+0x28` utilisé comme clé de `WaitForAddress`/`SignalToAddress`.
  Chronologie de fin : T27 signale `A+0x28` à 64,023808 s, T5 signale
  `B+0x28` (`0x180A58F558`) à **64,026362 s** (dernier SVC de T5), puis
  T48 enchaîne plusieurs SVC jusqu'à `WaitForAddress(0x180A43F938)` à
  **64,318721 s** (réponse `InvalidState`, retour immédiat au code
  invité) ; plus aucun SVC de T48 ensuite, et GPFIFO/DequeueBuffer
  continuent jusqu'à ~64,417 s.
- **Cause identifiée** : Strato n'implémentait pas la sémantique HOS de
  `ThreadLocalRegion::DisableCounter` / `InterruptFlag` (épinglage de
  thread et SVC `0x36 SynchronizePreemptionState`). T5 (p48) a été
  préempté à 64,026 s alors qu'il venait d'entrer en section critique
  utilisateur (`DisableCounter ≠ 0`), au profit de T48 (p44) qui a
  ensuite tourné en boucle invitée sur le verrou A détenu par T5,
  restant devant T5 dans la file de C1 et l'affamant définitivement.
  Ce n'est ni un crash natif (`native_crash.bin` vide), ni un SVC
  bloqué, ni un repli JIT (`nce_fallback.jsonl` : aucune défaillance).

## 2. DBZ — arrêt d'activité (`diagnostic-2`)

- Session `1798051868349-23189-a9601856`, pid 23189, 23/12/2026
  18:51:08 UTC, 63 s observées.
- **FPS** : ~29 FPS de 30 à 57 s, 9 FPS à 57 s, 21 FPS à 59 s,
  18 FPS à 60 s, **0 FPS à 63 s**. Threads hôtes **94 → 47**, CPU
  **24,9 %**, RSS 2,63 Go. `recorder_status` : 9 450 draws, 5 153
  dispatches, 7 519 submissions = 7 519 completions, 780 presents.
- `hang_snapshot.json` : même déclencheur
  (`no_completion_or_present_10s`, `guest_wait_loading_or_idle`,
  `proven_cause=false`, 32 échantillons), `waiters` inexploitable
  (verrouillé, cœur 2 verrouillé), `thread_activity.json` avec
  `lost_updates=3` et 55 threads.
- Cette signature (effondrement du nombre de threads et du CPU, sans
  boucle invitée à 100 %) correspond à un arrêt/retour UI de
  l'émulation, différente du gel actif de TotK ; pas de crash natif,
  session sans `finish` (`status=running`, `finish_reason=null`).

## 3. Correctif de préemption utilisateur appliqué

- `KThread` : ajout de `isUserPinned` / `userPinnedPriority` ;
  lecture-écriture de `DisableCounter` (`tpidrro_el0 + 0x100`) et
  `InterruptFlag` (`+0x102`) ; `PinForUserPreemption()` fixe la
  priorité épinglée (`min - 1`, soit -1) sans modifier `basePriority` ;
  `UnpinUserPreemption()` rétablit l'état non épinglé ;
  `UpdatePriorityInheritance()` utilise la priorité épinglée tant que
  le thread est épinglé (une donation PI plus forte reste respectée).
- `Scheduler::GuestSignalHandler` : sur signal `Yield`/`Preemption`,
  `TryPinCurrentThreadForPreemption()` vérifie le thread courant ; si
  `DisableCounter ≠ 0`, il écrit `InterruptFlag = 1`, épingle le thread
  (priorité -1, remise en tête de file de son cœur, nettoyage de
  `forceYield`/`pendingYield`) et ne fait ni `Rotate` ni `WaitSchedule`.
  Un thread déjà épinglé reste protégé jusqu'au SVC `0x36`, même si le
  invité a déjà remis `DisableCounter` à 0.
- `svc::SynchronizePreemptionState` (SVC `0x36`, entrée ajoutée à la
  table) : si le thread est épinglé, efface `InterruptFlag`, le
  dépingle, recalcule sa priorité d'héritage et appelle `YieldThread`
  sur lui-même ; la préemption différée est délivrée par la boucle
  `YieldPending` post-SVC (`Rotate(false)` + `WaitSchedule`).
- `Scheduler::UpdatePriority` n'arme pas le timer de préemption sur un
  thread épinglé.
- Watchdog : `DescribeThread` expose désormais `pinned` et
  `DisableCounter`/`InterruptFlag` du TLR.
- Validation hôte : `tools/scheduler_tests` et
  `tools/synchronization_tests` passent (dont le scénario T48 p44 /
  T5 p48 avec `DisableCounter=1`, l'inversion de file, et le yield au
  SVC `0x36`). Tests compilés avec `clang++`/`g++`, ASan/UBSan ; le
  test `tools/diagnostics_tests/watchdog.py` n'a pas pu être rejoué
  localement faute de sous-module `fmt` présent, la compilation CI
  Android le vérifiera.
- Limite : le code invité exact après `0x804E43840`/`0x804E42F64`
  reste non désassemblé (NSO non récupérés), le mécanisme est établi
  par la sémantique HOS/Atmosphère et les traces SVC. Validation sur
  S21 après build CI et relance du pont Scropy à faire.

# Nouveau lot du 24 décembre 2026 — chute TotK à 48 s et arrêt DBZ

Archive jointe `diagnostics-30d218fa-170f-4ed5-b553-1d7ea90fc785.zip`
(original non modifié), extraite dans
`/data/user/0/ai.antigem/files/usr/tmp/diag_24_new/`. Deux sessions,
build `v2026.12.22-39cad177adc9-master-c3410b508336` (versionCode 7,
commit `c3410b508336e366ef368004716054bf6f560148`, avec le correctif trace
32 Mio et le premier correctif d'épinglage utilisateur), même S21 Ultra,
Turnip T22-hotfix, validation indisponible :

| Session | Jeu | Session ID | Début UTC | Durée | Fichier |
|---|---|---|---|---|---|
| `diagnostic-1` | DRAGON BALL: Sparking! ZERO | `1798128776512-11030-31e31878` | 24/12 16:12:56 | 72 s | `diagnostic-1` |
| `diagnostic-2` | Tears of the Kingdom | `1798128627685-7120-4e69530c` | 24/12 16:10:27 | 143 s | `diagnostic-2` |

Réglages effectifs identiques (`isDocked=true`, `forceTripleBuffering=true`,
`executorSlotCountScale=4`, `executorFlushThreshold=256`,
`shader_cache=enabled`, `freeGuestTextureMemory=false`,
`enableFastGpuReadbackHack=true`, `disableShaderCache=false`).

## 1. TotK — chute durable à 48 s (`diagnostic-2`)

- **Timeline** : 30 FPS jusqu'à 47 s, puis **19,98 FPS à 48 s**,
  **0 FPS à 49–52 s** (CPU 298–540 % d'un cœur), puis **1–8 FPS de 53 à
  143 s** avec 208–676 % CPU. 108 threads hôtes dès 45 s.
- **Mémoire** : RSS maximal **3,87 Gio (4,15 Go)** à 46 s, chute à ~3,53 Gio
  à 50 s puis ~1,62 Gio vers 108–110 s, avant une remontée à ~2,0 Gio à
  143 s. Budget Vulkan supporté mais désactivé (`vulkan.json`), aucune
  famine mémoire mise en évidence.
- **GPU / GPFIFO** : dernière `QueueBuffer` à 46,613 s, silence
  `SubmitGpfifo`/`QueueBuffer` de ~4,4 s (46,9–51,337 s), reprise avec
  `SubmitGpfifo numEntries=4857`, rafale 689/687/675… puis gros submits
  (11 802, 11 790, 12 415, 12 418, 7 821, 17 920, 13 281). Quatre
  `texture GetView` à 48,37–48,66 s puis quatre à 51,4–51,8 s ; rafales
  `nvmap Alloc`/`Create` (handles 16120→16172) à 52,32–55,96 s.
- **Preuve de compilation de pipelines** : au chargement,
  `PipelineManager: Loaded 1119 graphics pipelines in 1616ms` à 1,812 s
  (cache sérialisé à 1,850 s, `0x296D31` octets). La map atteint
  `#3228` à 141,5 s, soit **~2 109 pipelines graphiques neufs créés en
  runtime**, avec 8 threads `BS::thread_pool` (Thread-4..11) à 374–432
  appels `pipeline_compile` chacun. Seuls ~159 binaires shader invités et
  ~161 SPIR-V distincts sont capturés pour ~3 228 pipelines : forte
  redondance de compilation, car `ShaderManager` ne cache pas les shaders
  traduits et `MakePipelineShaders` re-parse/traduit/émet le SPIR-V et crée
  les modules Vulkan à chaque nouveau pipeline, synchronement sur GPFIFO
  sous `poolMutex` (seuls les `vkCreateGraphicsPipelines` sont parallèles).
- **Blocage sur un pipeline neuf** : frame 1433, 239 draws en 4,96 ms
  (GPFIFO actif jusqu'à `117589369149829` ns puis silence ~183 ms ; aucun
  `submit_begin` après `117589362799516`, tid 7178, cycle 7968830).
  Pipeline `#3227` créé à `117589327730298` ns compilé en 461 µs ;
  `#3228` créé à `117589347691443` ns, `pipeline_compile` du Thread-7
  (tid 7200) encore actif >204,5 ms au snapshot `117589552194725` ns,
  bind de `#3228` à `117589347781391` ns. Le thread `Sky-CmdRecord` attend
  donc le `pipeline.get()` synchrone de `SetPipelineFutureCmdImpl::Record`
  pendant la compilation. Les watchdogs #20..#65, les HOS-1/HOS-48 en
  `SvcWaitForAddress` (~147,8 ms) et l'activité GPFIFO confirment une
  attente fonctionnelle, pas un fence/mémoire/CPU mort.
- **Flight recorder** : frames 1426–1433, 2 006 884 draws, 10 948
  dispatches, 18 406 submissions/completions, 1 433 présents ;
  25,8 M événements, 481 258 drops, 25 795 461 overwritten, 17 740
  artefacts drops. Les 5 `gpu_pushbuffer` encore marqués actifs dans
  `thread_activity.json` sont un artefact des mises à jour `Begin`/`End`
  perdues par `try_lock` dans `ThreadActivities::Update`
  (`lost_updates=8`), pas des appels réellement bloqués.
- **Fin de session** : pas de crash natif (`native_crash.bin` vide),
  `session.json` reste `status: running`, `finish_reason: null`,
  `manifest.json` indique `interrupted_without_finish: true`. La fermeture
  UI tue le processus dans `returnFromEmulation()` avant que le `finally`
  Kotlin n'appelle `finish("native_returned")`.

**Cause principale confirmée** : transition/chargement de nouvelle zone à
48 s déclenchant une tempête de compilation de ~2 109 pipelines inédits,
aggravée par l'attente synchrone du `pipeline.get()` sur `Sky-CmdRecord`.
La compilation shader redondante et la sérialisation du cache uniquement au
prochain lancement expliquent la durée de la chute. Ce n'est ni un blocage
fence/mémoire/CPU mort, ni un crash natif.

## 2. DBZ — arrêt en fin de test (`diagnostic-1`)

- **Timeline** : 0 FPS pendant le chargement 10–44 s, 17 FPS à 45 s,
  29–30 FPS de 50 à 68 s, puis 19,96 FPS à 70 s, 12,99 à 71 s et
  **0 FPS à 72 s**. Threads hôtes **94 → 55** à 71 s, CPU **32,2 %**,
  RSS ~2,65 Gio. `recorder_status` : 9 207 draws, 4 711 dispatches,
  6 117 submissions = 6 117 completions, 827 présents.
- `hang_snapshot.json` (`no_completion_or_present_10s`,
  `guest_wait_loading_or_idle`, `proven_cause=false`, 32 échantillons) :
  cœur 1 `T3(p44) T42(p44)`, cœur 2 verrouillé, attentes multiples sur
  clés de synchronisation ; pas de boucle invitée à 100 %.
- Même signature que l'arrêt DBZ du 23/12 : sortie/fermeture UI utilisateur
  (effondrement simultané des FPS, du CPU et des threads jusqu'à 55), sans
  crash natif ni preuve de gel actif. Session elle aussi laissée
  `status: running` (`interrupted_without_finish`).

## 3. Scores de l'outil de diagnostic

- **Timeline** : 1 Hz fidèle pour FPS/CPU/RSS/threads hôtes (72 et 144
  échantillons), mais `draws`, `dispatches`, `pipelines_compiled`,
  `gpu_allocated_bytes`, `guest_thread_count` toujours `null` dans ce lot
  (`collector.json` les classait dans `unavailable_in_this_delivery`).
- **Pins/syncs** : `emulation.log` diag-2 compte 55
  `PinThreadForUserPreemption` contre 53 `SynchronizePreemptionState`.
  L'écart n'est pas un bug de sémantique mais un effet du rate-limit des
  logs (~8 lignes/s par site) ; les événements de trace explicites
  `user_preemption_pin`/`user_preemption_unpin` permettent de récupérer
  l'appariement.
- **`thread_activity.json`** : `lost_updates=8` sur TotK, `lost_updates=2`
  sur DBZ, d'où des appels actifs périmés ; corrigé côté producteur par un
  verrou bloquant court dans `ThreadActivities::Update`.
- **Cycle de vie** : les deux sessions restent `running` faute de `finish`
  lors d'une sortie UI, ce qui fausse `manifest.json` et l'export
  (`interrupted_without_finish`).

## 4. Correctifs, tests et intégration CI (24–25/12)

Commits poussés sur `master` le 25/12 :

- `c068fdf4` — remise en file correcte du thread displaced lors de
  l'épinglage utilisateur (`PinThreadForUserPreemption`/`Rotate`),
  `tools/scheduler_tests` PASS.
- `9a3394c7` — persistance du cache Vulkan en cours d'exécution :
  sauvegarde débouncée (quiet 2 s, max 10 s) sur thread dédié dans
  `GraphicsPipelineAssembler`, flush final au destructeur,
  `SavePipelineCache()` demande un flush, `shared_mutex` autour de
  `createGraphicsPipeline` et du snapshot `getData` ; arrêt/drain/flush du
  writer de pipeline state bundles (`PipelineCacheManager`) ; verrou
  bloquant court dans `ThreadActivities::Update` pour ne plus perdre les
  paires Begin/End ; tests hôtes `tools/thread_trace_tests` PASS.
- `69b19b54` — compteurs natifs cumulés exposés en JNI
  (`draws`, `dispatches`, `pipelines_compiled`, `gpu_allocated_bytes` suivi
  manuel VMA + buffers importés, `guest_thread_count`) et injectés dans
  `timeline.jsonl` via `DiagnosticSession.updateNativeCounters` ;
  événements explicites pin/unpin ; fin de session fiable dans
  `returnFromEmulation()` (demande d'arrêt natif bornée à 1,5 s puis
  `finish("ui_exit_timeout")` idempotent avant `Process.killProcess`) ;
  `collector.json` ne liste plus ces compteurs comme indisponibles.

Tests hôtes rejoués le 25/12 : `tools/diagnostics_tests/run.py` PASS
(recorder, IPC flood, JSON/corrélation, Vulkan API, crash, inspecteur
hors-ligne, XML), `tools/thread_trace_tests/run.py` PASS (5 variantes),
`tools/scheduler_tests/run.py` PASS (UBSan). Adaptations de compilation
locales Android : `-fPIE` à la place de `-no-pie` dans les deux runners de
tests, et `-iquote` pour la trace.

Chaîne CI du 25/12 :

- Run `51737984669` (head `0d60da23`, avant correctif) : échec de
  compilation native sur `skyline/gpu/memory_manager.h/.cpp`. Les appels
  non qualifiés `diagnostics::GpuMemoryAllocated/GpuMemoryFreed`
  résolvaient vers le namespace existant `skyline::gpu::diagnostics` au
  lieu de `skyline::diagnostics`.
- Correctif `48eb285b` : qualification absolue
  `::skyline::diagnostics::GpuMemoryAllocated/GpuMemoryFreed`. Tests
  hôtes rejoués après correctif : `diagnostics_tests`,
  `thread_trace_tests` et `scheduler_tests` (UBSan) PASS.
- Run `51749494794` (head `48eb285b`, build `19m16s`, versionCode 8 → 9
  par bump CI `74f6a79a`) : **SUCCESS**, étapes « Android Assemble
  Signed », « Prepare direct APK artifact », « Verify installable APK
  before upload » et uploads OK. Artefacts : `strato-mainline-release.apk`
  (28 525 772 octets, digest GitHub
  `sha256:c699500bc27ca06b09844cb9702fa4ef51a6e83766ad58ead009ccd3b4589c0b`)
  et `release-commit.txt`.

## 5. Suite à faire

1. Relancer le pont S21/Scropy en premier plan
   (`sh /data/local/rbridge.sh`) : le port `192.168.1.110:40931` refuse
   toujours les connexions, donc ni installation de l'APK ni test réel
   TotK/DBZ n'ont pu être faits pour ces correctifs.
2. Rejouer TotK après transition de zone pour mesurer la réduction du pic
   `pipeline_compile` (cache disque + futures), vérifier les nouveaux
   compteurs de timeline et confirmer que les sorties UI produisent bien
   `finish_reason: ui_exit_timeout` ou `native_returned` sans session
   `running` résiduelle.
3. Instrumenter si besoin `ProcessSlot`/`WaitReady`/`AcquireSlot` et les
   threads `Sky-CmdRecord`/`Sky-Present` pour chiffrer précisément
   l'attente `pipeline.get()` ; le code invité exact de TotK reste à
   récupérer pour une analyse plus fine.
4. Rappel sécurité : révoquer le jeton GitHub partagé précédemment fourni.

